// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "did/exact.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace did {

namespace {

constexpr int NEAR = 16;

int16_t w(int32_t v) { return int16_t(v); }
int16_t high(uint32_t v) { return int16_t(v >> 16); }

// Fixed-point step of an edge, 16.16. Only 8 fractional bits if it is steep.
uint32_t slope(int16_t dx, int16_t dy) {
  bool v;
  const int32_t n = int32_t(uint32_t(int32_t(dx)) << 8);
  int16_t q = divs(n, dy, &v);
  if (!v) return uint32_t(int32_t(q)) << 8;
  return uint32_t(divs(n >> 8, dy)) << 16;
}

}  // namespace

Exact::Exact(const Guest& guest, const Viewport& viewport)
    : g(guest), view_(viewport), px_(size_t((viewport.max_x + 1) * (viewport.max_y + 1))),
      line_colour_(guest.u16(0xA968)) {}

Exact::Point Exact::project(Vec v, bool* overflow) const {
  const int16_t z = high(uint32_t(v.z));
  bool vx, vy;
  const int16_t x = divs(v.x >> 8, z, &vx), y = divs(v.y >> 8, z, &vy);
  if (overflow) *overflow = vx || vy;
  return {w(x + view_.center_x), w(y + view_.center_y)};
}

void Exact::begin(const Mesh& mesh) {
  mesh_ = mesh;
  camera_.clear();
  screen_.clear();
  for (int i = 0; i < mesh.count; ++i) {
    camera_.push_back(transform(g, mesh, i));
    if (!mesh.near) screen_.push_back(project(camera_.back()));
  }
}

// ---- sky and ground ($101a2)

void Exact::sky_row(int y, int x, bool left_is_ground) {
  if (y < 0 || y >= height()) return;
  for (int i = 0; i < width(); ++i) at(i, y) = (i <= x) == left_is_ground ? GROUND : SKY;
}

void Exact::sky() {
  // Two points on the horizon, seen by a camera that looks straight north.
  auto sine = [&](uint32_t a) { return g.s16(0xE272 + a); };
  const uint16_t pitch = g.u16(0x119D0), roll = g.u16(0x119CE);
  auto mul = [](int16_t a, int16_t b) { return high(2 * uint32_t(a * b)); };
  const int16_t s0 = sine(pitch), c0 = sine(pitch + 2u), s1 = sine(0), c1 = sine(2);
  const int16_t s2 = sine(roll), c2 = sine(roll + 2u);
  const int16_t m[9] = {
    mul(c2, c1), mul(c0, s2), mul(mul(c1, s2), s0),
    w(-mul(c1, s2)), mul(c0, c2), mul(mul(c2, c1), s0),
    s1, w(-s0), mul(c1, c0),
  };
  auto horizon = [&](int16_t x) {
    const int16_t z = 20000;
    int16_t depth = high(uint32_t(m[6] * x) + uint32_t(m[8] * z));
    if (!depth) depth = 1;
    const int32_t px = int32_t(uint32_t(m[0] * x) + uint32_t(m[2] * z));
    const int32_t py = int32_t(uint32_t(m[3] * x) + uint32_t(m[5] * z));
    return Point{w(divs(px >> 8, depth) + view_.center_x), w(divs(py >> 8, depth) + view_.center_y)};
  };
  Point a = horizon(-11500), b = horizon(11500);
  const int16_t ex = w(2 * (b.x - a.x)), ey = w(2 * (b.y - a.y));
  a = {w(a.x + ex), w(a.y + ey)};  // to the other side of b
  b = {w(b.x - ex), w(b.y - ey)};

  // Clip ($107c2): first a, then b, against the left, right, top and bottom.
  const int16_t mx = w(view_.max_x), my = w(view_.max_y);
  bool visible = true;
  for (;;) {
    if (a.x < 0) {
      if (b.x < 0) { visible = false; break; }
      a.y = w(a.y - divs(w(b.y - a.y) * a.x, w(b.x - a.x)));
      a.x = 0;
    }
    if (a.x > mx) {
      if (b.x > mx) { visible = false; break; }
      a.y = w(a.y + divs(w(b.y - a.y) * w(mx - a.x), w(b.x - a.x)));
      a.x = mx;
    }
    if (a.y < 0) {
      if (b.y < 0) { visible = false; break; }
      a.x = w(a.x - divs(w(b.x - a.x) * a.y, w(b.y - a.y)));
      a.y = 0;
    } else if (a.y > my) {
      if (b.y > my) { visible = false; break; }
      a.x = w(a.x + divs(w(my - a.y) * w(b.x - a.x), w(b.y - a.y)));
      a.y = my;
    } else {
      break;
    }
  }
  while (visible) {
    if (b.x < 0) {
      b.y = w(b.y - divs(w(a.y - b.y) * b.x, w(a.x - b.x)));
      b.x = 0;
    }
    if (b.x > mx) {
      b.y = w(b.y + divs(w(mx - b.x) * w(a.y - b.y), w(a.x - b.x)));
      b.x = mx;
    }
    if (b.y < 0) {
      b.x = w(b.x - divs(w(a.x - b.x) * b.y, w(a.y - b.y)));
      b.y = 0;
    } else if (b.y > my) {
      b.x = w(b.x + divs(w(my - b.y) * w(a.x - b.x), w(a.y - b.y)));
      b.y = my;
    } else {
      break;
    }
  }
  if (!visible || (a.x == b.x && a.y == b.y)) {
    std::fill(px_.begin(), px_.end(), w(pitch) < 0x800 ? SKY : GROUND);
    return;
  }

  // The line goes from right to left if the sky is above it.
  if (a.x == b.x) {
    for (int y = std::min(a.y, b.y); y <= std::max(a.y, b.y); ++y) sky_row(y, a.x, b.y < a.y);
    return;
  }
  const bool ground_above = b.x > a.x;
  if (b.y < a.y) std::swap(a, b);
  const bool ground_left = (b.x >= a.x) != ground_above;
  for (int y = 0; y < a.y; ++y) sky_row(y, width(), ground_above);
  if (a.y != b.y) horizon_rows(a, b, ground_left);
  // This covers the last row of the line, and one more if it is horizontal.
  if (a.y == b.y || b.y + 1 < height())
    for (int y = a.y == b.y ? b.y - 1 : b.y; y < height(); ++y) sky_row(y, width(), !ground_above);
}

