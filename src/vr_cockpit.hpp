// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Full 3D cockpit interior, three-plate live instrument panel and animated flight
// controls. The airframe around it is in vr_airframe.hpp.
//
// Seat coordinates are in metres: x left, y up, z forward; pilot eye at origin.
#pragma once

#include "did/frame.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace vr {

inline constexpr float PI_F = 3.14159265358979323846f;

namespace cockpit_paint {
// F-29 Retaliator's warm titanium/khaki-grey cockpit aesthetic with hazard accents.
inline constexpr unsigned light = 0x868478, mid = 0x5c5b52, dark = 0x383834, black = 0x141416,
                          white = 0xd0cec4, red = 0xc8341c, amber = 0xdca824, olive = 0x4e5642,
                          panel = 0x464640;
}  // namespace cockpit_paint

struct Cockpit {
  struct Point {
    float x, y, z;
  };
  struct Painted {
    Point p;
    uint8_t r, g, b, pad = 0;
    Painted(Point pos, unsigned rgb) : p(pos), r(rgb >> 16 & 255), g(rgb >> 8 & 255), b(rgb & 255) {}
    unsigned colour() const { return (unsigned(r) << 16) | (unsigned(g) << 8) | b; }
  };
  std::vector<Painted> paint;

  void face(Painted a, Painted b, Painted c, Painted d) { paint.insert(paint.end(), {a, b, c, a, c, d}); }

  void quad(unsigned colour, Point a, Point b, Point c, Point d) {
    face({a, colour}, {b, colour}, {c, colour}, {d, colour});
  }

  static unsigned shade(unsigned rgb, float k) {
    auto ch = [k](unsigned c) { return unsigned(std::clamp(float(c & 255) * k, 0.f, 255.f)); };
    return ch(rgb >> 16) << 16 | ch(rgb >> 8) << 8 | ch(rgb);
  }

  // Flat shading as in DID's models: one colour per face away from `inside`.
  void facet(unsigned colour, Point inside, std::initializer_list<Point> corners) {
    const Point* p = corners.begin();
    const Point u{p[1].x - p[0].x, p[1].y - p[0].y, p[1].z - p[0].z};
    const Point v{p[2].x - p[0].x, p[2].y - p[0].y, p[2].z - p[0].z};
    Point n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
    float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    if (len <= 0) return;
    if (n.x * (p[0].x - inside.x) + n.y * (p[0].y - inside.y) + n.z * (p[0].z - inside.z) < 0) len = -len;
    const unsigned c = shade(colour, .74f + (.30f * n.y - .16f * n.z + .08f * n.x) / len);
    for (size_t i = 2; i < corners.size(); ++i)
      paint.insert(paint.end(), {{p[0], c}, {p[i - 1], c}, {p[i], c}});
  }

  template <size_t N>
  void loft(unsigned colour, std::initializer_list<std::array<Point, N>> sections) {
    auto middle = [](const std::array<Point, N>& s) {
      Point m{};
      for (const auto& p : s) m = {m.x + p.x / float(N), m.y + p.y / float(N), m.z + p.z / float(N)};
      return m;
    };
    auto cap = [&](const std::array<Point, N>& s, Point inside) {
      const Point m = middle(s);
      for (size_t i = 0; i < N; ++i) facet(colour, inside, {m, s[i], s[(i + 1) % N]});
    };
    for (auto it = sections.begin(); it + 1 != sections.end(); ++it) {
      const auto &a = it[0], &b = it[1];
      const Point m = middle(a), n = middle(b);
      const Point inside{(m.x + n.x) / 2, (m.y + n.y) / 2, (m.z + n.z) / 2};
      for (size_t i = 0; i < N; ++i) {
        const size_t j = (i + 1) % N;
        facet(colour, inside, {a[i], a[j], b[j]});
        facet(colour, inside, {a[i], b[j], b[i]});
      }
    }
    cap(*sections.begin(), middle(*(sections.begin() + 1)));
    cap(*(sections.end() - 1), middle(*(sections.end() - 2)));
  }

  static std::array<Point, 8> octagon(float x, float y, float z, float rx, float rz, float cut = .4142f) {
    return {{{x + rx, y, z - rz * cut}, {x + rx, y, z + rz * cut}, {x + rx * cut, y, z + rz},
             {x - rx * cut, y, z + rz}, {x - rx, y, z + rz * cut}, {x - rx, y, z - rz * cut},
             {x - rx * cut, y, z - rz}, {x + rx * cut, y, z - rz}}};
  }

