// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "did/smooth.hpp"

#include <algorithm>
#include <cmath>

namespace did {

Smooth::Smooth(const Viewport& viewport, int scale, bool specks)
    : Painter(viewport), scale_(scale), width_((viewport.max_x + 1) * scale), height_((viewport.max_y + 1) * scale),
      px_(size_t(width_) * size_t(height_)), ground_(specks ? px_.size() : 0), shades_(ground_.size()) {}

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
  // An edge exactly between two rows or columns belongs to the first.
  constexpr double EDGE = 1e-6;
  const int first = std::max(0, int(std::floor(top + EDGE)));
  const int last = std::max(first, int(std::min(height_ - 1.0, std::floor(bottom - EDGE))));
  if (first >= height_) return;
  for (int y = first; y <= last; ++y) {
    const double at = std::clamp(y + 0.5, top, bottom) / scale_;
    double left = 1e30, right = -1e30;
    for (size_t i = 0; i < p.size(); ++i) {
      Point a = p[i], b = p[(i + 1) % p.size()];
      if (a.y > b.y) std::swap(a, b);
      if (at < a.y || at > b.y) continue;
      const double x = b.y > a.y ? a.x + (b.x - a.x) * (at - a.y) / (b.y - a.y) : a.x;
      const double other = b.y > a.y ? x : b.x;
      left = std::min({left, x, other});
      right = std::max({right, x, other});
    }
    left *= scale_;
    right *= scale_;
    if (right < 0 || left >= width_ || right < left) continue;
    uint8_t* row = &px_[size_t(y) * size_t(width_)];
    const int start = std::max(0, int(left + EDGE)), end = std::max(start, int(std::min(right - EDGE, width_ - 1.0)));
    if (start >= width_) continue;
    for (int x = start; x <= end; ++x) row[x] = uint8_t(f.odd | (f.even == KEEP ? row[x] & 0xF0 : f.even << 4));
    if (!ground_.empty()) std::fill(&ground_[size_t(y) * size_t(width_)] + start, &ground_[size_t(y) * size_t(width_)] + end + 1, uint8_t(on_ground()));
  }
}

}  // namespace did
