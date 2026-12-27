// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Draws a Scene pixel for pixel like F-29 Retaliator on the Amiga, with its
// rounding, overflows and mistakes. The reference for other renderers.
#pragma once

#include "did/scene.hpp"

#include <cstdint>
#include <vector>

namespace did {

class Exact {
public:
  // Start in the state the game is in before it draws.
  Exact(const Guest& guest, const Viewport& viewport);

  void sky();
  void ground_dots();

  void begin(const Mesh& mesh);
  bool turned_away(const int* vertices);
  void polygon(int style, const int* vertices, int n);
  void line(int colour, int a, int b);
  void circle(int style, int center, int32_t scale);
  void point(int colour, Vec at, bool large);
  void sprite(const Sprite& sprite, Vec at);

  int width() const { return view_.max_x + 1; }
  int height() const { return view_.max_y + 1; }
  const std::vector<uint8_t>& pixels() const { return px_; }  // colours 0 to 15

private:
  struct Point { int16_t x, y; };

  Point project(Vec v, bool* overflow = nullptr) const;
  bool near_crossing(Vec front, Vec behind, Point& out) const;
  bool clip_near(const int* vertices, int n, std::vector<Point>& out) const;
  void clip_view(std::vector<Point>& points) const;
  void scan(const std::vector<Point>& points, int style);
  void draw_line(int colour, Point a, Point b);
  void draw_circle(int style, Point center, int16_t radius);
  void span(int y, int left, int right, int style);
  void horizon_rows(Point a, Point b, bool ground_left);
  void sky_row(int y, int x, bool left_is_ground);
  void set(int x, int y, uint8_t colour) { if (x >= 0 && y >= 0 && x < width() && y < height()) at(x, y) = colour; }
  uint8_t& at(int x, int y) { return px_[size_t(y * width() + x)]; }

  const Guest& g;
  Viewport view_;
  std::vector<uint8_t> px_;
  Mesh mesh_{};
  std::vector<Vec> camera_;
  std::vector<Point> screen_;
  uint16_t line_colour_;
  uint16_t first_mask_ = 0xFFFF, last_mask_ = 0xFFFF;  // of the blitter
};

}  // namespace did