// $1053a: each row changes colour at the first pixel of the line in it.
void Exact::horizon_rows(Point a, Point b, bool ground_left) {
  if (b.x < a.x) std::swap(a, b);
  const int dx = b.x - a.x, dy = std::abs(b.y - a.y), down = b.y < a.y ? -1 : 1;
  const bool steep = dx < dy;
  const int major = std::max(dx, dy), minor = std::min(dx, dy);
  int x = a.x, y = a.y, last = -1;
  int error = -major >> 1;
  for (int i = 0; i <= major; ++i) {
    if (y != last) sky_row(y, x, ground_left);
    last = y;
    (steep ? y : x) += steep ? down : 1;
    error += minor;
    if (error >= 0) {
      (steep ? x : y) += steep ? 1 : down;
      error -= major;
    }
  }
}

// ---- dots on the ground ($2497c)

void Exact::ground_dots() {
  const int16_t height_above = g.s16(0x8E08);
  if (height_above >= 0 || uint16_t(height_above) < 0xDB00) return;
  const int16_t x = w(-0xC00 - (g.u16(0x8E04) & 0x1FF)), y = w(-height_above);
  const int16_t z = w(-0xC00 - (g.u16(0x8E0C) & 0x1FF));
  int16_t m[9];
  for (uint32_t i = 0; i < 9; ++i) m[i] = g.s16(0x8E10 + 2 * i);
  uint32_t row[3], dx[3], dz[3];
  for (int i = 0; i < 3; ++i) {
    row[i] = uint32_t(m[3*i] * x) + uint32_t(m[3*i + 1] * y) + uint32_t(m[3*i + 2] * z);
    dx[i] = uint32_t(int32_t(m[3*i])) << 9;
    dz[i] = uint32_t(int32_t(m[3*i + 2])) << 9;
  }
  auto invert = [&](int px, int py) { if (px < width() && py < this->height()) at(px, py) ^= 15; };
  for (int i = 0; i < 13; ++i) {
    uint32_t p[3] = {row[0], row[1], row[2]};
    for (int j = 0; j < 13; ++j) {
      const int16_t depth = high(p[2]);
      if (int32_t(p[2]) >= 0) {
        const int sx = uint16_t(divs(int32_t(p[0]) >> 8, depth) + view_.center_x);
        if (sx < view_.max_x) {
          const int sy = uint16_t(divs(int32_t(p[1]) >> 8, depth) + view_.center_y);
          if (sy < view_.max_y) {
            // At the end of a word a wide dot moves one pixel to the left.
            const int left = depth <= 0x400 && (sx & 15) == 15 ? sx - 1 : sx;
            for (int r = depth <= 0x200 ? 0 : 1; r < 2; ++r)
              for (int c = 0; c < (depth <= 0x400 ? 2 : 1); ++c) invert(left + c, sy + (depth <= 0x200 ? r : 0));
          }
        }
      }
      for (int k = 0; k < 3; ++k) p[k] += dx[k];
    }
    for (int k = 0; k < 3; ++k) row[k] += dz[k];
  }
}

