// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Unit tests for F-29's 3D cockpit panel, live instrument glass, and animated controls.
#include "vr_airframe.hpp"
#include "vr_cockpit.hpp"

#include <cmath>
#include <cstdio>
#include <map>
#include <tuple>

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

  // Verify coverage of all live displays and annunciators on F-29's panel, with
  // the GEAR, FLAP and BRKS lamps on the left.
  for (auto [x, y] : {std::pair{44, 118}, {74, 120}, {99, 124}, {160, 121}, {160, 135},
                      {217, 124}, {240, 125}, {272, 120}, {15, 146}, {305, 146},
                      {1, 158}, {10, 158}, {10, 169}, {10, 180}, {20, 184},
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

  auto knob = [&](did::Controls controls) {
    return centre(controls, [](const Cockpit::Painted& v) { return v.p.x > .475f && v.p.y > -.40f; }).z;
  };
  check(knob({.gear = 1}) < knob({}) && knob({.flaps = 1}) < knob({}) && knob({.brakes = 1}) < knob({}),
        "gear, flap and brake lever travel");

  // An aircraft that is only a canopy in a ring of deck plates: vertex 1 is the
  // top of the glass, 2..5 the opening, 6..9 the outside of the deck. The
  // left side is drawn only if the first test finds that it is seen.
  {
    std::vector<uint8_t> ram(4096);
    size_t at = 0;
    auto put = [&](int v) { ram[at] = uint8_t(v >> 8); ram[at + 1] = uint8_t(v); at += 2; };
    constexpr uint32_t MODEL = 64;
    at = MODEL + 22;
    put(0);  // the mesh follows
    put(9);
    for (auto [x, y, z] : {std::tuple{0, -9, 20}, {-5, -4, 32}, {5, -4, 32}, {5, -4, 14}, {-5, -4, 14},
                           {-9, 0, 40}, {9, 0, 40}, {9, 0, 0}, {-9, 0, 0}})
      put(x), put(y), put(z);
    auto polygon = [&](int style, std::initializer_list<int> v) {
      put(0x20), put(style * 4), put(int(v.size()));
      for (int i : v) put(6 * i);
    };
    put(0x0C), put(0), put(14);  // only with the gear down
    polygon(11, {1, 6, 8, 9});
    put(0x14), put(6), put(12), put(18), put(14);  // or over the next polygon
    polygon(11, {2, 5, 9, 6});
    put(0x04), put(12);
    polygon(15, {1, 5, 2});
    polygon(15, {1, 5, 2});
    polygon(11, {3, 2, 6, 7});
    polygon(11, {4, 3, 7, 8});
    polygon(11, {5, 4, 8, 9});
    for (int i = 0; i < 3; ++i) polygon(15, {1, 2 + i, 3 + i});
    put(0);

    std::array<uint32_t, did::FILLS> colours{};
    colours[11] = 0x808080;
    colours[17] = 0x606060;
    const did::Guest guest(ram.data(), uint32_t(ram.size()));
    const auto shell = build_airframe(guest, MODEL, 0, 0, colours);
    check(build_airframe(guest, MODEL, 0, 1, colours).paint.size() == shell.paint.size() + 6, "gear only when it is down");
    // Every edge has a polygon on both sides, but for the outside of the deck and the
    // edge of the cockpit.
    using Key = std::tuple<float, float, float>;
    auto key = [](Cockpit::Point p) { return Key{p.x, p.y, p.z}; };
    std::map<std::pair<Key, Key>, int> uses;
    check(!shell.paint.empty() && shell.paint.size() % 3 == 0, "airframe triangles");
    for (size_t i = 0; i + 2 < shell.paint.size(); i += 3)
      for (size_t k = 0; k < 3; ++k) {
        const Key a = key(shell.paint[i + k].p), b = key(shell.paint[i + (k + 1) % 3].p);
        ++uses[{std::min(a, b), std::max(a, b)}];
      }
    std::map<Key, int> cockpit;
    for (const auto& p : F29Panel::outer_edge()) cockpit[key(p)] = 1;
    int cockpit_edges = 0, deck_edges = 0, holes = 0;
    for (const auto& [edge, n] : uses) {
      const auto& [a, b] = edge;
      if (n == 2) continue;
      if (n == 1 && cockpit.count(a) && cockpit.count(b)) ++cockpit_edges;
      else if (n == 1 && std::abs(std::get<0>(a)) > 1.2f && std::abs(std::get<0>(b)) > 1.2f) ++deck_edges;
      else ++holes;
    }
    check(holes == 0, "no holes between cockpit and airframe");
    check(cockpit_edges == int(cockpit.size()) && deck_edges == 4, "coaming around the whole cockpit");
  }

  // Control interpolation.
  const did::Controls a{.forward = -1, .right = 0.5f, .power = 0.f};
  const did::Controls b{.forward = 1, .right = 0.f, .power = 1.15f};
  const auto half = did::mix(a, b, 0.5f);
  check(did::mix(a, b, 0.f) == a && did::mix(a, b, 1.f) == b, "control mix endpoints");
  check(half.forward == 0.f && half.right == 0.25f && half.power > 0.5f && half.power < 0.6f, "control mix midpoint");

  return failures ? 1 : 0;
}