  void block(unsigned colour, Point a, Point b) {
    loft<4>(colour, {{{{a.x, a.y, a.z}, {b.x, a.y, a.z}, {b.x, a.y, b.z}, {a.x, a.y, b.z}}},
                     {{{a.x, b.y, a.z}, {b.x, b.y, a.z}, {b.x, b.y, b.z}, {a.x, b.y, b.z}}}});
  }

  void box(unsigned colour, Point a, Point b) {
    const Point c{b.x, a.y, a.z}, d{a.x, a.y, b.z}, e{a.x, b.y, a.z};
    const Point f{b.x, b.y, a.z}, g{a.x, b.y, b.z}, h{b.x, a.y, b.z};
    quad(colour, e, f, b, g);
    quad(colour, a, c, h, d);
    const unsigned side = (colour & 0xfefefe) >> 1;
    quad(side, a, e, g, d);
    quad(side, c, f, b, h);
    quad(side, a, c, f, e);
    quad(side, d, h, b, g);
  }

  // Plain tub around the flat panel in hybrid VR mode.
  void build_hybrid_tub(float half_w, float bottom, float front) {
    using namespace cockpit_paint;
    paint.clear();
    constexpr float rear = -.78f;
    const float sill_y = bottom * .42f;
    box(dark, {-half_w, -1.05f, front}, {half_w, sill_y, front + .10f});
    box(mid, {-.55f, -1.05f, rear - .14f}, {.55f, -.26f, rear});
    box(olive, {-.23f, -.80f, -.38f}, {.23f, -.64f, .20f});
    box(olive, {-.22f, -.66f, -.54f}, {.22f, -.15f, -.36f});
    box(dark, {-.115f, -.20f, -.60f}, {.115f, .04f, -.47f});
    box(mid, {-half_w - .016f, bottom - .024f, front - .02f}, {half_w + .016f, bottom, front + .04f});
    for (float s : {-1.f, 1.f}) {
      const float x = s * .52f, w = s * half_w;
      quad(dark, {x, -1.05f, rear}, {x, -.26f, rear}, {w, sill_y, front}, {w, -1.05f, front});
      quad(black, {x, -1.f, rear}, {w, -1.f, front}, {0, -1.f, front}, {0, -1.f, rear});
      quad(light, {x, -.26f, rear}, {w, sill_y, front}, {w + s * .07f, sill_y - .01f, front},
           {x + s * .07f, -.27f, rear});
      box(dark, {s * .27f, -1.f, rear}, {s * .51f, -.44f, .42f});
    }
    auto arc = [=](int i, float r, float dz) -> Point {
      const float a = float(i) * PI_F / 20;
      return {half_w * r * std::cos(a), sill_y + .62f * r * std::sin(a), front - .24f * std::sin(a) + dz};
    };
    for (int i = 0; i < 20; ++i) {
      quad(mid, arc(i, 1, 0), arc(i + 1, 1, 0), arc(i + 1, 1.055f, 0), arc(i, 1.055f, 0));
      quad(dark, arc(i, 1, 0), arc(i + 1, 1, 0), arc(i + 1, 1, .035f), arc(i, 1, .035f));
    }
  }
};

