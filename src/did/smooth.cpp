// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "did/smooth.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace did {

namespace {
constexpr double NEAR = 16 * 65536.0;
constexpr double FOCAL = 256;
constexpr int INVERT = -1;
}  // namespace

Smooth::Smooth(const Guest& guest, const Viewport& viewport, int scale)
    : g(guest), view_(viewport), scale_(scale), width_((viewport.max_x + 1) * scale),
      height_((viewport.max_y + 1) * scale), px_(size_t(width_) * size_t(height_)) {}

// The original's whole coordinates are the centers of its pixels.
Smooth::Point Smooth::project(const Position& p) const {
  return {(view_.center_x + 0.5 + FOCAL * p.x / p.z) * scale_, (view_.center_y + 0.5 + FOCAL * p.y / p.z) * scale_};
}

void Smooth::begin(const Mesh& mesh) {
  mesh_ = mesh;
  camera_.clear();
  for (int i = 0; i < mesh.count; ++i) {
    const Vec v = transform(g, mesh, i);
    camera_.push_back({double(v.x), double(v.y), double(v.z)});
  }
}

// The volume spanned with the camera has the sign of the area on the screen,
// also if some of the vertices are behind the camera.
bool Smooth::turned_away(const int* v) const {
  const Position &a = camera_[size_t(v[0])], &b = camera_[size_t(v[1])], &c = camera_[size_t(v[2])];
  const double x = a.x * (b.y * c.z - b.z * c.y), y = a.y * (b.z * c.x - b.x * c.z), z = a.z * (b.x * c.y - b.y * c.x);
  return x + y + z < -1e-9 * (std::abs(x) + std::abs(y) + std::abs(z));
}

void Smooth::sky() {
  // How much the ray through a pixel goes down.
  const double mx = g.s16(0x8E12), my = g.s16(0x8E18), mz = g.s16(0x8E1E);
  for (int y = 0; y < height_; ++y) {
    const double dy = (y + 0.5) / scale_ - 0.5 - view_.center_y;
    auto down = [&](int x) { return mx * ((x + 0.5) / scale_ - 0.5 - view_.center_x) + my * dy + mz * FOCAL > 0; };
    // It changes at most once in a row.
    const bool left = down(0);
    int from = 0, to = width_;
    while (from < to) {
      const int middle = (from + to) / 2;
      if (down(middle) == left) from = middle + 1; else to = middle;
    }
    const auto row = px_.begin() + std::ptrdiff_t(y) * width_;
    std::fill(row, row + from, uint8_t((left ? GROUND : SKY) * 17));
    std::fill(row + from, row + width_, uint8_t((left ? SKY : GROUND) * 17));
  }
}

void Smooth::ground_dots() {
  const int height_above = g.s16(0x8E08);
  if (height_above >= 0 || uint16_t(height_above) < 0xDB00) return;
  const double x0 = -0xC00 - (g.s32(0x8E04) & 0x1FFFFFF) / 65536.0, y0 = -g.s32(0x8E08) / 65536.0;
  const double z0 = -0xC00 - (g.s32(0x8E0C) & 0x1FFFFFF) / 65536.0;
  double m[9];
  for (uint32_t i = 0; i < 9; ++i) m[i] = g.s16(0x8E10 + 2 * i);
  for (int i = 0; i < 13; ++i)
    for (int j = 0; j < 13; ++j) {
      const double x = x0 + j * 512, z = z0 + i * 512;
      const Position p{m[0] * x + m[1] * y0 + m[2] * z, m[3] * x + m[4] * y0 + m[5] * z, m[6] * x + m[7] * y0 + m[8] * z};
      if (p.z >= NEAR) square(project(p), p.z <= 0x400 * 65536.0 ? 2 : 1, INVERT);
    }
}

void Smooth::polygon(int style, const int* vertices, int n) {
  if (turned_away(vertices)) return;
  std::vector<Point> p;
  for (int i = 0; i < n; ++i) {
    const Position &a = camera_[size_t(vertices[i])], &b = camera_[size_t(vertices[(i + 1) % n])];
    if (a.z >= NEAR) p.push_back(project(a));
    if ((a.z >= NEAR) != (b.z >= NEAR)) {
      const double t = (NEAR - a.z) / (b.z - a.z);
      p.push_back(project(Position{a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), NEAR}));
    }
  }
  if (p.size() >= 3) fill(p, style);
}

