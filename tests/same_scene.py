#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compares pictures of the game (NAME.ppm) with the native ones (NAME-native.ppm).

Dithering is different and edges may be a pixel or two off, so the averages of
blocks of 4x4 original pixels are compared, also with the blocks around them.
Usage: tests/same_scene.py NAME.ppm...
"""
import sys


def blocks(path):
    with open(path, "rb") as f:
        assert f.readline() == b"P6\n"
        width, height = map(int, f.readline().split())
        f.readline()
        data = f.read()
    size = width // 80
    result = []
    for top in range(0, height - size + 1, size):
        for left in range(0, width, size):
            total = [0, 0, 0]
            for y in range(top, top + size):
                row = data[3 * (y * width + left):3 * (y * width + left + size)]
                for c in range(3):
                    total[c] += sum(row[c::3])
            result.append([t / size**2 for t in total])
    return result


def missing(a, b):
    """The part of the blocks in a that have nothing similar at their place in b."""
    count = 0
    for i, block in enumerate(a):
        x, y = i % 80, i // 80
        near = [b[v * 80 + u] for v in range(max(0, y - 1), min(len(b) // 80, y + 2))
                for u in range(max(0, x - 1), min(80, x + 2))]
        count += all(max(abs(p - q) for p, q in zip(block, other)) > 24 for other in near)
    return count / len(a)


failed = False
for name in sys.argv[1:]:
    original, native = blocks(name), blocks(name.replace(".ppm", "-native.ppm"))
    different = max(missing(original, native), missing(native, original))
    print(f"{name}: {different:.1%} of the picture differs")
    failed |= different > 0.02
sys.exit(failed)
