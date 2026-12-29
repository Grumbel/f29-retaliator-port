// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Projects the parts of a scene, without the original's rounding, to convex
// polygons on the screen or into an asymmetric VR eye frustum.
#pragma once

#include "did/scene.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace did {

struct Position { double x, y, z; };  // seen from the camera: right, down, forward
struct Point { double x, y; };        // output coordinates, origin top left

struct Projection {
  double width = 320, height = 200;
  double cx = 160.5, cy = 55.5;
  double fx = 256, fy = 256;
  double tan_h = 1, tan_v = 1;       // coarse frustum cull half-tangents
  double pixel_x = 1, pixel_y = 1;   // size of one original pixel in output units

  static Projection from_viewport(const Viewport& v) {
    return {double(v.max_x + 1), double(v.max_y + 1), v.center_x + 0.5, v.center_y + 0.5, 256.0, 256.0, 1.0, 1.0,
            1.0, 1.0};
  }

  static Projection from_frustum(double tan_left, double tan_right, double tan_up, double tan_down, int w, int h) {
    const double dx = tan_right - tan_left, dy = tan_up - tan_down;
    const double fx = double(w) / dx, fy = double(h) / dy;
    return {double(w), double(h), -tan_left * fx, tan_up * fy, fx, fy,
            std::max(std::abs(tan_left), std::abs(tan_right)) * 1.05,
            std::max(std::abs(tan_up), std::abs(tan_down)) * 1.05,
            fx / 256.0, fy / 256.0};
  }
};

class Painter {
public:
  explicit Painter(const Viewport& viewport) : proj_(Projection::from_viewport(viewport)) {}
  explicit Painter(const Projection& projection) : proj_(projection) {}
  virtual ~Painter() = default;

  // Everything is painted over what is already there. Styles are those of FILL.
  virtual void fill(const std::vector<Point>& convex, int style) = 0;

  // `down` is the direction to the ground.
  void sky(Position down);
  void dot(Position at, int colour);

  void begin() { camera_.clear(); }
  void vertex(Position p) { camera_.push_back(p); }
  bool turned_away(const int* vertices) const;
  void polygon(int style, const int* vertices, int n);
  void line(int colour, int a, int b);
  void circle(int style, int center, int32_t scale);
  void point(int colour, Position at, bool large);
  void sprite(const Guest& guest, const Sprite& sprite, Position at);

  double width() const { return proj_.width; }
  double height() const { return proj_.height; }
  double tan_h() const { return proj_.tan_h; }
  double tan_v() const { return proj_.tan_v; }

private:
  Point project(const Position& p) const;
  void square(Point center, double size_x, double size_y, int style);
  void rectangle(double x0, double y0, double x1, double y1, int style);

  Projection proj_;
  std::vector<Position> camera_;
  std::vector<Point> points_;
};

}  // namespace did
