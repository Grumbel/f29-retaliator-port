// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The PC speaker: a tone is heard, one above hearing leaves no beep behind.
#include "pc/pit.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {

// The loudest sample of a square wave with this count.
int loudest(uint16_t count) {
  pc::Pit pit(48000);
  pit.out(0x61, 3);
  pit.out(0x43, 0xB6);
  pit.out(0x42, uint8_t(count));
  pit.out(0x42, uint8_t(count >> 8));
  pit.advance(pc::Pit::FREQUENCY / 10);
  int most = 0;
  for (const int16_t v : pit.audio) most = std::max(most, std::abs(int(v)));
  return most;
}

}  // namespace

int main() {
  if (loudest(1193) < 2900) { std::fprintf(stderr, "pit_test: 1000 Hz is not heard\n"); return 1; }
  for (const uint16_t count : {2, 8, 9, 40})
    if (const int v = loudest(count)) { std::fprintf(stderr, "pit_test: count %d is heard: %d\n", count, v); return 1; }
}
