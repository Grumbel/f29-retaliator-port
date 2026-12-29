// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The player's own aircraft around the 3D cockpit: the model that is in the
// game's memory without its canopy glass, and a coaming that closes the gap
// between that opening and the cockpit. Seat coordinates as in vr_cockpit.hpp.
#pragma once

#include "did/scene.hpp"
#include "vr_cockpit.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace vr {

struct Airframe : Cockpit {
  using Loop = std::vector<Point>;

  // Joins two closed loops around the seat, both seen as angles about the
  // vertical, by one strip of triangles that uses every edge of either once.
  void join(unsigned colour, Loop inner, Loop outer) {
    if (inner.size() < 3 || outer.size() < 3) return;
    auto angle = [](const Point& p) { return std::atan2(p.x, p.z); };
    auto sort = [&](Loop& loop) {
      float turned = 0;
      for (size_t i = 0; i < loop.size(); ++i)
        turned += std::remainder(angle(loop[(i + 1) % loop.size()]) - angle(loop[i]), 2 * PI_F);
      if (turned < 0) std::reverse(loop.begin(), loop.end());
      std::rotate(loop.begin(), std::min_element(loop.begin(), loop.end(), [&](const Point& a, const Point& b) {
                    return angle(a) < angle(b);
                  }), loop.end());
    };
    sort(inner);
    sort(outer);
    auto at = [&](const Loop& loop, size_t i) {
      return angle(loop[i % loop.size()]) + (i >= loop.size() ? 2 * PI_F : 0.f);
    };
    const Point below{0, -2, 0};
    for (size_t i = 0, j = 0; i < inner.size() || j < outer.size();) {
      const Point &a = inner[i % inner.size()], &b = outer[j % outer.size()];
      if (j == outer.size() || (i < inner.size() && at(inner, i + 1) <= at(outer, j + 1))) {
        ++i;
        facet(colour, below, {a, inner[i % inner.size()], b});
      } else {
        ++j;
        facet(colour, below, {a, outer[j % outer.size()], b});
      }
    }
  }

  // The outline of a surface made of polygons: the edges that only one has.
  // Empty if that is not a single loop.
  static std::vector<int> outline(const std::vector<std::vector<int>>& polygons) {
    std::map<std::pair<int, int>, int> uses;
    for (const auto& p : polygons)
      for (size_t i = 0; i < p.size(); ++i) ++uses[std::minmax(p[i], p[(i + 1) % p.size()])];
    std::map<int, std::vector<int>> next;
    for (const auto& [edge, n] : uses) {
      if (n != 1) continue;
      next[edge.first].push_back(edge.second);
      next[edge.second].push_back(edge.first);
    }
    if (next.empty()) return {};
    std::vector<int> loop;
    int before = -1, at = next.begin()->first;
    do {
      const auto& n = next[at];
      if (n.size() != 2) return {};
      loop.push_back(at);
      before = std::exchange(at, n[0] == before ? n[1] : n[0]);
    } while (at != loop[0] && loop.size() <= next.size());
    return loop.size() == next.size() ? loop : std::vector<int>{};
  }
};

// Reads SWAPFSW.3D or SWAPATF.3D from the game's memory. `flags` are those of the
// plane (bit 0: gear down). `lid` also closes the opening itself, for a cockpit
// that does not fill it.
inline Airframe build_airframe(const did::Guest& g, uint32_t model, int plane_type, uint16_t flags,
                               const std::array<uint32_t, did::FILLS>& colours, bool lid = false) {
  Airframe shell;
  if (!model) return shell;
  try {
    // The mesh with the most detail is level 5.
    const uint32_t field = model + 4 * 5 + 2;
    const uint32_t mesh = field + 2 + uint32_t(int32_t(g.s16(field)));
    const int count = g.u16(mesh);
    if (count <= 0 || count > 512) return shell;

    // Where the pilot's eyes are in the model (y down, z forward). The opening
    // is then level with the rails or below them, and as long as the cockpit.
    // The scale gives a wingspan of about 10 m.
    constexpr float scale = 0.14f;
    const float eye_y = plane_type ? -7.4f : -6.0f, eye_z = plane_type ? 22.0f : 24.0f;
    std::vector<Cockpit::Point> at(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
      const uint32_t v = mesh + 2 + uint32_t(6 * i);
      at[size_t(i)] = {float(-g.s16(v)) * scale, (eye_y - float(g.s16(v + 2))) * scale,
                       (float(g.s16(v + 4)) - eye_z) * scale};
    }

    std::set<std::pair<int, std::vector<int>>> known;
    std::vector<std::vector<int>> glass;
    did::every_polygon(g, mesh + 2 + uint32_t(6 * count), flags, count, [&](int style, const int* v, int n) {
      if (style == 32 || style == 33) return;  // shadows
      std::vector<int> p(v, v + n);
      std::rotate(p.begin(), std::min_element(p.begin(), p.end()), p.end());
      if (!known.emplace(style, p).second) return;
      if (style == 6 || style == 15 || style == 23) {
        glass.push_back(std::move(p));
        return;
      }
      const unsigned rgb = colours[size_t(style)] & 0xFFFFFFu;
      for (size_t i = 2; i < p.size(); ++i)
        for (int k : {p[0], p[i - 1], p[i]}) shell.paint.emplace_back(at[size_t(k)], rgb);
    });

    Airframe::Loop rim;
    for (int i : Airframe::outline(glass)) rim.push_back(at[size_t(i)]);
    const auto edge = F29Panel::outer_edge();
    shell.join(colours[17] & 0xFFFFFFu, edge, rim);
    if (lid)
      for (size_t i = 0; i < edge.size(); ++i)
        shell.facet(cockpit_paint::dark, {0, -2, 0}, {{0, -.26f, 0}, edge[i], edge[(i + 1) % edge.size()]});
  } catch (const std::runtime_error&) {
    shell.paint.clear();
  }
  return shell;
}

}  // namespace vr
