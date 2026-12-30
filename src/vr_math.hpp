// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Head and eye geometry for OpenXR VR, with no OpenXR or OpenGL dependency.
//
// OpenXR: x right, y up, z backward; an orientation rotates eye vectors into
// the reference space.
// Seat / cockpit space: x left, y up, z forward; matrices are row-major and
// act on column vectors.
//
// The "seat" is the reference space turned about the vertical so that its
// forward direction is where the pilot looked when the view was centred.
// The game's own view direction is the seat's forward direction, so head
// rotation relative to the seat is applied on top of the game's camera.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace vr {

// One eye of a head-mounted display. Rotations are row-major, between
// spaces with x left, y up, z forward.
struct EyeView {
  std::array<float, 9> from_head{1, 0, 0, 0, 1, 0, 0, 0, 1};  // head -> eye
  // Eye position in head axes and metres, relative to the seat's camera point.
  std::array<float, 3> pos{0, 0, 0};
  // Tangents of the half angles, signed as in OpenXR (left and down negative).
  float tan_left = -1, tan_right = 1, tan_up = 1, tan_down = -1;
  int width = 0, height = 0;  // pixels of the eye's picture
};

struct HeadView {
  // Seat (game view) -> head (centre of the two eyes), x left, y up, z forward.
  std::array<float, 9> head_from_seat{1, 0, 0, 0, 1, 0, 0, 0, 1};
  // Symmetric frustum around the head's forward direction containing both eyes.
  float tan_h = 1, tan_v = 1;
  EyeView eye[2];
};

namespace math {

using Mat = std::array<double, 9>;

inline Mat mul(const Mat& a, const Mat& b) {
  Mat r{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      r[size_t(i * 3 + j)] = a[size_t(i * 3)] * b[size_t(j)] +
                             a[size_t(i * 3 + 1)] * b[size_t(3 + j)] +
                             a[size_t(i * 3 + 2)] * b[size_t(6 + j)];
  return r;
}

inline Mat transpose(const Mat& a) { return {a[0], a[3], a[6], a[1], a[4], a[7], a[2], a[5], a[8]}; }

// Unit quaternion (x, y, z, w) as a rotation matrix.
inline Mat from_quat(double x, double y, double z, double w) {
  const double n = std::sqrt(x * x + y * y + z * z + w * w);
  if (n < 1e-9) return {1, 0, 0, 0, 1, 0, 0, 0, 1};
  x /= n, y /= n, z /= n, w /= n;
  return {1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),
          2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
          2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y)};
}

// OpenXR axes: rotation about the vertical by `a` radians, positive to the left.
inline Mat about_y(double a) {
  const double c = std::cos(a), s = std::sin(a);
  return {c, 0, s, 0, 1, 0, -s, 0, c};
}

// A head turned `yaw` to the right, `pitch` up and rolled `roll` clockwise
// (radians), in OpenXR axes.
inline Mat from_angles(double yaw, double pitch, double roll) {
  const double cp = std::cos(pitch), sp = std::sin(pitch), cr = std::cos(-roll), sr = std::sin(-roll);
  const Mat rx{1, 0, 0, 0, cp, -sp, 0, sp, cp}, rz{cr, -sr, 0, sr, cr, 0, 0, 0, 1};
  return mul(about_y(-yaw), mul(rx, rz));
}

// The angle about the vertical of a pose's forward direction (see about_y).
inline double yaw_of(const Mat& pose) { return std::atan2(pose[2], pose[8]); }

