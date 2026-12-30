// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The specks on the ground: they stay at their places when the camera moves, get fewer
// with height until none are left, and appear only on what lies on the ground.
#include "did/smooth.hpp"
#include "did/specks.hpp"

#include <cstdio>
#include <set>
#include <utility>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
  if (ok) return;
  std::fprintf(stderr, "specks_test: %s\n", what);
  ++failures;
}

// Those within 50 units of a place, in 1/64 units.
std::set<std::pair<long, long>> around(double x, double z, double camera_x, double camera_z) {
  std::set<std::pair<long, long>> found;
  did::each_speck(camera_x, camera_z, 20, [&](double dx, double dz, double, double) {
    const double px = camera_x + dx, pz = camera_z + dz;
    if (std::hypot(px - x, pz - z) < 50) found.insert({std::lround(px * 64), std::lround(pz * 64)});
  });
  return found;
}

int count(double height) {
  int n = 0;
  did::each_speck(0, 0, height, [&](double, double, double, double) { ++n; });
  return n;
}

}  // namespace

int main() {
  const auto here = around(-3000, 700, -3000, 700);
  check(here.size() > 30, "there are hardly any specks");
  check(here == around(-3000, 700, -3021.3, 733.7), "specks move with the camera");
  check(count(20) > count(400) && count(400) > count(1500) && count(1500) > 0, "they do not get fewer with height");
  check(count(1800) == 0 && count(-5) == 0, "there are some far up, or from below the ground");

  // A camera 100 units up that looks north. A field on the ground covers the left half
  // of what is below the horizon, and a wall the right half.
  const did::Viewport view = {.max_x = 319, .max_y = 199, .center_x = 160, .center_y = 100};
  did::Smooth out(view, 2, true);
  out.sky({0, .5, 0}, 100);
  const int four[4] = {0, 1, 2, 3};
  out.begin();
  for (const did::Position& p : {did::Position{-900, 50, 1000}, {0, 50, 1000}, {0, 50, 20}, {-900, 50, 20}}) out.vertex(p);
  out.polygon(5, four, 4);
  out.begin();
  for (const did::Position& p : {did::Position{-1, 0, 30}, {90, 0, 30}, {90, 60, 30}, {-1, 60, 30}}) out.vertex(p);
  out.polygon(6, four, 4);
  did::each_speck(0, 0, 100, [&](double x, double z, double size, double shade) {
    out.speck({x / 2, 50, z / 2}, {size / 2, 0, 0}, {0, 0, size / 2}, shade);
  });
  int left = 0, right = 0, sky = 0;
  for (int y = 0; y < out.height(); ++y)
    for (int x = 0; x < out.width(); ++x)
      if (out.shades()[size_t(y * out.width() + x)] && (x < 300 || x >= 320)) ++(y < 200 ? sky : x < 300 ? left : right);
  check(left > 100, "there are none on a field");
  check(right == 0, "they are in front of a wall");
  check(sky == 0, "they are in the sky");
  check(did::is_water(0xA6BADF) && did::is_water(0x209ACB), "rivers or the sea are not water");
  check(!did::is_water(0xC39A6D) && !did::is_water(0x7DA23C) && !did::is_water(0x616161), "land is water");
  return failures != 0;
}
