// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Specks on the ground, which show how fast and how high the plane flies. The game
// has nothing like that: only dots 2000 feet apart, below its fields and roads.
#pragma once

#include "did/frame.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace did {

// One speck lies somewhere in each cell of a grid, always at the same place. There are
// grids of several sizes. Each reaches as far as its cells are not too small on the
// screen, and disappears at its own height, so that there are fewer and fewer.
struct SpeckGrid { double cell, size, height; };  // in units of the world, 4 feet
constexpr SpeckGrid SPECKS[] = {{17, .9, 100}, {44, 2, 270}, {110, 4.5, 680}, {270, 10, 1300}, {660, 22, 1750}};
constexpr int SPECK_REACH = 12;  // cells in each direction

// Rivers and the sea are the only blue ground, in all theatres. XRGB.
constexpr bool is_water(uint32_t c) {
  const int r = int(c >> 16 & 255), g = int(c >> 8 & 255), b = int(c & 255);
  return b > r + 24 && b > g + 24;
}

// There they are all white, and strong enough to be seen on it.
constexpr double on_water(double shade) { return std::min(1.0, 1.8 * (shade < 0 ? -shade : shade)); }

inline double fade_out(double x, double from, double to) {
  const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
  return 1 - t * t * (3 - 2 * t);
}

inline uint32_t speck_hash(int32_t x, int32_t z, uint32_t grid) {
  uint32_t h = uint32_t(x) * 0x9E3779B1u ^ uint32_t(z) * 0x85EBCA77u ^ grid * 0xC2B2AE3Du;
  h = (h ^ h >> 15) * 0x2C1B3C6Du;
  h = (h ^ h >> 12) * 0x297A2D39u;
  return h ^ h >> 15;
}

// Calls f(x, z, size, shade) for each: a place on the ground relative to the camera, and
// -1 (black) to 1 (white). `height` is that of the camera.
template <class F> void each_speck(double camera_x, double camera_z, double height, F f) {
  if (height <= 0) return;
  uint32_t number = 0;
  for (const SpeckGrid& grid : SPECKS) {
    ++number;
    const double strength = fade_out(height, .45 * grid.height, grid.height);
    if (strength <= 0) continue;
    const double reach = SPECK_REACH * grid.cell;
    const double first_x = std::floor(camera_x / grid.cell), first_z = std::floor(camera_z / grid.cell);
    for (int i = -SPECK_REACH; i <= SPECK_REACH; ++i)
      for (int j = -SPECK_REACH; j <= SPECK_REACH; ++j) {
        const uint32_t h = speck_hash(int32_t(first_x) + j, int32_t(first_z) + i, number);
        const double x = (first_x + j + (h & 255) / 256.0) * grid.cell - camera_x;
        const double z = (first_z + i + (h >> 8 & 255) / 256.0) * grid.cell - camera_z;
        // They also shrink on the way to the end of their grid, instead of only getting pale.
        const double near = fade_out(std::hypot(x, z), .3 * reach, .95 * reach);
        if (near <= 0) continue;
        const double vary = (h >> 16 & 255) / 255.0;
        const double shade = strength * std::min(1.0, 4 * near) * (.6 + .4 * vary);
        f(x, z, grid.size * (.7 + .8 * vary) * near, h >> 24 & 1 ? .28 * shade : -.35 * shade);
      }
  }
}

}  // namespace did
