# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

import struct
import unittest

from did_assets import ADF_SIZE, DIRECTORY, directory, name_key, unpack


def stream(size, bits):
    bits += '0' * (-len(bits) % 32)
    words = [int(bits[i:i+32], 2) for i in range(0, len(bits), 32)]
    return (struct.pack('<4sII', b'SSUR', size, sum(words) & 0xffffffff)
            + b''.join(struct.pack('<I', word ^ 0xffffffff) for word in words))


class DiskTest(unittest.TestCase):
    def test_lookup(self):
        self.assertEqual(name_key(b'CODE'), 0x0404d555)
        self.assertEqual(name_key(b'LOADER.raW'), 0x0af78d0d)
        disk = bytearray(ADF_SIZE)
        for game, fmt, start in [('f29', '>II', 0x5200), ('rc3', '>III', 0x5c00)]:
            extra = [40000] if game == 'rc3' else []
            for i in range(2):
                struct.pack_into(fmt, disk, DIRECTORY + i * struct.calcsize(fmt),
                                 i + 1, 20, *extra)
            self.assertEqual([e.offset for e in directory(disk, game)], [start, start + 20])

    def test_literal_and_overlapping_copy(self):
        # BA, distance 2, length 5, then one more literal across a word boundary.
        bits = '0' '000010' '01000010' '01000001' '000010' '000010' '0' '000001' '00110000'
        self.assertEqual(unpack(stream(8, bits)), b'0BABABAB')

    def test_wrapped_copy_count(self):
        bits = '0' '000001' '01000001' '000001' '11' + '1' * 16
        self.assertEqual(unpack(stream(3, bits)), b'AAA')

    def test_corruption(self):
        data = bytearray(stream(1, '0' '000001' '01000001'))
        data[-1] ^= 1
        with self.assertRaisesRegex(ValueError, 'checksum'):
            unpack(data)
        with self.assertRaisesRegex(ValueError, 'back reference'):
            unpack(stream(3, '1' '000001' '000000'))
        with self.assertRaisesRegex(ValueError, 'truncated'):
            unpack(stream(5, '0' '000101'))


if __name__ == '__main__':
    unittest.main()