// Animated stick (pitch/roll), throttle lever (with afterburner detent), and rudder pedals.
inline Cockpit moving_controls(did::Controls state) {
  using namespace cockpit_paint;
  Cockpit mesh;
  auto oct = Cockpit::octagon;

  // Center control stick: shaft, contoured grip, trigger, weapon release button, hat.
  mesh.loft<8>(light, {oct(0, -.70f, .29f, .013f, .013f, .4142f), oct(0, -.52f, .29f, .013f, .013f, .4142f)});
  mesh.loft<8>(dark, {oct(0, -.52f, .29f, .029f, .033f, .5f), oct(0, -.49f, .29f, .020f, .025f, .5f),
                      oct(0, -.415f, .296f, .022f, .027f, .5f), oct(0, -.395f, .294f, .033f, .035f, .5f),
                      oct(0, -.365f, .290f, .033f, .033f, .5f)});
  mesh.block(mid, {-.006f, -.445f, .32f}, {.006f, -.402f, .335f});
  // Red weapon release button and grey trim hat on stick head.
  mesh.loft<8>(red, {oct(-.013f, -.365f, .290f, .010f, .010f, .4142f), oct(-.013f, -.355f, .290f, .009f, .009f, .4142f)});
  mesh.loft<8>(mid, {oct(.013f, -.365f, .296f, .008f, .008f, .4142f), oct(.013f, -.352f, .296f, .008f, .008f, .4142f)});
  // Pivot entire stick around the floor joint.
  const float pitch = state.forward * .30f, roll = state.right * .33f;
  const float cp = std::cos(pitch), sp = std::sin(pitch), cr = std::cos(roll), sr = std::sin(roll);
  for (auto& vertex : mesh.paint) {
    auto& p = vertex.p;
    const float y = p.y + .70f, z = p.z - .29f;
    const float u = y * cp - z * sp;
    p = {p.x * cr - u * sr, p.x * sr + u * cr - .70f, y * sp + z * cp + .29f};
  }

  // Twin throttle levers on the left console (x > 0 is left).
  const float tz = .06f + .24f * state.power;
  for (float x : {.355f, .415f}) {
    mesh.block(light, {x - .006f, -.43f, tz - .010f}, {x + .006f, -.345f, tz + .010f});
    mesh.loft<8>(dark, {oct(x, -.345f, tz, .024f, .034f, .5f), oct(x, -.335f, tz, .027f, .040f, .5f),
                        oct(x, -.305f, tz, .027f, .040f, .5f), oct(x, -.292f, tz, .021f, .030f, .5f)});
    mesh.box(white, {x - .018f, -.2925f, tz - .003f}, {x + .018f, -.2915f, tz + .003f});
  }

  // Gear, flap and brake levers outboard of the throttles: forward and up is
  // off, pulled back is on. Their lamps are on the panel ahead of them.
  auto lever = [&](float z, float state, unsigned paint, bool wheel) {
    const float a = .50f - 1.05f * state, c = std::cos(a), s = std::sin(a);
    constexpr float x = .500f, y = -.432f;
    // Across the lever, along it from the pivot, and in front of it.
    auto at = [&](float dx, float up, float dz) -> Cockpit::Point {
      return {x + dx, y + up * c - dz * s, z + up * s + dz * c};
    };
    auto stem = [&](float up) -> std::array<Cockpit::Point, 4> {
      return {{at(-.004f, up, -.004f), at(.004f, up, -.004f), at(.004f, up, .004f), at(-.004f, up, .004f)}};
    };
    mesh.loft<4>(light, {stem(0), stem(.070f)});
    if (wheel) {
      auto disc = [&](float dx, float radius) {
        std::array<Cockpit::Point, 8> p;
        for (int i = 0; i < 8; ++i) {
          const float t = (float(i) + .5f) * PI_F / 4;
          p[size_t(i)] = at(dx, .082f + radius * std::sin(t), radius * std::cos(t));
        }
        return p;
      };
      mesh.loft<8>(paint, {disc(-.011f, .016f), disc(-.007f, .021f), disc(.007f, .021f), disc(.011f, .016f)});
      mesh.loft<8>(dark, {disc(-.0125f, .008f), disc(.0125f, .008f)});
    } else {
      auto grip = [&](float up, float w, float d) -> std::array<Cockpit::Point, 4> {
        return {{at(-w, up, -d), at(w, up, -d), at(w, up, d), at(-w, up, d)}};
      };
      mesh.loft<4>(paint, {grip(.062f, .010f, .007f), grip(.068f, .012f, .009f), grip(.088f, .012f, .009f), grip(.094f, .010f, .007f)});
    }
  };
  lever(.31f, state.gear, light, true);
  lever(.19f, state.flaps, mid, false);
  lever(.07f, state.brakes, amber, false);

  // Footwell rudder pedals.
  for (float s : {-1.f, 1.f}) {
    const float x = s * .15f, front = .58f;
    auto plate = [&](float dy, float w, float dz) -> std::array<Cockpit::Point, 4> {
      auto pt = [&](float px, float k) -> Cockpit::Point {
        return {x + px, -.69f + dy + k * .010f, front + dy * .5f + dz + k * -.018f};
      };
      return {{pt(-w, 1), pt(w, 1), pt(w, -1), pt(-w, -1)}};
    };
    mesh.loft<4>(mid, {plate(-.07f, .048f, 0), plate(.07f, .056f, 0)});
    for (int i = -1; i <= 1; ++i) {
      const float y = float(i) * .042f;
      mesh.loft<4>(dark, {plate(y - .008f, .040f, -.010f), plate(y + .008f, .040f, -.010f)});
    }
    mesh.block(dark, {x - .012f, -.72f, front + .015f}, {x + .012f, -.69f, .81f});
  }
  return mesh;
}

struct CockpitInterior : Cockpit {
  static constexpr float width = .53f, rear = -.78f;
  static constexpr float rear_end = rear - .12f, rail_front = .90f;
  static constexpr float front = .82f;  // of the footwell; the opening of the F-29 ends at .84

  static Point sill(float s, float x, float z, float dy = 0) {
    return {s * x, -.25f + (z - rear) * .042f + dy, z};
  }

