// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Paints at a multiple of the original resolution with the CPU.
#pragma once

#include "did/painter.hpp"

#include <cstdint>
#include <vector>

namespace did {

class Smooth final : public Painter {
public:
  Smooth(const Viewport& viewport, int scale, bool specks = false, bool haze = false);

  void fill(const std::vector<Point>& convex, int style) override;
  void mark(const std::vector<Point>& convex, double shade) override;

  int width() const { return width_; }
  int height() const { return height_; }
  // Two colours, 0 to 15, to be mixed in equal parts: one in each half of the
  // byte. The original has them in a checkerboard.
  const std::vector<uint8_t>& pixels() const { return px_; }
  // -127 (black) to 127 (white) for each of them; empty without specks.
  const std::vector<int8_t>& shades() const { return shades_; }
  // 0 (no tint) to 255 (sky colour) for each of them; empty without haze.
  const std::vector<uint8_t>& haze() const { return haze_; }

private:
  int scale_, width_, height_;
  std::vector<uint8_t> px_;
  std::vector<uint8_t> ground_;  // 1 where that is in front
  std::vector<int8_t> shades_;
  std::vector<uint8_t> haze_;
};

}  // namespace did
