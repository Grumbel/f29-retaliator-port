// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Projects the parts of a scene, without the original's rounding, to convex
// polygons on the screen.
#pragma once

#include "did/scene.hpp"

#include <vector>

namespace did {

struct Position { double x, y, z; };  // seen from the camera: right, down, forward
struct Point { double x, y; };        // in pixels of the original, from the corner

class Painter {
public:
  explicit Painter(const Viewport& viewport) : view_(viewport) {}
  virtual ~Painter() = default;

  // Everything is painted over what is already there. Styles are those of FILL.
  virtual void fill(const std::vector<Point>& convex, int style) = 0;

  // `down` is the direction to the ground.
  void sky(Position down);
  void dot(Position at);

  void begin() { camera_.clear(); }
  void vertex(Position p) { camera_.push_back(p); }
  bool turned_away(const int* vertices) const;
  void polygon(int style, const int* vertices, int n);
  void line(int colour, int a, int b);
  void circle(int style, int center, int32_t scale);
  void point(int colour, Position at, bool large);
  void sprite(const Guest& guest, const Sprite& sprite, Position at);

  int max_x() const { return view_.max_x; }
  int max_y() const { return view_.max_y; }

private:
  Point project(const Position& p) const;
  void square(Point center, double size, int style);
  void rectangle(double x0, double y0, double x1, double y1, int style);

  Viewport view_;
  std::vector<Position> camera_;
  std::vector<Point> points_;
};

}  // namespace did
