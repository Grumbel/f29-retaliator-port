#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

"""Print model and placement data from one named Amiga resource as JSON."""

import argparse
import json
from pathlib import Path
import re
import struct
import sys
import zipfile

from did_assets import directory, name_key, read_disk


class Reader:
    def __init__(self, data, pos=0, end=None):
        self.data = data
        self.pos = pos
        self.end = len(data) if end is None else end
        if not 0 <= pos <= self.end <= len(data):
            raise ValueError(f'bad range {pos:#x}..{self.end:#x}')

    def read(self, fmt):
        fmt = '>' + fmt
        start = self.pos
        self.pos += struct.calcsize(fmt)
        if self.pos > self.end:
            raise ValueError(f'unexpected end at {start:#x}')
        return struct.unpack_from(fmt, self.data, start)

    def word(self):
        return self.read('H')[0]

    def signed(self):
        return self.read('h')[0]


def command(r, rc3):
    start = r.pos
    op = r.word()
    cmd = dict(offset=start, opcode=op)

    def vertices(n):
        values = r.read(f'{n}H')
        if rc3:
            return values
        if any(v % 6 for v in values):
            raise ValueError(f'unaligned vertex reference at {start:#x}')
        return [v // 6 - 1 for v in values]

    if op == 0:
        cmd.update(kind='return')
    elif op in ((7, 8) if rc3 else (4, 8)):
        delta = r.signed()
        cmd.update(kind='call' if op == 8 else 'jump', target=r.pos + delta - (2 if rc3 else 0))
    elif not rc3 and op in (12, 16):
        bit, delta = r.read('Hh')
        cmd.update(kind='if_clear' if op == 12 else 'if_set', bit=bit, target=r.pos + delta)
    elif rc3 and op in (23, 24):
        mask, delta = r.read('Hh')
        cmd.update(kind='if_mask_jump' if op == 23 else 'if_mask_call',
                   mask=mask, target=r.pos - 2 + delta)
    elif op == (21 if rc3 else 20):
        indices = vertices(3)
        delta = r.signed()
        cmd.update(kind='winding_test', vertices=indices, target=r.pos + delta - (2 if rc3 else 0))
    elif op == (1 if rc3 else 28):
        style = r.word()
        cmd.update(kind='line', style=style if rc3 else style // 8, vertices=vertices(2))
    elif (rc3 and op in (2, 3, 4)) or (not rc3 and op == 32):
        style = r.word()
        count = op + 1 if rc3 and op != 4 else r.word()
        if count < 3:
            raise ValueError(f'short polygon at {start:#x}')
        cmd.update(kind='polygon', style=style if rc3 else style // 4, vertices=vertices(count))
    elif op == (5 if rc3 else 36):
        style = r.word()
        cmd.update(kind='circle', style=style if rc3 else style // 4,
                   vertices=vertices(1), scale=r.read('I')[0])
    elif rc3 and op in (6, 22):
        # The fast handler for 6 consumes these operands without drawing.
        styles = r.read('H' if op == 6 else 'HH')
        cmd.update(kind='extension', styles=styles, vertices=vertices(4 - len(styles)),
                   parameter=r.read('I')[0])
    elif rc3 and 9 <= op <= 20:
        indices = vertices(2)
        delta = r.signed()
        cmd.update(kind='compare', vertices=indices, target=r.pos - 2 + delta)
    elif not rc3 and op == 24:
        cmd.update(kind='point_test', vertices=vertices(1))
    else:
        raise ValueError(f'unsupported opcode {op:#x} at {start:#x}')
    return cmd


def mesh(data, offset, end, rc3):
    r = Reader(data, offset, end)
    count = r.word()
    if not count and not rc3:
        return dict(offset=offset, vertices=[], commands=[], point_selector=r.word())
    points = [r.read('hhh') for _ in range(count)]
    # Follow both outcomes of visibility tests. Some lists contain subroutines
    # after a return, others have unused faces referencing nonexistent points.
    first = r.pos
    pending = [first] if count else []
    commands = {}
    while pending:
        pos = pending.pop()
        if pos in commands:
            continue
        if not first <= pos < end or pos % 2:
            raise ValueError(f'invalid command address {pos:#x}')
        r.pos = pos
        cmd = command(r, rc3)
        if any(not 0 <= v < count for v in cmd.get('vertices', ())):
            raise ValueError(f'invalid vertex at {pos:#x}')
        commands[pos] = cmd
        if 'target' in cmd:
            pending.append(cmd['target'])
        if cmd['kind'] not in ('return', 'jump'):
            pending.append(r.pos)
    return dict(offset=offset, vertices=points, commands=[commands[k] for k in sorted(commands)])


def f29_model(data, start, end):
    r = Reader(data, start, end)
    distant = [r.read('hH') for _ in range(2)]
    levels = []
    meshes = {}
    for _ in range(4):
        threshold, delta = r.read('hh')
        offset = r.pos + delta
        if offset not in meshes:
            meshes[offset] = mesh(data, offset, end, False)
        levels.append(dict(threshold=threshold, mesh=offset))
    return dict(offset=start, distant=distant, levels=levels, meshes=list(meshes.values()))


def f29(data):
    if data.startswith(b'\x60\x1a'):
        length = Reader(data, 2).read('I')[0]
        return dict(models=[f29_model(data, 28, 28 + length)])
    r = Reader(data, 8)
    origin = r.read('hhh')
    models = []
    while length := r.word():
        models.append(f29_model(data, r.pos, r.pos + length))
        r.pos += length
    objects = []
    while (index := r.signed()) >= 0:
        if index >= len(models):
            raise ValueError(f'invalid model index {index}')
        extra, x, y, z = r.read('HHhH')
        objects.append(dict(model=index, extra=extra, position=(x - 32768, y, z - 32768)))
    if r.pos != len(data):
        raise ValueError(f'unexpected data at {r.pos:#x}')
    return dict(origin=origin, models=models, placements=objects)


def rc3_model(data, start, end=None):
    if end is None:
        end = len(data)
    r = Reader(data, start, end)
    minimum = r.signed()
    levels = []
    meshes = {}
    for i in range(8):
        limit = r.signed()
        kind = Reader(data, start + 18 + 2*i, end).word()
        field = start + 34 + 2*i
        offset = field + Reader(data, field, end).signed()
        level = dict(limit=limit, type=kind)
        if kind == 0:
            if offset not in meshes:
                meshes[offset] = mesh(data, offset, end, True)
            level.update(mesh=offset)
        elif kind in (2, 3):
            level.update(point_style=Reader(data, offset, end).word())
        else:
            raise ValueError(f'unsupported level type {kind} at {start:#x}')
        levels.append(level)
        if limit == 32767:
            return dict(offset=start, minimum=minimum, levels=levels, meshes=list(meshes.values()))
    raise ValueError(f'unterminated distance table at {start:#x}')


def rc3_world(data):
    r = Reader(data, 0x32)
    if r.read('H2s') != (6, b'SH'):
        raise ValueError('missing shape table')
    models = []
    for _ in range(r.word()):
        length = r.word()
        models.append(rc3_model(data, r.pos, r.pos + length))
        r.pos += length
    if r.read('H2s') != (6, b'OB'):
        raise ValueError('missing object table')
    objects = []
    for _ in range(r.word()):
        index = r.word()
        if index >= len(models):
            raise ValueError(f'invalid model index {index}')
        objects.append(dict(model=index, position=r.read('iii')))
    if data[r.pos:] != b'END!':
        raise ValueError('missing end of world')
    return dict(models=models, placements=objects)


def rc3_igd(data):
    r = Reader(data, 34)
    models = []
    while r.word() == 0x1234:
        length = r.word()
        models.append(rc3_model(data, r.pos, r.pos + length))
        # Skip the per-object metadata and optional padding before the next tag.
        r.pos += length + 80
        while data[r.pos:r.pos+2] == b'\x56\x78':
            r.pos += 2
    if not models:
        raise ValueError('missing IGD model')
    return dict(models=models)


def rc3(data, name):
    if data.startswith(b'\x00\x32RW'):
        return rc3_world(data)
    if data.startswith(b'\x10\x20\x00\x00'):
        return rc3_igd(data)
    if name.endswith('.3'):
        return dict(models=[rc3_model(data, 0)])
    # LEA table.l,A0 followed by JSR to one of the two room setup routines.
    # Room overlays have file-relative relocations, the main module is absolute.
    base = 0 if name.endswith('.COR') or name == 'CORRIDOR2' else 0x17000
    models = {}
    tables = []
    for match in re.finditer(rb'\x41\xf9(....)\x4e\xb9\x00\x02\x6e[\x3a\x52]', data, re.S):
        start = int.from_bytes(match[1], 'big') - base
        r = Reader(data, start)
        offsets = []
        while pointer := r.read('I')[0]:
            offset = pointer - base
            if offset not in models:
                models[offset] = rc3_model(data, offset)
            offsets.append(offset)
        tables.append(dict(offset=start, minimum=-2000 if match[0][-1] == 0x3a else -1960,
                           models=offsets))
    # Other levels pass individual shapes to $79008. At runtime this
    # entry is relocated to $7a3ca. A few slots get loaded from other files.
    external = []
    setup = rb'\x41\xf9(....)(?:\x30\xbc..)?\x4e\xb9\x00\x07\x90\x08'
    for match in re.finditer(setup, data, re.S):
        offset = int.from_bytes(match[1], 'big') - base
        if Reader(data, offset).read('I')[0] == 0:
            external.append(offset)
        elif offset not in models:
            models[offset] = rc3_model(data, offset)
    if not models:
        raise ValueError('no supported model references found')
    return dict(tables=tables, external=external, models=list(models.values()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', choices=['f29', 'rc3'])
    parser.add_argument('disk', type=Path)
    parser.add_argument('resource', help='case-sensitive name, e.g. WORLDAME.DAT or OCP.COR')
    args = parser.parse_args()
    try:
        disk = read_disk(args.disk)
        key = name_key(args.resource.encode('ascii'))
        entry = next((e for e in directory(disk, args.game) if e.key == key), None)
        if entry is None:
            raise ValueError('resource not found')
        data = entry.unpack(disk)
        result = f29(data) if args.game == 'f29' else rc3(data, args.resource)
        json.dump(result, sys.stdout, indent=2)
        print()
    except (OSError, ValueError, zipfile.BadZipFile) as exc:
        parser.error(str(exc))


if __name__ == '__main__':
    main()
