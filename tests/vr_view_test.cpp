// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Unit tests for VR head/eye geometry and camera space conversion (vr_math.hpp).
#include "vr_math.hpp"

#include <cmath>
#include <cstdio>
#include <numbers>
#include <utility>

using namespace vr;
using vr::math::Mat;

static int failures = 0;
static void check(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
  }
}
static bool near(double a, double b, double eps = 1e-5) { return std::fabs(a - b) < eps; }

static void to_head(const HeadView& h, const double v[3], double out[3]) {
  for (int r = 0; r < 3; ++r)
    out[r] = double(h.head_from_seat[size_t(r * 3)]) * v[0] +
             double(h.head_from_seat[size_t(r * 3 + 1)]) * v[1] +
             double(h.head_from_seat[size_t(r * 3 + 2)]) * v[2];
}

int main() {
  constexpr double deg = std::numbers::pi / 180.0;
  constexpr double half = 45.0 * deg;
  const double fov[2][4] = {{-half, half, half, -half}, {-half, half, half, -half}};
  const int size[2][2] = {{1000, 1000}, {1000, 1000}};
  const double ahead[3] = {0, 0, 1};
  double v[3];

  {  // Straight head.
    const Mat pose[2] = {math::from_angles(0, 0, 0), math::from_angles(0, 0, 0)};
    const HeadView h = math::head_view(pose, fov, size, 0);
    to_head(h, ahead, v);
    check(near(v[0], 0) && near(v[1], 0) && near(v[2], 1), "straight head keeps view direction");
    check(h.tan_h > 1.0f && h.tan_h < 1.1f && h.tan_v > 1.0f && h.tan_v < 1.1f, "90-degree frustum");
    check(near(h.eye[0].tan_left, -1) && near(h.eye[0].tan_up, 1) && h.eye[0].width == 1000, "eye fov copied");
  }
  {  // On a monitor, the head can move and nod against the seat, wherever it looks.
    const HeadView still = monitor_view(90 * deg, 0, 1600, 900, 90 * deg);
    const HeadView moved = monitor_view(90 * deg, 0, 1600, 900, 90 * deg, {0, -.05, -.02});
    check(still.head_from_seat == moved.head_from_seat, "moving does not turn");
    // Looking right, what is back in the seat's space is to the right of the head.
    check(near(moved.eye[0].pos[0], -.02) && near(moved.eye[0].pos[1], -.05) && near(moved.eye[0].pos[2], 0), "eye moved in the seat's space");
    HeadView shifted = still;
    shift(shifted, {0, -.05, -.02});
    check(near(shifted.eye[0].pos[0], -.02) && near(shifted.eye[1].pos[1], -.05), "shift() is the same");
    to_head(monitor_view(0, 0, 1600, 900, 90 * deg, {}, {-10 * deg, 0, 0}), ahead, v);
    check(near(v[1], std::sin(10 * deg)), "nodding down raises what is ahead");
  }
  {  // Head turned 90 degrees right: seat forward is to head's left (+x in seat, -x in F-29 camera).
    const Mat p = math::from_angles(90 * deg, 0, 0);
    const Mat pose[2] = {p, p};
    const HeadView h = math::head_view(pose, fov, size, 0);
    to_head(h, ahead, v);
    check(near(v[0], 1) && near(v[1], 0) && near(v[2], 0), "turned right: forward is left");
    const auto cam = math::seat_to_camera(h.head_from_seat);
    check(near(cam[2], -1) && near(cam[5], 0) && near(cam[8], 0), "F-29 camera conversion for right turn");
    // Recentring puts forward straight ahead again.
    const HeadView c = math::head_view(pose, fov, size, math::yaw_of(p));
    to_head(c, ahead, v);
    check(near(v[0], 0) && near(v[1], 0) && near(v[2], 1), "recentred");
  }
  {  // Head pitched 30 degrees up: forward is below head forward (+y in F-29 camera).
    const Mat p = math::from_angles(0, 30 * deg, 0);
    const Mat pose[2] = {p, p};
    const HeadView h = math::head_view(pose, fov, size, 0);
    to_head(h, ahead, v);
    check(near(v[0], 0) && near(v[1], -0.5) && near(v[2], std::cos(30 * deg)), "looking up");
    const auto cam = math::seat_to_camera(h.head_from_seat);
    check(near(cam[5], 0.5) && near(cam[8], std::cos(30 * deg)), "F-29 camera conversion for pitch up");
  }
  {  // Head rolled 90 degrees clockwise: up is to head's left, down is to head's right.
    const Mat p = math::from_angles(0, 0, 90 * deg);
    const Mat pose[2] = {p, p};
    const HeadView h = math::head_view(pose, fov, size, 0);
    const double up[3] = {0, 1, 0};
    to_head(h, up, v);
    check(near(v[0], 1) && near(v[1], 0) && near(v[2], 0), "rolled clockwise");
    const auto cam = math::seat_to_camera(h.head_from_seat);
    check(near(cam[1], 1) && near(cam[4], 0), "F-29 camera conversion for roll");
  }
  {  // Canted eyes.
    const Mat pose[2] = {math::from_angles(-5 * deg, 0, 0), math::from_angles(5 * deg, 0, 0)};
    const HeadView h = math::head_view(pose, fov, size, 0);
    to_head(h, ahead, v);
    check(near(v[0], 0) && near(v[2], 1), "head midway between canted eyes");
    check(h.tan_h > float(std::tan(50 * deg)) && h.tan_h < float(std::tan(50 * deg) * 1.1), "canted frustum");
  }
  {  // Eye positions in head axes.
    const Mat p = math::from_angles(90 * deg, 0, 0);
    const Mat pose[2] = {p, p};
    const double pos[2][3] = {{0, 0.1, -0.032}, {0, 0.1, 0.032}};
    const HeadView h = math::head_view(pose, fov, size, 0, pos);
    check(near(h.eye[0].pos[0], 0.032) && near(h.eye[0].pos[1], 0.1) && near(h.eye[0].pos[2], 0), "left eye pos");
    check(near(h.eye[1].pos[0], -0.032) && near(h.eye[1].pos[2], 0), "right eye pos");
  }
  {  // Quaternion yaw.
    const double s = std::sqrt(0.5);
    const Mat q = math::from_quat(0, s, 0, s);
    check(near(math::yaw_of(q), 90 * deg), "quaternion yaw");
  }
  {  // The 3D cockpit on a monitor: square pixels, and more below the horizon than above.
    const HeadView h = monitor_view(0, 0, 1024, 600, 90 * deg);
    const EyeView& e = h.eye[0];
    to_head(h, ahead, v);
    check(near(v[2], 1), "the monitor's view is straight ahead");
    check(e.width == 1024 && e.height == 600 && near(e.tan_left, -e.tan_right) && -e.tan_down > e.tan_up, "monitor frustum");
    check(near((e.tan_right - e.tan_left) / 1024, (e.tan_up - e.tan_down) / 600), "monitor pixels are square");
    const HeadView right = monitor_view(90 * deg, 0, 1024, 600, 90 * deg);
    to_head(right, ahead, v);
    check(near(v[0], 1) && near(v[2], 0), "looking right on a monitor");
    auto tall = [](const EyeView& of) { return of.tan_up - of.tan_down; };
    const EyeView hd = monitor_view(0, 0, 1920, 1080, 90 * deg).eye[0], wide = monitor_view(0, 0, 2560, 1080, 90 * deg).eye[0];
    check(near(hd.tan_right, 1), "90 degrees across 16:9");
    check(near(wide.tan_up, hd.tan_up) && near(wide.tan_down, hd.tan_down) && wide.tan_right > 1.3f, "a wide window adds the sides");
    const EyeView old = monitor_view(0, 0, 800, 600, 90 * deg).eye[0], narrow = monitor_view(0, 0, 600, 900, 90 * deg).eye[0];
    check(near(tall(old), tall(hd)) && near(narrow.tan_right, old.tan_right) && tall(narrow) > tall(old), "a narrow window keeps the width of 4:3");
    for (int angle = 60; angle <= 120; angle += 10)
      for (int width : {600, 1920, 3840, 8000}) {
        const HeadView any = monitor_view(0, 0, width, 1080, angle * deg);
        const EyeView& of = any.eye[0];
        check(of.tan_up > 0 && of.tan_right < any.tan_h && near((of.tan_right - of.tan_left) / float(width), tall(of) / 1080),
              "horizon in view, square pixels and nothing culled at any field of view");
      }
  }
  {  // Panels in the cockpit: at their distance, facing the eye, not mirrored.
    for (const auto [yaw, pitch] : {std::pair{0.0, 0.0}, {38 * deg, 0.0}, {-38 * deg, 0.0}, {0.0, -45 * deg}}) {
      const Quad q = facing_quad(yaw, pitch, .7, .4, .2);
      double mid[3], u[3], w[3];
      for (size_t i = 0; i < 3; ++i) {
        mid[i] = (double(q[0][i]) + double(q[2][i])) / 2;
        u[i] = double(q[1][i]) - double(q[0][i]);
        w[i] = double(q[0][i]) - double(q[3][i]);
      }
      auto dot = [](const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
      check(near(std::sqrt(dot(mid, mid)), .7) && near(dot(u, u), .16) && near(dot(w, w), .04), "size and distance of a panel");
      check(near(dot(mid, u), 0) && near(dot(mid, w), 0) && near(dot(u, w), 0), "a panel faces the eye");
      check(near(mid[0], -std::sin(yaw) * std::cos(pitch) * .7) && near(mid[1], std::sin(pitch) * .7), "place of a panel");
      check(u[0] < 0 && w[1] > 0, "a panel is mirrored");
    }
  }
  return failures ? 1 : 0;
}