// ---- polygons

// Where an edge crosses the near plane ($9dec, $9e64). False on overflow.
bool Exact::near_crossing(Vec a, Vec b, Point& out) const {
  bool v;
  const int16_t t = high(2 * (0x100000u - uint32_t(a.z)));
  const int16_t dz = high(uint32_t(b.z) - uint32_t(a.z));
  auto axis = [&](int32_t from, int32_t to, int center, int16_t& result) {
    const int q = divs(high(uint32_t(to) - uint32_t(from)) * t, dz, &v);
    if (v) return false;
    const int sum = w(q + high(2 * uint32_t(from)));
    const int scaled = sum * 8;
    if (scaled != w(scaled) || scaled + center != w(scaled + center)) return false;
    result = w(scaled + center);
    return true;
  };
  return axis(a.x, b.x, view_.center_x, out.x) && axis(a.y, b.y, view_.center_y, out.y);
}

// $9d0e
bool Exact::clip_near(const int* vertices, int n, std::vector<Point>& out) const {
  auto z = [](const Vec& v) { return high(uint32_t(v.z)); };
  out.clear();
  for (int i = 0; i < n; ++i) {
    const Vec &a = camera_[size_t(vertices[i])], &b = camera_[size_t(vertices[(i + 1) % n])];
    Point p;
    if (z(a) >= NEAR) out.push_back(project(a));
    if ((z(a) >= NEAR) != (z(b) >= NEAR)) {
      if (!(z(a) >= NEAR ? near_crossing(a, b, p) : near_crossing(b, a, p))) return false;
      out.push_back(p);
    }
  }
  return true;
}

namespace {
template <class P>
bool clockwise(const P& a, const P& b, const P& c) {
  const int32_t d = int32_t(uint32_t(w(c.y - a.y) * w(b.x - a.x)) - uint32_t(w(b.y - a.y) * w(c.x - a.x)));
  return d >= 0;
}
}  // namespace

bool Exact::turned_away(const int* v) {
  if (!mesh_.near)
    return !clockwise(screen_[size_t(v[0])], screen_[size_t(v[1])], screen_[size_t(v[2])]);
  std::vector<Point> p;
  return clip_near(v, 3, p) && p.size() >= 3 && !clockwise(p[0], p[1], p[2]);
}

// Bottom, left, top and right edge of the view, each only if needed ($a1de).
void Exact::clip_view(std::vector<Point>& points) const {
  auto pass = [&](auto inside, auto cross) {
    if (points.size() < 3) return points.clear();
    std::vector<Point> out;
    for (size_t i = 0; i < points.size(); ++i) {
      const Point a = points[i], b = points[(i + 1) % points.size()];
      if (inside(a)) out.push_back(a);
      if (inside(a) != inside(b)) out.push_back(cross(a, b, inside(a)));
    }
    points = std::move(out);
  };
  const int16_t mx = w(view_.max_x), my = w(view_.max_y);
  int16_t x0 = 32767, x1 = -32768, y0 = 32767, y1 = -32768;
  for (Point p : points) {
    x0 = std::min(x0, p.x); x1 = std::max(x1, p.x);
    y0 = std::min(y0, p.y); y1 = std::max(y1, p.y);
  }
  auto at_y = [](int16_t y) {
    return [y](Point a, Point b, bool) {
      return Point{w(divs(w(y - a.y) * w(b.x - a.x), w(b.y - a.y)) + a.x), y};
    };
  };
  // Starts at the end with the larger y on the left side, the smaller one on
  // the right, which matters for the rounding.
  auto at_x = [](int16_t x) {
    return [x](Point a, Point b, bool a_inside) {
      if (!a_inside) std::swap(a, b);
      const int16_t dy = w(b.y - a.y);
      if (x == 0 ? dy > 0 : dy < 0) std::swap(a, b);
      return Point{x, w(divs(w(x - a.x) * w(b.y - a.y), w(b.x - a.x)) + a.y)};
    };
  };
  if (y1 > my) pass([=](Point p) { return p.y <= my; }, at_y(my));
  if (x0 < 0) pass([](Point p) { return p.x >= 0; }, at_x(0));
  if (y0 < 0) pass([](Point p) { return p.y >= 0; }, at_y(0));
  if (x1 > mx) pass([=](Point p) { return p.x <= mx; }, at_x(mx));
}