// OpenXR (x right, y up, z back) -> seat/display (x left, y up, z forward).
inline std::array<float, 9> to_seat(const Mat& m) {
  std::array<float, 9> r{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      r[size_t(i * 3 + j)] = float(((i == 1) != (j == 1)) ? -m[size_t(i * 3 + j)] : m[size_t(i * 3 + j)]);
  return r;
}

// Seat/display (x left, y up, z forward) -> F-29 camera (x right, y down, z forward).
// This is a 180-degree rotation about Z: diag(-1, -1, 1).
inline std::array<double, 9> seat_to_camera(const std::array<float, 9>& m) {
  std::array<double, 9> r{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      r[size_t(i * 3 + j)] = ((i == 2) != (j == 2)) ? -double(m[size_t(i * 3 + j)]) : double(m[size_t(i * 3 + j)]);
  return r;
}

// The orientation midway between the two eyes (canted displays differ slightly).
inline Mat midway(const Mat eye_pose[2]) {
  Mat head{};
  for (size_t i = 0; i < 9; ++i) head[i] = eye_pose[0][i] + eye_pose[1][i];
  auto col = [&](int c, double v[3]) { for (int r = 0; r < 3; ++r) v[r] = head[size_t(r * 3 + c)]; };
  auto norm = [](double v[3]) {
    const double n = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int r = 0; r < 3; ++r) v[r] = n > 1e-12 ? v[r] / n : (r == 0 ? 1.0 : 0.0);
  };
  double z[3], y[3], x[3];
  col(2, z);
  norm(z);
  col(1, y);
  const double d = y[0] * z[0] + y[1] * z[1] + y[2] * z[2];
  for (int r = 0; r < 3; ++r) y[r] -= d * z[r];
  norm(y);
  x[0] = y[1] * z[2] - y[2] * z[1];
  x[1] = y[2] * z[0] - y[0] * z[2];
  x[2] = y[0] * z[1] - y[1] * z[0];
  return {x[0], y[0], z[0], x[1], y[1], z[1], x[2], y[2], z[2]};
}

// Builds a HeadView from the two eyes (OpenXR axes, FOV angles in radians:
// left, right, up, down, picture sizes), the seat's yaw, and optional eye
// positions in metres (reference space, OpenXR axes).
inline HeadView head_view(const Mat eye_pose[2], const double fov[2][4], const int size[2][2], double seat_yaw,
                          const double (*eye_pos)[3] = nullptr) {
  HeadView h;
  const Mat head = midway(eye_pose);
  h.head_from_seat = to_seat(mul(transpose(head), about_y(seat_yaw)));
  double th = 0, tv = 0;
  for (int e = 0; e < 2; ++e) {
    EyeView& v = h.eye[e];
    v.from_head = to_seat(mul(transpose(eye_pose[e]), head));
    v.tan_left = float(std::tan(fov[e][0]));
    v.tan_right = float(std::tan(fov[e][1]));
    v.tan_up = float(std::tan(fov[e][2]));
    v.tan_down = float(std::tan(fov[e][3]));
    v.width = size[e][0];
    v.height = size[e][1];
    if (eye_pos) {
      double q[3];
      for (int r = 0; r < 3; ++r)
        q[r] = head[size_t(r)] * eye_pos[e][0] + head[size_t(3 + r)] * eye_pos[e][1] +
               head[size_t(6 + r)] * eye_pos[e][2];
      v.pos = {float(-q[0]), float(q[1]), float(-q[2])};
    }
    for (float tx : {v.tan_left, v.tan_right})
      for (float ty : {v.tan_up, v.tan_down}) {
        const double p[3] = {-double(tx), double(ty), 1.0};
        double q[3];
        for (int r = 0; r < 3; ++r)
          q[r] = double(v.from_head[size_t(r)]) * p[0] + double(v.from_head[size_t(3 + r)]) * p[1] +
                 double(v.from_head[size_t(6 + r)]) * p[2];
        const double zf = std::max(q[2], 0.05);
        th = std::max(th, std::fabs(q[0]) / zf);
        tv = std::max(tv, std::fabs(q[1]) / zf);
      }
  }
  h.tan_h = float(std::clamp(th * 1.04, 0.3, 4.0));
  h.tan_v = float(std::clamp(tv * 1.04, 0.3, 4.0));
  return h;
}

// Projection matrix on eye-space vectors (x left, y up, z forward), row-major:
// clip.x = p[0]*x + p[2]*z, clip.y = p[4]*y + p[5]*z, clip.w = z.
inline void eye_projection(const EyeView& e, double out[9]) {
  const double dx = double(e.tan_right) - double(e.tan_left), dy = double(e.tan_up) - double(e.tan_down);
  const double p[9] = {-2.0 / dx, 0, -(double(e.tan_right) + double(e.tan_left)) / dx,
                       0, 2.0 / dy, -(double(e.tan_up) + double(e.tan_down)) / dy,
                       0, 0, 1};
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) {
      double v = 0;
      for (int k = 0; k < 3; ++k) v += p[r * 3 + k] * double(e.from_head[size_t(k * 3 + c)]);
      out[r * 3 + c] = v;
    }
}

}  // namespace math

