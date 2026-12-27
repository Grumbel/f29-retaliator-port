// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// A scene taken out of the running game: the camera and the objects of the
// world. It can be drawn at any time, from between two steps of the game and
// with objects that are too far away for the original.
#pragma once

#include "did/painter.hpp"
#include "did/scene.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace did {

using Vec3 = std::array<double, 3>;
using Matrix = std::array<double, 9>;  // three rows

struct Object {
  enum class Kind { Static, Rotated, Shadow, Explosion };
  Kind kind;
  uint32_t node, model;
  uint16_t flags;
  Vec3 position;
  Matrix rotation;  // the axes of the model in the world, one in each row
  Sprite sprite;
};

struct Frame {
  Viewport viewport{};
  int view = 0;    // which of the game's views
  Vec3 camera{};
  Matrix matrix{};  // from the world to the camera: right, down, forward
  std::vector<Object> objects;
};

// `distance` multiplies how far one can see: 1 is that of the original.
// `exact_angles` turns the player's plane, and the camera with it, as exactly as
// the game knows the angles. It draws the pitch in whole degrees only.
Frame record(const Guest& guest, double distance, bool exact_angles = false);

// Between a (t = 0) and b (t = 1). Objects that are new in b are at their place
// at once; so is everything if the camera has been moved to another place.
Frame interpolate(const Frame& a, const Frame& b, double t);

// Draws everything in the original's order. The models are read from the guest.
void draw(const Guest& guest, const Frame& frame, double distance, Painter& out);

}  // namespace did
