// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Aerial perspective: near objects stay untouched, distant objects and the ground
// toward the horizon fade smoothly toward the sky colour, and the sky stays clear.
#include "did/smooth.hpp"

#include <cmath>
#include <cstdio>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
  if (ok) return;
  std::fprintf(stderr, "haze_test: %s\n", what);
  ++failures;
}

}  // namespace

int main() {
  check(did::haze_amount(0) == 0.0, "zero distance should have no haze");
  check(did::haze_amount(-100) == 0.0, "negative distance should have no haze");
  const double mid = did::haze_amount(did::HAZE_DISTANCE);
  check(std::abs(mid - (1.0 - std::exp(-1.0))) < 1e-9, "unexpected exponential falloff");
  check(did::haze_amount(20000) > did::haze_amount(6000), "haze should increase with distance");
  check(did::haze_amount(1000) < 0.02, "nearby distance should stay nearly clear");
  check(did::haze_amount(1e9) <= 1.0, "haze should never exceed 1");

  const did::Viewport view = {.max_x = 319, .max_y = 199, .center_x = 160, .center_y = 100};
  did::Smooth off(view, 1, false, false);
  check(off.haze().empty(), "haze buffer should be empty when disabled");

  // Level camera 2000 world units (1000 camera units) above ground.
  did::Smooth out(view, 1, false, true);
  out.sky({0, 0.5, 0}, 2000);
  auto at = [&](int x, int y) { return out.haze()[size_t(y * out.width() + x)]; };
  check(at(160, 20) == 0, "sky should have no haze");
  check(at(160, 102) > at(160, 140), "ground near the horizon should have more haze than near the camera");
  check(at(160, 140) > at(160, 195), "ground haze should increase monotonically toward the horizon");

  // A near wall stays clear; a far wall gets tinted.
  const int four[4] = {0, 1, 2, 3};
  out.begin();
  for (const did::Position& p : {did::Position{-20, -20, 100}, {0, -20, 100}, {0, 20, 100}, {-20, 20, 100}})
    out.vertex(p);
  out.polygon(5, four, 4);
  check(at(140, 100) == 0, "near polygon should have no haze");

  out.begin();
  for (const did::Position& p : {did::Position{1000, -1000, 15000}, {3000, -1000, 15000},
                                 {3000, 1000, 15000}, {1000, 1000, 15000}})
    out.vertex(p);
  out.polygon(6, four, 4);
  check(at(190, 100) > 100 && at(190, 100) < 255, "far polygon should have substantial haze");
  return failures != 0;
}
