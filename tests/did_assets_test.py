# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later

import struct
import unittest

from did_assets import ADF_SIZE, DIRECTORY, directory, name_key, unpack
from did_models import f29, mesh, rc3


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


def words(*values):
    return struct.pack('>' + 'H' * len(values), *(v & 65535 for v in values))


class ModelTest(unittest.TestCase):
    def test_world(self):
        # Four distances sharing a single triangle, with a call past a return.
        model = (words(200, 0, 100, 4, 90, 12, 80, 8, 70, 4, 10, 0)
                 + words(3, -1, 0, 1, 1, 0, 1, 1, 1, 1)
                 + words(8, 2, 0, 32, 12, 3, 6, 12, 18, 0))
        data = (bytes(14) + words(len(model)) + model
                + words(0, 0, 0, 32767, -4, 32770, -1))
        world = f29(data)
        self.assertEqual(world['placements'][0]['position'], (-1, -4, 2))
        shape, = world['models']
        mesh, = shape['meshes']
        self.assertEqual(mesh['vertices'][0], (-1, 0, 1))
        call, ret, face, end = mesh['commands']
        self.assertEqual(call['target'], face['offset'])
        self.assertEqual(face['vertices'], [0, 1, 2])
        self.assertEqual(face['style'], 3)
        self.assertEqual((ret['kind'], end['kind']), ('return', 'return'))

    def test_robo(self):
        # Distance pointer relative to itself. Disk indices start at zero.
        model = (words(-10, 32767) + bytes(30) + words(14) + bytes(12)
                 + words(2, 11, 0, 9, 12, 0, 9, 23, 1, 10, 1, 5, 0, 1, 0))
        data = (words(50) + b'RW' + bytes(46) + words(6) + b'SH' + words(1, len(model))
                + model + words(6) + b'OB' + words(1, 0) + struct.pack('>iii', -5, 0, 70000)
                + b'END!')
        world = rc3(data, 'sample')
        self.assertEqual(world['placements'][0]['position'], (-5, 0, 70000))
        test, line, end = world['models'][0]['meshes'][0]['commands']
        self.assertEqual(test['target'], end['offset'])
        self.assertEqual(line['vertices'], (0, 1))
        self.assertEqual(line['style'], 5)

    def test_bad_reference(self):
        data = words(1, 0, 0, 0, 28, 8, 6, 12, 0)
        with self.assertRaisesRegex(ValueError, 'invalid vertex'):
            mesh(data, 0, len(data), False)


if __name__ == '__main__':
    unittest.main()
