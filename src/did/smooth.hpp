// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Draws a Scene at a multiple of the original resolution, without its rounding.
#pragma once

#include "did/scene.hpp"

#include <cstdint>
#include <vector>

namespace did {

class Smooth {
public:
  Smooth(const Guest& guest, const Viewport& viewport, int scale);

  void sky();
  void ground_dots();

  void begin(const Mesh& mesh);
  bool turned_away(const int* vertices) const;
  void polygon(int style, const int* vertices, int n);
  void line(int colour, int a, int b);
  void circle(int style, int center, int32_t scale);
  void point(int colour, Vec at, bool large);
  void sprite(const Sprite& sprite, Vec at);

  int width() const { return width_; }
  int height() const { return height_; }
  // Two colours, 0 to 15, to be mixed in equal parts: one in each half of the
  // byte. The original has them in a checkerboard.
  const std::vector<uint8_t>& pixels() const { return px_; }

private:
  struct Point { double x, y; };
  struct Position { double x, y, z; };

  Point project(const Position& p) const;
  Point project(Vec v) const { return project(Position{double(v.x), double(v.y), double(v.z)}); }
  void fill(const std::vector<Point>& convex, int style);
  void row(int y, double left, double right, int style);
  void square(Point center, double size, int colour);

  const Guest& g;
  Viewport view_;
  int scale_, width_, height_;
  std::vector<uint8_t> px_;
  Mesh mesh_{};
  std::vector<Position> camera_;
};

}  // namespace did