void Exact::polygon(int style, const int* vertices, int n) {
  std::vector<Point> p;
  if (mesh_.near) {
    if (!clip_near(vertices, n, p) || p.size() < 3) return;
  } else {
    for (int i = 0; i < n; ++i) p.push_back(screen_[size_t(vertices[i])]);
  }
  auto outside = [&](bool any) {
    int x0 = 32767, x1 = -32768, y0 = 32767, y1 = -32768;
    for (Point q : p) {
      x0 = std::min<int>(x0, q.x); x1 = std::max<int>(x1, q.x);
      y0 = std::min<int>(y0, q.y); y1 = std::max<int>(y1, q.y);
    }
    return any ? x0 < 0 || y0 < 0 || x1 > view_.max_x || y1 > view_.max_y
               : x1 < 0 || y1 < 0 || x0 > view_.max_x || y0 > view_.max_y;
  };
  if (outside(false)) return;
  // The differences may overflow, so it matters which vertex is the origin.
  if (!(mesh_.near ? clockwise(p[1], p[2], p[0]) : clockwise(p[0], p[1], p[2]))) return;
  if (outside(true)) {
    clip_view(p);
    if (p.size() < 3 || outside(true)) return;
  }
  scan(p, style);
}

// Walks down both sides from the top ($a5d8).
void Exact::scan(const std::vector<Point>& p, int style) {
  const int n = int(p.size());
  int top = 0;
  for (int i = 1; i < n; ++i) if (p[size_t(i)].y < p[size_t(top)].y) top = i;
  auto at = [&](int i) { return p[size_t(i % n)]; };

  struct Side { int end; uint32_t x = 0, step = 0; };
  Side f{top}, b{top + n};  // forwards and backwards through the vertices
  Point from = at(top);
  int row = from.y;
  auto next = [&](Side& s, int direction) {
    s.end += direction;
    const Point to = at(s.end);
    s.x = uint32_t(uint16_t(from.x)) << 16 | 0x8000;
    if (to.y != from.y) s.step = slope(w(to.x - from.x), w(to.y - from.y));
  };
  auto emit = [&](int count) {
    for (; count > 0; --count) {
      const int16_t start = high(b.x);
      if (start < 0) return false;  // marks the end of the list
      span(row++, start, high(f.x), style);
      b.x += b.step;
      f.x += f.step;
    }
    return true;
  };
  next(f, 1);
  next(b, -1);
  while (b.end > f.end) {
    const int end = std::min(at(b.end).y, at(f.end).y);
    if (end >= from.y) {
      if (!emit(end - from.y)) return;
      // The side that has reached its vertex goes on, backwards first.
      const bool back = at(b.end).y <= at(f.end).y;
      from = at(back ? b.end : f.end);
      if (back) next(b, -1); else next(f, 1);
    } else if (end == at(f.end).y) {  // not convex
      from = at(f.end);
      next(f, 1);
    } else {
      next(b, -1);
    }
  }
  emit(at(b.end).y - from.y + 1);
}

void Exact::span(int y, int left, int right, int style) {
  if (left > right) std::swap(left, right);
  const Fill f = FILL[style];
  // Rounding can take an edge past the right side of the screen, where the
  // original goes on in the next row.
  const int end = width() == 320 ? right : std::min(right, view_.max_x);
  for (int x = left; x <= end; ++x) {
    const uint8_t c = (x + y) & 1 ? f.odd : f.even;
    const size_t i = size_t(y * width() + x);
    if (c != KEEP && i < px_.size()) px_[i] = c;
  }
}

