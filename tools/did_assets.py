#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

"""Inspect the Amiga F-29 and RoboCop 3 resource directories and RUSS streams."""

import argparse
from dataclasses import dataclass
from pathlib import Path
import re
import struct
import sys
import zipfile


ADF_SIZE = 160 * 11 * 512
DIRECTORY = 0x2c00


def read_disk(path):
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as archive:
            members = [m for m in archive.infolist() if m.filename.lower().endswith('.adf')]
            if len(members) != 1 or members[0].file_size != ADF_SIZE:
                raise ValueError('expected one 880 KiB ADF in ZIP')
            return archive.read(members[0])
    if path.stat().st_size != ADF_SIZE:
        raise ValueError('expected an 880 KiB ADF')
    return path.read_bytes()


def name_key(name):
    """F-29 $176c, RoboCop $d78. All three accumulators contribute one byte."""
    if not 0 < len(name) < 256:
        raise ValueError('invalid filename length')
    a = b = c = 0
    for i, byte in enumerate(name):
        a = (a + byte) & 255
        shift = byte & 7
        a = (a >> shift | a << (8 - shift)) & 255
        b ^= byte
        b = (b << 1 | b >> 7) & 255
        c = (c - byte * (len(name) - i - 1)) & 255
    return len(name) << 24 | a << 16 | b << 8 | c


@dataclass(frozen=True)
class Entry:
    key: int
    offset: int
    size: int
    advertised: int | None

    def unpack(self, disk):
        return unpack(disk[self.offset:self.offset + self.size])


def directory(disk, game):
    record = struct.Struct('>II' if game == 'f29' else '>III')
    offset = 0x5200 if game == 'f29' else 0x5c00
    entries = []
    for i in range(255):
        key, size, *extra = record.unpack_from(disk, DIRECTORY + i * record.size)
        if not key:
            break
        entries.append(Entry(key, offset, size, extra[0] if extra else None))
        offset += size
    # SKR has the second disk's directory again after the merged directory.
    if game == 'f29' and len(entries) == 214:
        rows = disk[DIRECTORY:DIRECTORY + 214 * record.size]
        if rows[140 * record.size:] == rows[66 * record.size:140 * record.size]:
            entries = entries[:140]
    if not entries:
        raise ValueError('empty directory')
    for entry in entries:
        if entry.size < 16 or entry.size % 4 or entry.offset + entry.size > len(disk):
            raise ValueError(f'invalid extent at {entry.offset:#x}, check game and disk version')
    return entries


def unpack(data):
    """Read little-endian complemented longs MSB first. Output grows backwards."""
    if len(data) < 16 or len(data) % 4 or data[:4] != b'SSUR':
        raise ValueError('invalid RUSS header or length')
    size, checksum = struct.unpack_from('<II', data, 4)
    if not 0 < size <= 1 << 20:
        raise ValueError('invalid expanded size for 1 MiB machine')
    words = [value ^ 0xffffffff for value, in struct.iter_unpack('<I', data[12:])]
    if sum(words) & 0xffffffff != checksum:
        raise ValueError('RUSS checksum mismatch')

    position = 0

    def bits(width):
        nonlocal position
        index, used = divmod(position, 32)
        position += width
        if position > len(words) * 32:
            raise ValueError('truncated RUSS stream')
        value = words[index]
        shift = 32 - used - width
        if shift < 0:
            value = value << 32 | words[index + 1]
            shift += 32
        return (value >> shift) & ((1 << width) - 1)

    def number():
        return bits(4 * (bits(2) + 1))

    out = bytearray()
    force_copy = False
    while len(out) < size:
        if force_copy or bits(1):
            distance = number()
            # ADDQ.W #2 and DBF. A length field of $ffff copies two bytes.
            count = ((number() + 2) & 0xffff) + 1
            if not 0 < distance <= len(out) or count > size - len(out):
                raise ValueError('invalid RUSS back reference')
            for _ in range(count):
                out.append(out[-distance])
            force_copy = False
        else:
            count = number() or 65536
            if count > size - len(out):
                raise ValueError('invalid RUSS literal count')
            for _ in range(count):
                out.append(bits(8))
            force_copy = count != 65535
    if len(words) * 32 - position >= 32:
        raise ValueError('unconsumed RUSS words')
    out.reverse()
    return bytes(out)


def catalogue(disk, game, entries, sources):
    keys = {e.key for e in entries}
    lengths = sorted({key >> 24 for key in keys})
    names = {key: set() for key in keys}

    def candidate(name):
        key = name_key(name)
        if key in keys:
            names[key].add(name.decode('ascii'))

    def scan(data):
        # A name may immediately follow printable bytes in code or another table.
        for match in re.finditer(rb'[A-Za-z0-9_+./-]+', data):
            if data[match.end():match.end() + 1] not in (b'\0', b' ', b'\r', b'\n', b'\t'):
                continue
            for length in lengths:
                if length > len(match[0]):
                    break
                candidate(match[0][-length:])

    candidate(b'CODE')
    if game == 'f29':
        for n in range(1, 100):
            candidate(f'MISS{n}.DAT'.encode())
    for path in sources:
        scan(path.read_bytes())
    rows = []
    errors = 0
    for i, entry in enumerate(entries):
        try:
            data = entry.unpack(disk)
            scan(data)
            status = ''
            if entry.advertised is not None and entry.advertised != len(data):
                status = f'directory says {entry.advertised}'
            size = str(len(data))
        except ValueError as exc:
            status = str(exc)
            size = '-'
            errors += 1
        rows.append((i, entry, size, status))

    print(' id  offset      key  packed  output  candidate names')
    for i, entry, size, status in rows:
        label = ','.join(sorted(names[entry.key])) or '?'
        print(f'{i:3}  {entry.offset:06x} {entry.key:08x} {entry.size:7} {size:>7}  {label}'
              + (f'  [{status}]' if status else ''))
    return errors


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', choices=['f29', 'rc3'])
    parser.add_argument('disk', type=Path, help='ADF or single-ADF ZIP')
    parser.add_argument('--names-from', type=Path, action='append', default=[],
                        help='also look for candidate names in a RAM dump')
    args = parser.parse_args()
    try:
        disk = read_disk(args.disk)
        entries = directory(disk, args.game)
        return int(bool(catalogue(disk, args.game, entries, args.names_from)))
    except (OSError, ValueError, zipfile.BadZipFile) as exc:
        parser.error(str(exc))


if __name__ == '__main__':
    sys.exit(main())
