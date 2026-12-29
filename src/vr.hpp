// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Head-mounted display (--vr): an OpenXR session on the window's OpenGL
// context and the eye framebuffers (colour + depth/stencil, optional MSAA).
// Without OpenXR (not built in, or Options::simulate) the same path runs
// with a fixed head and mirrors both eyes side by side into the window.
#pragma once

#include "vr_math.hpp"

#include <array>
#include <memory>
#include <string>

namespace vr {

using GetProc = void* (*)(const char*);

class Session {
public:
  struct Options {
    bool simulate = false;
    // Simulated head, degrees: turned right, up, rolled clockwise; FOV and size.
    float yaw = 0, pitch = 0, roll = 0, fov = 90;
    int eye_size = 1024;
    int samples = 4;  // multisampling of the eyes' pictures
    bool stereo = true;
    float ipd = 0.064f;
    std::array<float, 3> lean{};  // where the simulated head is: right, up, forward in metres
  };

  Session();
  ~Session();
  static bool has_openxr();
  // The window's OpenGL context must be current.
  bool init(GetProc proc, const Options& opt, std::string& err);
  // End the session while the OpenGL context still exists.
  void shutdown();
  bool simulated() const;
  std::string description() const;

  enum class Step {
    Idle,    // no session running: draw the window as usual
    Skip,    // frame waited for and ended, nothing to render
    Render,  // draw both eyes between begin_eye/end_eye, then end_frame()
  };
  Step begin_frame(HeadView& head);
  void begin_eye(int eye);  // binds the eye's framebuffer
  void end_eye(int eye);
  void end_frame();
  // Mirror the eyes' pictures into the default framebuffer (bound afterwards).
  void mirror(int win_w, int win_h);

  bool paced() const;
  bool exit_requested() const;
  void recentre();
  // Override eye distance in metres: < 0 headset's own, 0 mono.
  void set_eye_distance(float metres);
  float eye_distance() const;
  float headset_eye_distance() const;

private:
  struct Impl;
  std::unique_ptr<Impl> p_;
};

// Parse F29_VR_SIM="yaw,pitch,roll[,fov[,size[,ipd_mm[,right,up,forward]]]]" into
// Options; the last three move the head, in metres.
bool parse_sim(const char* spec, Session::Options& opt);

}  // namespace vr