// ---- lines ($a96a)

void Exact::line(int colour, int a, int b) {
  if (!mesh_.near) return draw_line(colour, screen_[size_t(a)], screen_[size_t(b)]);
  const Vec va = camera_[size_t(a)], vb = camera_[size_t(b)];
  const bool a_front = high(uint32_t(va.z)) > NEAR, b_front = high(uint32_t(vb.z)) > NEAR;
  if (a_front && b_front) return draw_line(colour, project(va), project(vb));
  if (!a_front && !b_front) return;
  Point crossing;
  const Vec front = a_front ? va : vb;
  if (near_crossing(front, a_front ? vb : va, crossing)) draw_line(colour, project(front), crossing);
}

void Exact::draw_line(int colour, Point a, Point b) {
  // The operand, eight times the colour, is compared with the last colour, so
  // after colour 8 a line of colour 1 has colour 8, too.
  if (uint16_t(colour * 8) != line_colour_) line_colour_ = uint16_t(colour);
  const int16_t mx = w(view_.max_x), my = w(view_.max_y);
  for (int guard = 0;; ++guard) {
    if (guard > 100) return;
    if (a.x >= b.x) std::swap(a, b);
    if (b.x < 0 || a.x > mx) return;
    if (a.y >= b.y) std::swap(a, b);
    if (b.y < 0 || a.y > my) return;
    if (a.y < 0) {
      a.x = w(a.x + divs(w(b.x - a.x) * w(-a.y), w(b.y - a.y)));
      a.y = 0;
      continue;
    }
    if (b.y > my) {
      b.x = w(b.x - divs(w(b.x - a.x) * w(b.y - my), w(b.y - a.y)));
      b.y = my;
      continue;
    }
    if (a.x >= b.x) std::swap(a, b);
    if (a.x < 0) {
      a.y = w(a.y + divs(w(b.y - a.y) * w(-a.x), w(b.x - a.x)));
      a.x = 0;
      continue;
    }
    if (b.x > mx) {
      b.y = w(b.y - divs(w(b.y - a.y) * w(b.x - mx), w(b.x - a.x)));
      b.x = mx;
      continue;
    }
    break;
  }
  if (a.x == b.x && a.y == b.y) return;
  first_mask_ = 0xFFFF;

  // The blitter draws the first pixel but not the last one.
  const int dx = std::abs(b.x - a.x), dy = std::abs(b.y - a.y);
  const int sx = b.x < a.x ? -1 : 1, sy = b.y < a.y ? -1 : 1;
  const int major = std::max(dx, dy), minor = std::min(dx, dy);
  int error = 2 * minor - major, x = a.x, y = a.y;
  for (int i = 0; i < major; ++i) {
    set(x, y, uint8_t(line_colour_ & 15));
    const bool both = error >= 0;
    if (dx > dy || both) x += sx;
    if (dx <= dy || both) y += sy;
    error += 2 * minor - (both ? 2 * major : 0);
  }
}

// ---- circles ($e110)

void Exact::circle(int style, int center, int32_t scale) {
  const Vec v = camera_[size_t(center)];
  const int16_t z = high(uint32_t(v.z));
  if (mesh_.near && z <= NEAR) return;
  draw_circle(style, mesh_.near ? project(v) : screen_[size_t(center)], divs(scale, z));
}

