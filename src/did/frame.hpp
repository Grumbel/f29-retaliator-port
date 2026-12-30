// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// A scene taken out of the running game: the camera and the objects of the
// world. It can be drawn at any time, from between two steps of the game and
// with objects that are too far away for the original.
#pragma once

#include "did/painter.hpp"
#include "did/scene.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace did {

using Vec3 = std::array<double, 3>;
using Matrix = std::array<double, 9>;  // three rows
using Angles = std::array<double, 3>;  // pitch, heading and roll, 4096 to a turn

// World units per metre (altimeter reads 4 ft per world unit).
constexpr double UNITS_PER_METRE = 1.0 / (4.0 * 0.3048);

// Frame::view of the DOS version's views from outside is this and their number there.
constexpr int DOS_VIEWS = 0x10;

struct Controls {
  float forward = 0;  // stick pitch, -1..1 (positive = nose down / forward)
  float right = 0;    // stick roll, -1..1 (positive = right)
  float power = 0;    // throttle 0..1, plus 1.15 for afterburner
  float gear = 0, flaps = 0, brakes = 0;  // 1 = down / out / on
  bool operator==(const Controls&) const = default;
};

inline Controls mix(const Controls& a, const Controls& b, float t) {
  return {std::lerp(a.forward, b.forward, t), std::lerp(a.right, b.right, t), std::lerp(a.power, b.power, t),
          std::lerp(a.gear, b.gear, t),       std::lerp(a.flaps, b.flaps, t), std::lerp(a.brakes, b.brakes, t)};
}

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
  int view = 0;           // $11ABE: which of the game's views (0 = cockpit)
  int cockpit_dir = 0;    // $11AC4: 0 ahead, 1 right, 2 behind, 3 left
  int plane_type = 0;     // $11A16: 0 = F-29 FSW, 1 = F-22 ATF
  uint32_t player_model = 0;
  uint16_t player_flags = 0;
  Controls controls{};
  Vec3 camera{};
  int dots = -1;          // colour of the dots on the ground, or none
  Matrix matrix{};        // from the world to the camera: right, down, forward
  std::vector<Object> objects;

  bool has_panel() const { return view == 0 && cockpit_dir == 0 && (viewport.max_y == 109 || dos_panel()); }
  bool dos_panel() const { return viewport.max_y == 111; }  // the DOS version has another one
};

// `distance` multiplies how far one can see: 1 is that of the original.
// What the flight model knows about the angles of the player's plane.
struct Attitude {
  Angles exact{};
  double turn = 0;  // to be added to the heading
};

// `attitude` turns the player's plane, and the camera with it, as exactly as the
// game knows the angles. It draws them in coarse steps.
Frame record(const Guest& guest, double distance, const Attitude* attitude = nullptr);

// These angles in the Amiga version.
Angles flight_angles(const Guest& guest);

// Between a (t = 0) and b (t = 1). Objects that are new in b are at their place
// at once; so is everything if the camera has been moved to another place.
Frame interpolate(const Frame& a, const Frame& b, double t);

// Transforms a frame's camera for one eye of a VR headset.
// `eye_from_seat_cam` is seat->eye rotation in F-29 camera axes (right, down, forward).
// `eye_pos_seat_m` is the eye's offset from the seat in metres, in F-29 camera axes.
Frame for_eye(const Frame& frame, const Matrix& eye_from_seat_cam, const Vec3& eye_pos_seat_m,
              double units_per_metre = UNITS_PER_METRE);

// Draws everything in the original's order. The models are read from the guest.
// `specks` adds those of specks.hpp.
void draw(const Guest& guest, const Frame& frame, double distance, Painter& out, bool specks = false);

}  // namespace did