  void tub() {
    using namespace cockpit_paint;
    box(black, {-width, -1.02f, rear}, {width, -1.f, front});
    box(black, {-width, -1.f, front - .02f}, {width, -.20f, front});
    block(dark, {-.545f, -1.02f, rear_end}, {.545f, -.25f, rear});
    for (float s : {-1.f, 1.f}) {
      const unsigned wall = shade(dark, .72f);
      quad(wall, {s * width, -1.f, rear}, sill(s, width, rear), sill(s, width, front), {s * width, -1.f, front});
      // Beveled canopy sill rail (inspired by F-29's F3/F4 side cockpit views).
      auto rail = [&](float z) -> std::array<Point, 4> {
        return {{sill(s, .510f, z, -.032f), sill(s, .510f, z), sill(s, .585f, z), sill(s, .585f, z, -.032f)}};
      };
      loft<4>(light, {rail(rear_end), rail(rail_front)});
      // Hazard stripe bar on the aft sill, matching view_f3 / view_f4.
      for (int k = 0; k < 5; ++k) {
        const float z0 = -.62f + .040f * float(k);
        const unsigned c = (k & 1) ? black : amber;
        quad(c, sill(s, .512f, z0, .001f), sill(s, .560f, z0, .001f),
             sill(s, .560f, z0 + .038f, .001f), sill(s, .512f, z0 + .038f, .001f));
      }
      // Side grab handle mounted along the sill.
      block(white, sill(s, .505f, -.30f, -.035f), sill(s, .488f, -.28f, -.020f));
      block(white, sill(s, .505f, -.06f, -.035f), sill(s, .488f, -.04f, -.020f));
      block(white, sill(s, .494f, -.30f, -.033f), sill(s, .486f, -.04f, -.022f));
      console(s);
    }
  }

  void console(float s) {
    using namespace cockpit_paint;
    auto slab = [&](unsigned c, float x0, float y0, float z0, float x1, float y1, float z1) {
      block(c, {s * x0, y0, z0}, {s * x1, y1, z1});
    };
    slab(dark, .275f, -1.f, rear, .528f, -.44f, .42f);
    for (int i = 0; i < 3; ++i) {
      const float z = -.36f + .26f * float(i);
      if (s > 0 && i > 0) break;  // front-left holds the throttle quadrant
      slab(black, .295f, -.44f, z, .505f, -.436f, z + .235f);
      for (int j = 0; j < 4; ++j) {
        const float x = s * (.322f + .052f * float(j));
        block(i == 2 && j == 0 ? amber : light, {x - .013f, -.436f, z + .04f}, {x + .013f, -.424f, z + .066f});
      }
      for (int j = 0; j < 2; ++j) {
        const float x = s * (.350f + .100f * float(j)), u = z + .15f;
        loft<8>(mid, {octagon(x, -.436f, u, .024f, .024f), octagon(x, -.410f, u, .020f, .020f)});
        box(white, {x - .002f, -.410f, u}, {x + .002f, -.409f, u + .018f});
      }
    }
    if (s < 0) return;
    // Left throttle quadrant track with idle, military, and afterburner marks.
    block(mid, {.300f, -.44f, -.06f}, {.470f, -.425f, .37f});
    // Slots of the gear, flap and brake levers.
    block(mid, {.478f, -.44f, .01f}, {.522f, -.432f, .385f});
    for (float z : {.07f, .19f, .31f}) {
      box(black, {.493f, -.432f, z - .040f}, {.507f, -.431f, z + .040f});
      for (float dz : {-.044f, .044f}) box(white, {.483f, -.432f, z + dz - .0015f}, {.489f, -.431f, z + dz + .0015f});
    }
    for (float x : {.355f, .415f}) box(black, {x - .010f, -.425f, -.03f}, {x + .010f, -.424f, .35f});
    for (float power : {0.f, .5f, 1.f, 1.15f}) {
      const float z = .06f + .24f * power;
      box(power > 1.f ? amber : white, {.312f, -.425f, z - .002f}, {.336f, -.424f, z + .002f});
    }
  }

  void canopy() {
    using namespace cockpit_paint;
    constexpr int steps = 20;
    constexpr float base = -.19f, bow = .73f;
    auto arc = [](int i, float r, float dz) -> Point {
      const float a = float(i) * PI_F / steps;
      return {width * r * std::cos(a), base + .62f * r * std::sin(a), bow - .26f * std::sin(a) + dz};
    };
    for (int i = 0; i < steps; ++i) {
      auto section = [&](int j) -> std::array<Point, 4> {
        return {{arc(j, 1.f, .035f), arc(j, 1.f, 0), arc(j, 1.06f, 0), arc(j, 1.06f, .035f)}};
      };
      loft<4>(mid, {section(i), section(i + 1)});
    }
    // Rear frame of the canopy, behind the headrest.
    auto hoop = [](int i, float r, float dz) -> Point {
      const float a = float(i) * PI_F / steps;
      return {width * r * std::cos(a), -.27f + .50f * r * std::sin(a), -.84f - .10f * std::sin(a) + dz};
    };
    for (int i = 0; i < steps; ++i) {
      auto section = [&](int j) -> std::array<Point, 4> {
        return {{hoop(j, 1.f, .03f), hoop(j, 1.f, -.03f), hoop(j, 1.08f, -.03f), hoop(j, 1.08f, .03f)}};
      };
      loft<4>(mid, {section(i), section(i + 1)});
    }
  }

