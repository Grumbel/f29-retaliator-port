// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "did/smooth.hpp"

#include <algorithm>
#include <cmath>

namespace did {

Smooth::Smooth(const Viewport& viewport, int scale)
    : Painter(viewport), scale_(scale), width_((viewport.max_x + 1) * scale), height_((viewport.max_y + 1) * scale),
      px_(size_t(width_) * size_t(height_)) {}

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
  }
}

}  // namespace did
