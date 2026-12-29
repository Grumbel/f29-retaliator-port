// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Reads the big-endian memory of the running game.
#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace did {

class Guest {
public:
  Guest(const uint8_t* ram, uint32_t size) : ram_(ram), size_(size) {}

  uint16_t u16(uint32_t a) const {
    if (a >= size_ || size_ - a < 2) throw std::runtime_error("address outside of the game's memory");
    return uint16_t(ram_[a] << 8 | ram_[a + 1]);
  }
  int16_t s16(uint32_t a) const { return int16_t(u16(a)); }
  uint32_t u32(uint32_t a) const { return uint32_t(u16(a)) << 16 | u16(a + 2); }
  int32_t s32(uint32_t a) const { return int32_t(u32(a)); }

private:
  const uint8_t* ram_;
  uint32_t size_;
};

// DIVS.W: on overflow the 68000 leaves the dividend alone, and the game goes on
// with its low word. The same after a division by zero, which the game ignores.
inline int16_t divs(int32_t n, int16_t d, bool* overflow = nullptr) {
  const int64_t q = d ? int64_t(n) / d : INT64_MAX;
  const bool v = q < -32768 || q > 32767;
  if (overflow) *overflow = v;
  return v ? int16_t(n) : int16_t(q);
}

// Colours of a fill style where x + y is odd and even; KEEP leaves the pixel.
constexpr uint8_t KEEP = 0xFF;
struct Fill { uint8_t odd, even; };
constexpr int FILLS = 37;
constexpr int PC_FILL = 36;  // only in the DOS version, where it is number 24
constexpr Fill FILL[FILLS] = {
  {0, 0}, {1, 1}, {2, 2}, {3, 3}, {4, 4}, {5, 5}, {6, 6}, {7, 7},
  {8, 8}, {9, 9}, {10, 10}, {11, 11}, {12, 12}, {13, 13}, {14, 14}, {15, 15},
  {11, 0}, {11, 12}, {13, 12}, {13, 14}, {14, 15}, {3, 4}, {4, 5}, {15, 6},
  {4, 7}, {7, 8}, {8, 11}, {7, 12}, {12, 5}, {4, 13}, {1, 10}, {1, 15},
  {0, KEEP}, {15, KEEP}, {0, 0}, {0, 0}, {6, 7},
};

constexpr uint8_t SKY = 1, GROUND = 3;

struct Vertex { int16_t x, y, z; };
struct Vec { int32_t x, y, z; };  // camera space, 16.16

}  // namespace did