  void seat() {
    using namespace cockpit_paint;
    block(dark, {-.23f, -1.f, -.45f}, {.23f, -.70f, .16f});
    loft<8>(olive, {octagon(0, -.70f, -.12f, .22f, .29f, .85f), octagon(0, -.645f, -.12f, .22f, .29f, .85f),
                    octagon(0, -.62f, -.12f, .19f, .26f, .85f)});
    loft<8>(olive, {octagon(0, -.68f, -.47f, .22f, .07f, .8f), octagon(0, -.16f, -.52f, .20f, .06f, .8f)});
    loft<8>(dark, {octagon(0, -.16f, -.53f, .12f, .06f, .7f), octagon(0, .05f, -.54f, .11f, .05f, .7f)});
    block(dark, {-.25f, -1.f, rear}, {.25f, -.14f, -.59f});
    // Headrest pad and wings, harness with its buckle, and seat side rails.
    block(olive, {-.085f, -.09f, -.485f}, {.085f, .03f, -.470f});
    constexpr unsigned webbing = 0x8c8266;
    for (float s : {-1.f, 1.f}) {
      block(dark, {s * .115f, -.13f, -.57f}, {s * .150f, .04f, -.455f});
      auto strap = [&](float x, float y, float z) -> std::array<Point, 4> {
        return {{{s * x - .022f, y, z}, {s * x + .022f, y, z}, {s * x + .022f, y, z + .008f}, {s * x - .022f, y, z + .008f}}};
      };
      loft<4>(webbing, {strap(.075f, -.150f, -.470f), strap(.085f, -.300f, -.440f), strap(.060f, -.600f, -.396f)});
      block(light, {s * .085f - .026f, -.330f, -.440f}, {s * .085f + .026f, -.295f, -.424f});
      block(mid, {s * .232f, -.70f, -.44f}, {s * .252f, -.60f, .12f});
    }
    block(webbing, {-.19f, -.622f, -.235f}, {.19f, -.613f, -.190f});
    block(light, {-.035f, -.618f, -.245f}, {.035f, -.604f, -.180f});
    // Ejection pull handle between the knees.
    block(amber, {-.042f, -.62f, .13f}, {.042f, -.60f, .16f});
    // Rubber boot at the foot of the stick.
    loft<8>(black, {octagon(0, -1.f, .29f, .09f, .09f), octagon(0, -.72f, .29f, .08f, .08f),
                    octagon(0, -.66f, .29f, .022f, .022f)});
  }
};

// F-29 Retaliator three-plate hinged instrument panel + wide rounded HUD combiner.
//
// Panel coordinates are pixels of the original 320x200 screen (columns 0..320,
// rows 110..200). Both COCKPIT.RAW (F-29 FSW) and COCKPIT2.RAW (F-22 ATF) place
// all 11 live displays and annunciators at these exact coordinates. The DOS version
// has one panel for both planes, a little different: `dos` takes the pictures from there.
struct F29Panel : CockpitInterior {
  struct Vertex {
    Point p;
    float u, v;  // source pixel coordinates in 320x200
  };
  std::vector<Vertex> glass;

  static constexpr float pitch = .0033f, row_pitch = .0033f;  // matches FOCAL=256 (square angular px)
  static constexpr float hinge = 50, top = 110, bottom = 200;  // hinges at x=110 and x=210, between center and wings
  static constexpr float edge_left = -9, edge_right = 329;  // reach the side walls

  static constexpr float edge_top = top + 14.f * (14.f - edge_left) / 30.f;  // under the glareshield

  // Where the glareshield is bent; its ends are inside the canopy rails.
  struct Station { float x, y; };
  static constexpr Station stations[] = {{-16, top + 14}, {14, top}, {160.f - hinge, top},
                                         {160.f + hinge, top}, {306, top}, {336, top + 14}};
  static Point glareshield_front(Station s) {
    const float x = position(s.x, s.y - 3.5f, 0).x;
    return {x, -.20f, 1.02f - .24f * std::abs(x)};
  }