// Everything touched in the middle of a row, so that nothing gets too thin to
// be seen; the original does the same.
void Smooth::fill(const std::vector<Point>& p, int style) {
  double top = p[0].y, bottom = p[0].y;
  for (const Point& q : p) { top = std::min(top, q.y); bottom = std::max(bottom, q.y); }
  if (bottom < 0 || top >= height_) return;
  const int first = std::max(0, int(std::floor(top))), last = int(std::min(height_ - 1.0, std::floor(bottom)));
  for (int y = first; y <= last; ++y) {
    const double at = std::clamp(y + 0.5, top, bottom);
    double left = 1e30, right = -1e30;
    for (size_t i = 0; i < p.size(); ++i) {
      Point a = p[i], b = p[(i + 1) % p.size()];
      if (a.y > b.y) std::swap(a, b);
      if (at < a.y || at > b.y) continue;
      const double x = b.y > a.y ? a.x + (b.x - a.x) * (at - a.y) / (b.y - a.y) : a.x;
      left = std::min({left, x, b.y > a.y ? x : b.x});
      right = std::max({right, x, b.y > a.y ? x : b.x});
    }
    row(y, left, right, style);
  }
}

void Smooth::row(int y, double left, double right, int style) {
  if (y < 0 || y >= height_ || right < 0 || left >= width_ || right < left) return;
  const Fill f = FILL[style];
  uint8_t* p = &px_[size_t(y) * size_t(width_)];
  for (int x = std::max(0, int(left)), end = int(std::min(right, width_ - 1.0)); x <= end; ++x)
    p[x] = uint8_t(f.odd | (f.even == KEEP ? p[x] & 0xF0 : f.even << 4));
}

void Smooth::square(Point center, double size, int colour) {
  const double half = size * scale_ / 2;
  if (!(std::abs(center.x) < 1e6 && std::abs(center.y) < 1e6)) return;
  const int x0 = int(std::lround(center.x - half)), y0 = int(std::lround(center.y - half));
  const int n = int(std::lround(2 * half));
  for (int y = std::max(0, y0); y < std::min(height_, y0 + n); ++y)
    for (int x = std::max(0, x0); x < std::min(width_, x0 + n); ++x) {
      uint8_t& p = px_[size_t(y) * size_t(width_) + size_t(x)];
      p = colour == INVERT ? uint8_t(~p) : uint8_t(colour * 17);
    }
}

void Smooth::line(int colour, int ia, int ib) {
  Position a = camera_[size_t(ia)], b = camera_[size_t(ib)];
  if (a.z < b.z) std::swap(a, b);
  if (a.z < NEAR) return;
  if (b.z < NEAR) {
    const double t = (NEAR - a.z) / (b.z - a.z);
    b = {a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), NEAR};
  }
  const Point p = project(a), q = project(b);
  const double length = std::hypot(q.x - p.x, q.y - p.y);
  if (length < 1e-6) return;
  // Half as wide as the original's.
  const double nx = -(q.y - p.y) / length * scale_ / 4, ny = (q.x - p.x) / length * scale_ / 4;
  fill({{p.x + nx, p.y + ny}, {q.x + nx, q.y + ny}, {q.x - nx, q.y - ny}, {p.x - nx, p.y - ny}}, colour & 15);
}

void Smooth::circle(int style, int center, int32_t scale) {
  const Position& c = camera_[size_t(center)];
  if (c.z < NEAR) return;
  const Point p = project(c);
  const double r = (scale / (c.z / 65536) - 0.5) * scale_;
  if (r <= 0) return;
  const int first = int(std::max(0.0, std::floor(p.y - r))), last = int(std::min(height_ - 1.0, p.y + r));
  for (int y = first; y <= last; ++y) {
    const double d = y + 0.5 - p.y;
    if (std::abs(d) >= r) continue;
    const double half = std::sqrt(r * r - d * d);
    row(y, p.x - half, p.x + half, style);
  }
}

void Smooth::point(int colour, Vec v, bool large) {
  if (v.z >= NEAR) square(project(v), large ? 2 : 1, colour);
}

void Smooth::sprite(const Sprite& s, Vec v) {
  if (v.z < NEAR) return;
  const Point p = project(v);
  const double x0 = p.x - (s.hot_x + 0.5) * scale_, y0 = p.y - (s.hot_y + 0.5) * scale_;
  if (!(std::abs(x0) < 1e6 && std::abs(y0) < 1e6)) return;
  const int left = int(std::floor(x0)), top = int(std::floor(y0));
  for (int y = std::max(0, -top); y < s.height * scale_ && top + y < height_; ++y)
    for (int x = std::max(0, -left); x < s.words * 16 * scale_ && left + x < width_; ++x) {
      const int sx = x / scale_, bit = 15 - sx % 16;
      const uint32_t a = uint32_t(y / scale_ * 40 + sx / 16 * 2);
      if (!(g.u16(s.mask + a) >> bit & 1)) continue;
      int c = 0;
      for (uint32_t plane = 0; plane < 4; ++plane) c |= (g.u16(s.image + 8000 * plane + a) >> bit & 1) << plane;
      px_[size_t(top + y) * size_t(width_) + size_t(left + x)] = uint8_t(c * 17);
    }
}

}  // namespace did