// The view of the 3D cockpit on a monitor: one eye at the pilot's place, looking
// `yaw` to the right and `pitch` up (radians). The middle of the picture is below
// the horizon, as in the game, so that the instruments are in view.
// `fov` is the horizontal field of view of a 16:9 picture, in radians. A wider
// picture shows more at the sides; one narrower than 4:3 as much as 4:3 does, and
// more above and below.
// The head can be moved and turned against the seat: `pos` in metres to the left,
// up and ahead, `tilt` in radians: nodding up, turning right, rolling clockwise.
inline HeadView monitor_view(double yaw, double pitch, int width, int height, double fov,
                             const std::array<double, 3>& pos = {}, const std::array<double, 3>& tilt = {}) {
  constexpr double MOST = 3.7;                // to the side; HeadView::tan_h ends at 4
  constexpr double BELOW = .26, FULL = .58;   // tangents; closer than FULL, BELOW shrinks too
  const double aspect = double(std::max(width, 1)) / std::max(height, 1);
  double half = std::tan(fov / 2) * 9 / 16;   // of the height
  if (aspect < 4. / 3) half *= 4. / 3 / aspect;
  half = std::min(half, MOST / aspect);
  const double below = BELOW * std::min(half / FULL, 1.0), up = half - below, down = half + below;
  const double side = std::atan(half * aspect);
  const math::Mat pose = math::mul(math::from_angles(tilt[1], tilt[0], tilt[2]), math::from_angles(yaw, pitch, 0));
  const math::Mat poses[2] = {pose, pose};
  const double edge[4] = {-side, side, std::atan(up), -std::atan(down)};
  const double fovs[2][4] = {{edge[0], edge[1], edge[2], edge[3]}, {edge[0], edge[1], edge[2], edge[3]}};
  const int sizes[2][2] = {{width, height}, {width, height}};
  const double eyes[2][3] = {{-pos[0], pos[1], -pos[2]}, {-pos[0], pos[1], -pos[2]}};
  return math::head_view(poses, fovs, sizes, 0, eyes);
}

// Moves both eyes against the seat: metres to the left, up and ahead.
inline void shift(HeadView& head, const std::array<double, 3>& pos) {
  for (EyeView& eye : head.eye)
    for (size_t r = 0; r < 3; ++r)
      for (size_t c = 0; c < 3; ++c) eye.pos[r] += float(double(head.head_from_seat[3 * r + c]) * pos[c]);
}

// A rectangle in the seat's space, in metres: top left, top right, bottom right,
// bottom left, as its viewer sees them.
using Quad = std::array<std::array<float, 3>, 4>;

// `distance` ahead of the eye, turned `yaw` to the right and `pitch` up
// (radians), and facing the eye.
inline Quad facing_quad(double yaw, double pitch, double distance, double width, double height) {
  const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
  Quad q{};
  for (size_t i = 0; i < 4; ++i) {
    const double x = (i == 1 || i == 2 ? .5 : -.5) * width, y = (i < 2 ? .5 : -.5) * height;
    q[i] = {float(-sy * cp * distance - cy * x + sy * sp * y), float(sp * distance + cp * y),
            float(cy * cp * distance - sy * x - cy * sp * y)};
  }
  return q;
}
}  // namespace vr