  // The closed outer edge of the cockpit: around the glareshield and along the
  // rails. What joins the cockpit to the fuselage starts here (vr_airframe.hpp).
  static std::vector<Point> outer_edge() {
    std::vector<Point> ring;
    for (const Station& s : stations) ring.push_back(glareshield_front(s));  // from left to right
    for (auto [s, z] : {std::pair{-1.f, rail_front - .015f}, {-1.f, 0.f}, {-1.f, rear_end + .01f},
                        {1.f, rear_end + .01f}, {1.f, 0.f}, {1.f, rail_front - .015f}})
      ring.push_back(sill(s, .572f, z, -.016f));
    return ring;
  }

  static Point position(float x, float y, float relief) {
    constexpr float tilt = .28f, fold = .36f;
    const float st = std::sin(tilt), ct = std::cos(tilt);
    const float d = 160.f - x, side = d < 0 ? -1.f : 1.f;
    const float wing = std::max(0.f, std::abs(d) - hinge);
    float along = d, out = relief;
    if (wing > 0) {
      along = side * (hinge + wing * std::cos(fold) - relief * std::sin(fold));
      out = wing * std::sin(fold) + relief * std::cos(fold);
    }
    along *= pitch;
    out *= pitch;
    const float down = (y - top) * row_pitch;
    return {along, -.180f - down * ct + out * st, .72f - down * st - out * ct};
  }

  explicit F29Panel(bool dos = false) : dos_(dos) {
    tub();
    canopy();
    seat();
    plates();
    glareshield();

    // Three multi-function displays (Left: Display 1, Center: Display 2, Right: Display 3).
    mfd({32, 143, 97, 198}, {32, 145, 97, 199}, 0, false, true);
    mfd({126, 143, 195, 198}, {128, 145, 193, 199}, 0, true, true);
    mfd({224, 143, 289, 198}, {224, 145, 288, 199}, 0, false, true);

    // Upper left wing: STALL lamp, Power/Fuel bar gauges, ARM lamp.
    instrument({31, 112, 56, 126}, {32, 114, 56, 127}, 0, 2.f);
    instrument({59, 112, 89, 128}, {60, 116, 89, 132}, 0, 2.f);
    instrument({92, 113, 108, 135}, {93, 114, 107, 136}, 0, 2.5f);
    instrument({0, 141, 29, 152}, {0, 143, 29, 154}, -4, 1.5f);
    // Below it the GEAR, FLAP and BRKS lamps, which the game draws only when they are lit.
    instrument({0, 153, 22, 198}, {0, 154, 22, 199}, 0, 2.f);

    // Center upper console: 6 warning annunciators (FUE/ENG/ALT/RD/WEP/COM) + message strip.
    instrument({112, 116, 207, 127}, {112, 119, 207, 130}, 0, 2.2f);
    instrument({116, 131, 204, 140}, {117, 133, 204, 142}, 0, 1.8f);

    // Upper right wing: right status box, round convex RWR scope, THREAT lamp, RUN lamp.
    instrument({212, 112, 224, 136}, {213, 114, 224, 138}, 0, 2.5f);
    rwr_scope();
    instrument({256, 112, 289, 128}, {257, 115, 288, 133}, 0, 2.f);
    instrument({296, 141, 319, 152}, {296, 141, 319, 150}, 4, 1.5f);
    guarded_switch();

    hud_combiner();
  }

private:
  const bool dos_;

  struct Rect {
    float l, t, r, b;
    Rect grow(float n) const { return {l - n, t - n, r + n, b + n}; }
    std::array<Point, 4> corners(float h) const {
      return {position(l, t, h), position(r, t, h), position(r, b, h), position(l, b, h)};
    }
  };

  void raised(unsigned colour, Rect base, Rect face_r, float h, float from = 0) {
    loft<4>(colour, {base.corners(from), face_r.corners(h)});
  }

