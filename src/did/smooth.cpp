// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "did/smooth.hpp"

#include <algorithm>
#include <cmath>

namespace did {

Smooth::Smooth(const Viewport& viewport, int scale, bool specks, bool haze)
    : Painter(viewport), scale_(scale), width_((viewport.max_x + 1) * scale), height_((viewport.max_y + 1) * scale),
      px_(size_t(width_) * size_t(height_)), ground_(specks ? px_.size() : 0), shades_(ground_.size()),
      haze_(haze ? px_.size() : 0) {}

void Smooth::mark(const std::vector<Point>& p, double shade) {
  if (ground_.empty()) return;
  // They are so small that their corners do not matter.
  double x = 0, y = 0, w = 0, h = 0;
  for (const Point& q : p) { x += q.x * scale_ / 4; y += q.y * scale_ / 4; }
  for (const Point& q : p) { w = std::max(w, std::abs(q.x * scale_ - x)); h = std::max(h, std::abs(q.y * scale_ - y)); }
  const int columns = std::max(1, int(std::lround(2 * w))), rows = std::max(1, int(std::lround(2 * h)));
  const int left = int(std::floor(x - columns / 2.0 + .5)), top = int(std::floor(y - rows / 2.0 + .5));
  for (int j = std::max(0, top); j < std::min(height_, top + rows); ++j)
    for (int i = std::max(0, left); i < std::min(width_, left + columns); ++i) {
      const size_t at = size_t(j) * size_t(width_) + size_t(i);
      if (ground_[at]) shades_[at] = int8_t(std::lround(127 * std::clamp(shade, -1.0, 1.0)));
    }
}

// Everything touched in the middle of a row, so that nothing gets too thin to
// be seen; the original does the same.
void Smooth::fill(const std::vector<Point>& p, int style) {
  double top = p[0].y, bottom = p[0].y;
  for (const Point& q : p) { top = std::min(top, q.y); bottom = std::max(bottom, q.y); }
  top *= scale_;
  bottom *= scale_;
  if (bottom < 0 || top >= height_) return;
  const Fill f = FILL[style];
  const bool want_haze = !haze_.empty();
  const Surface surf = surface();
  const auto& pos = positions();
  const Projection& proj = projection();
  const Position d = down();
  const double ground_k = altitude() * (d.x * d.x + d.y * d.y + d.z * d.z);
  auto to_haze = [](double dist) { return uint8_t(std::lround(255.0 * haze_amount(dist))); };
  // An edge exactly between two rows or columns belongs to the first.
  constexpr double EDGE = 1e-6;
  const int first = std::max(0, int(std::floor(top + EDGE)));
  const int last = std::max(first, int(std::min(height_ - 1.0, std::floor(bottom - EDGE))));
  if (first >= height_) return;
  for (int y = first; y <= last; ++y) {
    const double at = std::clamp(y + 0.5, top, bottom) / scale_;
    double left = 1e30, right = -1e30;
    double l_ux = 0, l_uy = 0, l_w = 1, r_ux = 0, r_uy = 0, r_w = 1;
    for (size_t i = 0; i < p.size(); ++i) {
      const size_t j = (i + 1) % p.size();
      Point a = p[i], b = p[j];
      size_t ia = i, ib = j;
      if (a.y > b.y) { std::swap(a, b); std::swap(ia, ib); }
      if (at < a.y || at > b.y) continue;
      const double t = b.y > a.y ? (at - a.y) / (b.y - a.y) : 0.0;
      const double x = b.y > a.y ? a.x + (b.x - a.x) * t : a.x;
      const double other = b.y > a.y ? x : b.x;
      auto consider = [&](double ex, double ux, double uy, double w) {
        if (ex < left) { left = ex; l_ux = ux; l_uy = uy; l_w = w; }
        if (ex > right) { right = ex; r_ux = ux; r_uy = uy; r_w = w; }
      };
      if (want_haze && surf == Surface::Plain) {
        const Position &pa = pos[ia], &pb = pos[ib];
        const double wa = 1.0 / pa.z, wb = 1.0 / pb.z;
        if (b.y > a.y) {
          consider(x, pa.x * wa + (pb.x * wb - pa.x * wa) * t,
                      pa.y * wa + (pb.y * wb - pa.y * wa) * t,
                      wa + (wb - wa) * t);
        } else {
          consider(a.x, pa.x * wa, pa.y * wa, wa);
          consider(b.x, pb.x * wb, pb.y * wb, wb);
        }
      } else {
        left = std::min({left, x, other});
        right = std::max({right, x, other});
      }
    }
    left *= scale_;
    right *= scale_;
    if (right < 0 || left >= width_ || right < left) continue;
    const size_t row_off = size_t(y) * size_t(width_);
    uint8_t* row = &px_[row_off];
    const int start = std::max(0, int(left + EDGE)), end = std::max(start, int(std::min(right - EDGE, width_ - 1.0)));
    if (start >= width_) continue;
    for (int x = start; x <= end; ++x) row[x] = uint8_t(f.odd | (f.even == KEEP ? row[x] & 0xF0 : f.even << 4));
    if (!ground_.empty()) std::fill(&ground_[row_off] + start, &ground_[row_off] + end + 1, uint8_t(on_ground()));
    if (!want_haze) continue;
    uint8_t* hrow = &haze_[row_off];
    if (surf == Surface::Sky) {
      std::fill(hrow + start, hrow + end + 1, uint8_t(0));
    } else if (surf == Surface::Ground) {
      const double ry = ((y + 0.5) / scale_ - proj.cy) / proj.fy;
      const double base = ry * d.y + d.z;
      for (int x = start; x <= end; ++x) {
        const double rx = ((x + 0.5) / scale_ - proj.cx) / proj.fx;
        const double denom = rx * d.x + base;
        hrow[x] = denom > 1e-6 ? to_haze(ground_k / denom * std::sqrt(rx * rx + ry * ry + 1.0)) : 255;
      }
    } else {
      const double span = right - left;
      for (int x = start; x <= end; ++x) {
        const double s = span > 1e-9 ? std::clamp((x + 0.5 - left) / span, 0.0, 1.0) : 0.0;
        const double w = l_w + (r_w - l_w) * s;
        const double ux = l_ux + (r_ux - l_ux) * s;
        const double uy = l_uy + (r_uy - l_uy) * s;
        hrow[x] = to_haze(std::sqrt(ux * ux + uy * uy + 1.0) / w);
      }
    }
  }
}

}  // namespace did
