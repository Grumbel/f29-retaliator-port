// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "did/painter.hpp"

#include <algorithm>
#include <cmath>

namespace did {

namespace {
constexpr double NEAR = 16;
// Of specks, in pixels of the original.
constexpr double SMALLEST = .3, LARGEST = 1.7;
}  // namespace

// The original's whole coordinates are the centers of its pixels.
Point Painter::project(const Position& p) const {
  return {proj_.cx + proj_.fx * p.x / p.z, proj_.cy + proj_.fy * p.y / p.z};
}

void Painter::rectangle(double x0, double y0, double x1, double y1, int style, Position at) {
  points_ = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
  positions_.assign(4, at);
  fill(points_, style);
}

void Painter::square(Point c, double size_x, double size_y, int style, Position at) {
  rectangle(c.x - size_x / 2, c.y - size_y / 2, c.x + size_x / 2, c.y + size_y / 2, style, at);
}

// Whether it has no height above the ground, or hardly any.
bool Painter::flat(const Position& p) const {
  const double length = down_.x * down_.x + down_.y * down_.y + down_.z * down_.z;
  return height_ > 0 && std::abs(p.x * down_.x + p.y * down_.y + p.z * down_.z - height_ * length) <= 2 * length;
}

void Painter::sky(Position down, double height) {
  down_ = down;
  height_ = height;
  on_ground_ = false;
  const double w = proj_.width, h = proj_.height;
  surface_ = Surface::Sky;
  rectangle(0, 0, w, h, SKY, {});
  // The part of the view where the ray through a pixel goes down.
  const Point corner[4] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
  double depth[4];
  for (int i = 0; i < 4; ++i)
    depth[i] = down.x * (corner[i].x - proj_.cx) / proj_.fx + down.y * (corner[i].y - proj_.cy) / proj_.fy + down.z;
  points_.clear();
  for (int i = 0; i < 4; ++i) {
    const int j = (i + 1) % 4;
    if (depth[i] > 0) points_.push_back(corner[i]);
    if ((depth[i] > 0) != (depth[j] > 0)) {
      const double t = depth[i] / (depth[i] - depth[j]);
      points_.push_back({corner[i].x + t * (corner[j].x - corner[i].x), corner[i].y + t * (corner[j].y - corner[i].y)});
    }
  }
  surface_ = Surface::Ground;
  on_ground_ = true;
  if (points_.size() >= 3) fill(points_, GROUND);
  on_ground_ = false;
  surface_ = Surface::Plain;
}

void Painter::dot(Position p, int colour) {
  if (p.z < NEAR) return;
  const double s = p.z <= 0x400 ? 2.0 : 1.0;
  square(project(p), s * proj_.pixel_x, s * proj_.pixel_y, colour, p);
}

void Painter::speck(Position p, Position a, Position b, double shade) {
  if (p.z < 2) return;
  const Point c = project(p);
  if (c.x < -9 || c.y < -9 || c.x > proj_.width + 9 || c.y > proj_.height + 9) return;
  // It stays a dot: never too small to be seen, but then weaker, and never a large patch.
  auto half = [&](const Position& side) {
    Point d = {proj_.fx * (side.x - p.x / p.z * side.z) / p.z / 2, proj_.fy * (side.y - p.y / p.z * side.z) / p.z / 2};
    const double size = 2 * std::hypot(d.x / proj_.pixel_x, d.y / proj_.pixel_y);
    if (size < 1e-9) return Point{0, 0};
    const double wanted = std::clamp(size, SMALLEST, LARGEST);
    shade *= std::clamp(size / wanted, .6, 1.0);
    return Point{d.x * wanted / size, d.y * wanted / size};
  };
  const Point u = half(a), v = half(b);
  points_ = {{c.x - u.x - v.x, c.y - u.y - v.y}, {c.x + u.x - v.x, c.y + u.y - v.y},
             {c.x + u.x + v.x, c.y + u.y + v.y}, {c.x - u.x + v.x, c.y - u.y + v.y}};
  positions_.assign(4, p);
  mark(points_, shade);
}

// The volume spanned with the camera has the sign of the area on the screen,
// also if some of the vertices are behind the camera.
bool Painter::turned_away(const int* v) const {
  const Position &a = camera_[size_t(v[0])], &b = camera_[size_t(v[1])], &c = camera_[size_t(v[2])];
  const double x = a.x * (b.y * c.z - b.z * c.y), y = a.y * (b.z * c.x - b.x * c.z), z = a.z * (b.x * c.y - b.y * c.x);
  return x + y + z < -1e-9 * (std::abs(x) + std::abs(y) + std::abs(z));
}

void Painter::polygon(int style, const int* vertices, int n) {
  if (turned_away(vertices)) return;
  points_.clear();
  positions_.clear();
  for (int i = 0; i < n; ++i) {
    const Position &a = camera_[size_t(vertices[i])], &b = camera_[size_t(vertices[(i + 1) % n])];
    if (a.z >= NEAR) {
      points_.push_back(project(a));
      positions_.push_back(a);
    }
    if ((a.z >= NEAR) != (b.z >= NEAR)) {
      const double t = (NEAR - a.z) / (b.z - a.z);
      const Position mid{a.x + t * (b.x - a.x), a.y + t * (b.y - a.y), NEAR};
      points_.push_back(project(mid));
      positions_.push_back(mid);
    }
  }
  on_ground_ = std::all_of(vertices, vertices + n, [this](int i) { return flat(camera_[size_t(i)]); });
  if (points_.size() >= 3) fill(points_, style);
  on_ground_ = false;
}

void Painter::line(int colour, int ia, int ib) {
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
  // Half as wide as the original's, scaled to the output resolution.
  const double half_w = 0.25 * std::max(proj_.pixel_x, proj_.pixel_y);
  const double nx = -(q.y - p.y) / length * half_w, ny = (q.x - p.x) / length * half_w;
  points_ = {{p.x + nx, p.y + ny}, {q.x + nx, q.y + ny}, {q.x - nx, q.y - ny}, {p.x - nx, p.y - ny}};
  positions_ = {a, b, b, a};
  on_ground_ = flat(camera_[size_t(ia)]) && flat(camera_[size_t(ib)]);
  fill(points_, colour & 15);
  on_ground_ = false;
}

void Painter::circle(int style, int center, int32_t scale) {
  const Position& c = camera_[size_t(center)];
  if (c.z < NEAR) return;
  const Point p = project(c);
  const double r = scale / c.z - 0.5;
  if (r <= 0) return;
  const double rx = r * proj_.pixel_x, ry = r * proj_.pixel_y;
  constexpr double PI = 3.14159265358979323846;
  constexpr int CORNERS = 48;
  points_.clear();
  for (int i = 0; i < CORNERS; ++i) {
    const double a = 2 * PI * i / CORNERS;
    points_.push_back({p.x + rx * std::cos(a), p.y + ry * std::sin(a)});
  }
  positions_.assign(CORNERS, c);
  fill(points_, style);
}

void Painter::point(int colour, Position p, bool large) {
  if (p.z < NEAR) return;
  const double s = large ? 2.0 : 1.0;
  square(project(p), s * proj_.pixel_x, s * proj_.pixel_y, colour & 15, p);
}

void Painter::sprite(const Guest& g, const Sprite& s, Position at) {
  if (at.z < NEAR) return;
  const Point p = project(at);
  const double sx = proj_.pixel_x, sy = proj_.pixel_y;
  const double left = p.x - (s.hot_x + 0.5) * sx, top = p.y - (s.hot_y + 0.5) * sy;
  if (left > proj_.width || top > proj_.height || left + 16 * s.words * sx < 0 || top + s.height * sy < 0) return;
  for (int y = 0; y < s.height; ++y) {
    // Pixels of the same colour next to each other make one rectangle.
    int start = 0, last = -1;
    for (int x = 0; x <= 16 * s.words; ++x) {
      int colour = -1;
      if (x < 16 * s.words) {
        const uint32_t a = uint32_t(y * 40 + x / 16 * 2);
        const int bit = 15 - x % 16;
        if (g.u16(s.mask + a) >> bit & 1) {
          colour = 0;
          for (uint32_t plane = 0; plane < 4; ++plane) colour |= (g.u16(s.image + 8000 * plane + a) >> bit & 1) << plane;
        }
      }
      if (colour == last) continue;
      if (last >= 0) rectangle(left + start * sx, top + y * sy, left + x * sx, top + (y + 1) * sy, last, at);
      start = x;
      last = colour;
    }
  }
}

}  // namespace did