  void plates() {
    using namespace cockpit_paint;
    constexpr float l = 160.f - hinge, r = 160.f + hinge;
    const Point behind = position(160, 155, -100);
    // Left angled wing, center plate, right angled wing.
    facet(panel, behind, {position(l, top, 0), position(l, bottom, 0), position(edge_left, bottom, 0),
                          position(edge_left, edge_top, 0), position(14, top, 0)});
    facet(panel, behind, {position(l, top, 0), position(r, top, 0), position(r, bottom, 0), position(l, bottom, 0)});
    facet(panel, behind, {position(r, top, 0), position(r, bottom, 0), position(edge_right, bottom, 0),
                          position(edge_right, edge_top, 0), position(306, top, 0)});
    // Hazard stripe above the left MFD (matching COCKPIT*.RAW).
    for (int k = 0; k < 6; ++k) {
      const Rect stripe{31.f + 4.5f * float(k), 133.f, 35.f + 4.5f * float(k), 138.f};
      const auto c = stripe.corners(0.6f);
      quad((k & 1) ? black : amber, c[0], c[1], c[2], c[3]);
    }
    // Seams at the hinges and quarter-turn fasteners.
    for (float x : {l, r}) {
      const auto c = Rect{x - .5f, top, x + .5f, bottom - 2.f}.corners(.3f);
      quad(black, c[0], c[1], c[2], c[3]);
    }
    for (auto [x, y] : {std::pair{20.f, 116.f}, {24.f, 135.f}, {107.f, 139.f}, {107.f, 195.f}, {113.5f, 113.f},
                        {206.5f, 113.f}, {113.5f, 195.f}, {206.5f, 195.f}, {213.f, 139.5f}, {214.f, 195.f},
                        {300.f, 116.f}, {296.f, 135.f}}) {
      raised(light, Rect{x, y, x, y}.grow(1.3f), Rect{x, y, x, y}.grow(.9f), .8f);
      const auto slot = Rect{x - .8f, y - .2f, x + .8f, y + .2f}.corners(.9f);
      quad(black, slot[0], slot[1], slot[2], slot[3]);
    }
    // Lower lip and underside running back to the footwell.
    for (auto [a, b] : {std::pair{edge_left, l}, {l, r}, {r, edge_right}}) {
      raised(light, {a, bottom - 2.f, b, bottom}, {a, bottom - 2.f, b, bottom}, 2.f);
      auto under = [](float x) -> Point {
        const Point p = position(x, bottom, 0);
        return {p.x, -.52f, front - .01f};
      };
      quad(shade(dark, .5f), position(a, bottom, 0), position(b, bottom, 0), under(b), under(a));
    }
  }

  void glareshield() {
    using namespace cockpit_paint;
    auto lip = [](Station s, float rise, float h) { return position(s.x, s.y - rise, h); };
    auto far = [](Station s) { return glareshield_front(s); };
    const Point below = position(160, 160, -30);
    for (size_t i = 0; i + 1 < std::size(stations); ++i) {
      const Station a = stations[i], b = stations[i + 1];
      facet(light, below, {lip(a, 0, 12), lip(b, 0, 12), lip(b, 3.5f, 12), lip(a, 3.5f, 12)});
      facet(dark, below, {lip(a, 3.5f, 12), lip(b, 3.5f, 12), far(b)});
      facet(dark, below, {lip(a, 3.5f, 12), far(b), far(a)});
      quad(black, lip(a, 0, 12), lip(b, 0, 12), lip(b, 0, 0), lip(a, 0, 0));
    }
    // Ends, down into the rails.
    for (const Station& s : {stations[0], stations[std::size(stations) - 1]}) {
      const Point a = lip(s, 3.5f, 12), b = far(s), c = lip(s, 0, 0);
      quad(shade(dark, .8f), a, b, {b.x, -.23f, b.z}, {a.x, -.23f, a.z});
      quad(shade(dark, .8f), a, c, {c.x, -.23f, c.z}, {a.x, -.23f, a.z});
    }
  }

  // `place` is where it is in the Amiga version, `dos` in the DOS version.
  void instrument(Rect place, Rect dos, float dx, float h = 2.f) {
    using namespace cockpit_paint;
    const Rect r{place.l + dx, place.t, place.r + dx, place.b};
    raised(dark, r.grow(1.4f), r.grow(.9f), h);
    face_uv(r, dos_ ? dos : place, h + .15f);
  }

  void face_uv(Rect r, Rect source, float h) {
    const auto p = r.corners(h);
    glass.insert(glass.end(), {{p[0], source.l, source.t},
                               {p[1], source.r, source.t},
                               {p[2], source.r, source.b},
                               {p[0], source.l, source.t},
                               {p[2], source.r, source.b},
                               {p[3], source.l, source.b}});
  }

  // Multi-function display with deep bezel and tactile softkey buttons.
  void mfd(Rect place, Rect dos, float dx, bool left_keys, bool right_keys) {
    using namespace cockpit_paint;
    const Rect r{place.l + dx, place.t, place.r + dx, place.b};
    const Rect frame{r.l - (left_keys ? 7.f : 3.f), r.t - 3.5f, r.r + (right_keys ? 7.f : 3.f), r.b + 2.5f};
    raised(dark, frame.grow(.8f), frame, 3.8f);
    raised(black, r.grow(.9f), r.grow(.5f), 4.1f, 3.8f);
    face_uv(r, dos_ ? dos : place, 4.2f);
    auto key = [&](float x, float y) {
      const Rect k{x - 2.0f, y - 2.2f, x + 2.0f, y + 2.2f};
      raised(light, k, k.grow(-.4f), 5.6f, 3.8f);
    };
    const float cy = (r.t + r.b) / 2.f;
    for (int i = -2; i <= 2; ++i) {
      const float y = cy + 9.5f * float(i);
      if (left_keys) key(r.l - 4.2f, y);
      if (right_keys) key(r.r + 4.2f, y);
    }
  }

