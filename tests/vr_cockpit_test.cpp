// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Unit tests for F-29's 3D cockpit panel, live instrument glass, and animated controls.
#include "vr_cockpit.hpp"

#include <cmath>
#include <cstdio>

using namespace vr;

int main() {
  int failures = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) {
      std::fprintf(stderr, "FAIL: %s\n", what);
      ++failures;
    }
  };

  const F29Panel panel;
  check(!panel.paint.empty() && panel.paint.size() % 3 == 0, "cockpit paint mesh triangles");
  for (const auto& v : panel.paint)
    check(std::isfinite(v.p.x) && std::isfinite(v.p.y) && std::isfinite(v.p.z), "finite cockpit vertex");

  auto depth = [&](float x, float y) {
    auto edge = [&](const auto& a, const auto& b) {
      return (b.u - a.u) * (y - a.v) - (b.v - a.v) * (x - a.u);
    };
    for (size_t i = 0; i + 2 < panel.glass.size(); i += 3) {
      const auto& a = panel.glass[i];
      const auto& b = panel.glass[i + 1];
      const auto& c = panel.glass[i + 2];
      const float u = edge(b, c), v = edge(c, a), w = edge(a, b);
      if (u >= 0 && v >= 0 && w >= 0) return (a.p.z * u + b.p.z * v + c.p.z * w) / (u + v + w);
    }
    return 0.f;
  };

  for (const auto& v : panel.glass)
    check(v.u >= 0 && v.u <= 320 && v.v >= 110 && v.v <= 200 && v.p.z > 0, "instrument UV inside lower panel");

  // Painted HUD rows (0..109) must NOT be sampled on the 3D panel.
  check(depth(160, 55) == 0 && depth(90, 90) == 0, "HUD area excluded from panel glass");
  // Domed RWR scope is convex relative to its angled wing plane (centre closer than rim average).
  check(depth(240.f, 125.f) < 0.5f * (depth(229.f, 125.f) + depth(251.f, 125.f)), "convex RWR scope");
  // Outer MFD wings are angled towards the pilot compared to the centre MFD.
  check(depth(160, 170) > depth(64, 170) && depth(160, 170) > depth(256, 170), "angled side MFDs");
  // Lower edge tilts towards the pilot.
  check(depth(160, 190) < depth(160, 120), "panel tilts towards pilot");

  // Verify coverage of all 11 live displays and annunciators on F-29's panel.
  for (auto [x, y] : {std::pair{44, 118}, {74, 120}, {99, 124}, {160, 121}, {160, 135},
                      {217, 124}, {240, 125}, {272, 120}, {15, 146}, {305, 146},
                      {64, 170}, {160, 170}, {256, 170}})
    check(depth(float(x) + .5f, float(y) + .5f) > .4f, "live instrument texel covered");

  // Rectangular glass plates stay rigid and perpendicular (square pixels).
  for (size_t i = 0; i + 2 < panel.glass.size(); i += 3) {
    const auto &a = panel.glass[i], &b = panel.glass[i + 1], &c = panel.glass[i + 2];
    if (a.v != b.v || b.u != c.u) continue;
    auto dot = [](Cockpit::Point p, Cockpit::Point q) { return p.x * q.x + p.y * q.y + p.z * q.z; };
    auto diff = [](Cockpit::Point p, Cockpit::Point q) { return Cockpit::Point{p.x - q.x, p.y - q.y, p.z - q.z}; };
    const auto right = diff(b.p, a.p), down = diff(c.p, b.p);
    const float w = std::sqrt(dot(right, right)), h = std::sqrt(dot(down, down));
    check(std::abs(dot(right, down)) < 1e-3f * w * h, "perpendicular instrument axes");
    check(std::abs(h / (c.v - b.v) / (w / (b.u - a.u)) - 1.f) < 2e-3f, "square instrument texels");
  }

  // Animated control stick and throttle travel.
  auto centre = [&](did::Controls controls, auto select) {
    const auto mesh = moving_controls(controls);
    int count = 0;
    Cockpit::Point sum{};
    for (auto v : mesh.paint) {
      if (!select(v)) continue;
      ++count;
      sum.x += v.p.x;
      sum.z += v.p.z;
    }
    check(count > 0, "moving control present");
    return count ? Cockpit::Point{sum.x / float(count), 0, sum.z / float(count)} : Cockpit::Point{};
  };
  auto red_button = [](const Cockpit::Painted& v) { return v.r > 2 * v.g; };
  auto throttle_mark = [](const Cockpit::Painted& v) { return v.colour() == cockpit_paint::white; };
  const auto neutral = centre({}, red_button);
  auto stick = [&](float fwd, float right) { return centre({.forward = fwd, .right = right}, red_button); };
  check(stick(1, 0).z > neutral.z && stick(-1, 0).z < neutral.z, "stick pitch travel");
  check(stick(0, 1).x < neutral.x && stick(0, -1).x > neutral.x, "stick roll travel");
  auto lever = [&](float power) { return centre({.power = power}, throttle_mark).z; };
  check(lever(0.f) < lever(0.5f) && lever(0.5f) < lever(1.f) && lever(1.f) < lever(1.15f), "throttle + afterburner travel");

  // Control interpolation.
  const did::Controls a{.forward = -1, .right = 0.5f, .power = 0.f};
  const did::Controls b{.forward = 1, .right = 0.f, .power = 1.15f};
  const auto half = did::mix(a, b, 0.5f);
  check(did::mix(a, b, 0.f) == a && did::mix(a, b, 1.f) == b, "control mix endpoints");
  check(half.forward == 0.f && half.right == 0.25f && half.power > 0.5f && half.power < 0.6f, "control mix midpoint");

  return failures ? 1 : 0;
}