void Exact::draw_circle(int style, Point c, int16_t radius) {
  const int mx = view_.max_x, my = view_.max_y;
  int d2 = w(radius - 1);
  if (d2 <= 0) return;
  if (w(c.x + d2) < 0 || w(c.x - d2) > mx || w(c.y - d2) > my) return;
  int left = w(c.y + d2);  // rows still to draw
  if (left < 0) return;
  if (left >= my) left = my;

  // Midpoint algorithm: `half` is the width of the row, d1 the error. If the
  // top is outside of the view, starts there with a square root ($e236).
  int row = 0, d1, half = 0;
  bool growing = true;
  auto enter = [&](int distance) {
    const int square = d2 * d2 - distance * distance;
    while ((half + 1) * (half + 1) <= square) ++half;
    d1 = -w(square - half * half + distance);
    d2 = 2 * distance - 1;
  };
  if (c.y < 0) {
    growing = false;
    enter(c.y);
  } else if (c.y - d2 < 0) {
    enter(c.y);
  } else {
    row = c.y - d2;
    left -= row;
    d1 = -d2;
    d2 = 2 * d2 - 1;
  }
  std::vector<std::pair<int, int>> spans;
  auto emit = [&](bool upper) {
    const int right = c.x + half, start = c.x - half;
    if (upper) {
      if (right < 0 || start > mx) {
        if (spans.empty()) ++row;  // moves the whole list down
        return true;
      }
    } else if (right < 0 || std::max(start, 0) > mx) {
      return false;
    }
    spans.emplace_back(std::max(start, 0), std::min(right, mx));
    return true;
  };
  bool done = false;
  while (growing) {
    int step = 2 * half + 1;
    d1 += step;
    while (d1 <= 0) { ++half; step += 2; d1 += step; }
    d1 -= step;
    emit(true);
    d1 -= d2;
    d2 -= 2;
    if (--left < 0) done = true;
    if (done || d2 < 0) break;
  }
  while (!done) {
    if (d1 > 0) {
      int step = -1 - 2 * half;
      for (;;) {
        step += 2;
        d1 += step;
        if (d1 <= 0) break;
        if (half-- == 0) break;
      }
      --half;
    }
    if (!emit(false)) break;
    d1 -= d2;
    d2 -= 2;
    if (--left < 0) break;
  }
  for (auto [l, r] : spans) span(row++, l, r, style);
}

// ---- points ($f2b2, $f2f2)

void Exact::point(int colour, Vec v, bool large) {
  if (v.z < 0) return;
  const Point p = project(v);
  if (p.x < 0 || p.y < 0 || p.x >= view_.max_x || p.y >= view_.max_y) return;
  if (large) {
    const int x = (p.x & 15) == 15 ? p.x - 1 : p.x;
    for (int i = 0; i < 4; ++i) set(x + (i & 1), p.y + (i >> 1), uint8_t(colour));
  } else if (colour == 3 || colour == 7 || colour == 9) {
    // A mistake in the original: AND instead of OR.
    for (int x = p.x & ~15; x <= (p.x | 15); ++x)
      set(x, p.y, at(x, p.y) & uint8_t(x == p.x ? colour : ~colour & 15));
  } else {
    set(p.x, p.y, uint8_t(colour));
  }
}

// ---- explosions ($24cbe)

void Exact::sprite(const Sprite& s, Vec v) {
  if (v.z < 0) return;
  const Point p = project(v);
  int x = w(p.x - s.hot_x), y = w(p.y - s.hot_y), rows = s.height, words = s.words;
  uint32_t offset = 0;
  if (y < 0) {
    rows += y;
    if (rows <= 0) return;
    offset += uint32_t(-40 * y);
    y = 0;
  }
  if (y >= view_.max_y) return;
  rows = std::min(rows, view_.max_y - y);
  if (x < 0) {
    const int skip = -x >> 4;
    offset += uint32_t(2 * skip);
    words -= skip;
    if (words <= 0) return;
    first_mask_ = uint16_t(0x7FFF >> (-x & 15));
    x = -1 - (-x & 15);
  } else {
    if (x > view_.max_x) return;
    if (words * 16 + x >= 0x150) {
      words = ((view_.max_x - x) >> 4) + 1;
      last_mask_ = uint16_t(0xFFFF << (x & 15));
    }
  }
  for (int row = 0; row < rows; ++row)
    for (int i = 0; i < words * 16; ++i) {
      const uint32_t a = offset + uint32_t(row * 40 + i / 16 * 2);
      const int bit = 15 - i % 16;
      uint16_t mask = g.u16(s.mask + a);
      if (i < 16) mask &= first_mask_;
      if (i / 16 == words - 1) mask &= last_mask_;
      if (!(mask >> bit & 1) || i + (x & 15) >= words * 16) continue;
      uint8_t c = 0;
      for (uint32_t plane = 0; plane < 4; ++plane)
        c |= uint8_t((g.u16(s.image + 8000 * plane + a) >> bit & 1) << plane);
      set(x + i, y + row, c);
    }
}

}  // namespace did