  // The guarded lever painted below the RUN lamp.
  void guarded_switch() {
    using namespace cockpit_paint;
    const Rect plate{301, 156, 324, 197};
    raised(mid, plate, plate.grow(-1.f), 1.6f);
    for (int i = 0; i < 9; ++i) {
      const float y = 159.f + 4.f * float(i);
      const auto c = Rect{303.5f, y, 307.f, y + 4.f}.corners(1.8f);
      quad((i & 1) ? black : amber, c[0], c[1], c[2], c[3]);
    }
    raised(dark, {309.5f, 159, 321.5f, 194}, {310.f, 159.5f, 321.f, 193.5f}, 3.f, 1.6f);
    raised(black, {313.5f, 163, 317.5f, 190}, {313.5f, 163, 317.5f, 190}, 3.2f, 3.f);
    raised(light, {312.5f, 166, 318.5f, 174}, {313.5f, 167, 317.5f, 173}, 9.f, 3.2f);
  }

  // Circular domed RWR / threat scope on the upper right panel (centre 240, 125).
  void rwr_scope() {
    using namespace cockpit_paint;
    constexpr float cx = 240.f, cy = 125.f;
    raised(dark, Rect{225.f, 111.f, 255.f, 139.f}.grow(.5f), {225.f, 111.f, 255.f, 139.f}, 2.f);
    constexpr int steps = 24;
    auto dial = [&](int i, float radius, float h) -> Vertex {
      const float a = float(i % steps) * 2.f * PI_F / steps;
      const float x = cx + radius * std::cos(a), y = cy + radius * std::sin(a);
      return {position(x, y, h), x - (dos_ ? .5f : 0.f), y + (dos_ ? 1.f : 0.f)};
    };
    const Point behind = position(cx, cy, -100);
    for (int i = 0; i < steps; ++i) {
      facet(light, behind, {dial(i, 14.5f, 2.4f).p, dial(i + 1, 14.5f, 2.4f).p,
                            dial(i + 1, 13.0f, 2.4f).p, dial(i, 13.0f, 2.4f).p});
      const auto a = dial(i, 6.8f, 3.8f), b = dial(i + 1, 6.8f, 3.8f);
      const auto c = dial(i, 13.0f, 2.4f), d = dial(i + 1, 13.0f, 2.4f);
      glass.insert(glass.end(), {dial(0, 0, 4.3f), a, b, a, c, d, a, d, b});
    }
  }

  // F-29's signature wide rounded-top HUD combiner glass frame on the glare shield.
  // Sized to frame the live collimated HUD symbology (x=80..240, y=5..109 at FOCAL=256).
  void hud_combiner() {
    using namespace cockpit_paint;
    constexpr float r = .0035f;
    // Slight forward rake matching a fighter combiner.
    auto at = [](float x, float y) -> Point { return {x, y, .73f + .16f * y}; };
    auto bar = [&](unsigned col, Point a, Point b, float dx, float dy) {
      auto section = [&](Point p) -> std::array<Point, 4> {
        return {{{p.x - dx, p.y - dy, p.z - r}, {p.x + dx, p.y + dy, p.z - r},
                 {p.x + dx, p.y + dy, p.z + r}, {p.x - dx, p.y - dy, p.z + r}}};
      };
      loft<4>(col, {section(a), section(b)});
    };
    // Reflector base housing on top of the centre glare shield.
    block(mid, {-.135f, -.174f, .67f}, {.135f, -.165f, .76f});
    block(light, {-.115f, -.167f, .685f}, {.115f, -.159f, .745f});
    // Tapered lower mounting struts + rounded-corner combiner rim.
    for (float s : {-1.f, 1.f}) {
      block(dark, {s * .195f, -.200f, .69f}, {s * .240f, -.160f, .75f});
      // Lower angled strut flaring outward like F-29's combiner mount.
      bar(mid, at(s * .215f, -.165f), at(s * .255f, -.055f), .0065f, 0);
      // Vertical side rail.
      bar(light, at(s * .255f, -.055f), at(s * .255f, .135f), r, 0);
      // Rounded upper corner chamfer.
      bar(light, at(s * .255f, .135f), at(s * .228f, .165f), r, r);
      bar(light, at(s * .228f, .165f), at(s * .195f, .175f), 0, r);
    }
    // Top rim bar.
    bar(light, at(-.195f, .175f), at(.195f, .175f), 0, r);
  }
};

}  // namespace vr
