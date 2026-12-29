// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// What the emulated Amiga and the emulated PC have in common, as far as the
// window, the menu, the savestates and the native 3D scenes need it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// The picture is always 320x200 pixels, stored with two host pixels each so that
// the Amiga's hires fits as well.
constexpr int FB_W = 640, FB_H = 200;

class Host {
public:
  virtual ~Host() = default;
  virtual int audio_rate() const = 0;
  // Once per frame: FB_W x FB_H XRGB pixels and interleaved stereo samples.
  virtual void frame(const uint32_t* pixels, const int16_t* audio, size_t audio_frames) = 0;
};

enum class Platform { Amiga, Pc };

class Computer {
public:
  virtual ~Computer() = default;
  virtual Platform platform() const = 0;

  void set_host(Host* host) { host_ = host; }
  // Emulate until the end of the current video frame.
  virtual void run_frame() = 0;
  virtual bool halted() const = 0;
  // Halted because of an error, and not because the game has ended.
  virtual bool crashed() const { return halted(); }
  uint64_t frame_count() const { return frame_count_; }
  virtual double frames_per_second() const = 0;
  // XRGB pixels; the top byte is 255 where a hardware sprite is on top.
  const std::vector<uint32_t>& framebuffer() const { return fb_; }
  // Height of the picture if it is 4 units wide: a PC's 200 lines fill the
  // screen, and of an Amiga's 256 lines the game uses 200.
  virtual double picture_height() const = 0;

  // Savestates hold everything but the contents of the disk, so that loading
  // an old one does not take back what the game has saved since. Only between
  // two frames. If loading fails, nothing changes.
  virtual std::vector<uint8_t> save_state() = 0;
  virtual bool load_state(std::vector<uint8_t> data) = 0;

  static constexpr int MAX_CPU_SPEED = 16;
  virtual int cpu_speed() const = 0;  // multiple of the usual machine
  virtual void set_cpu_speed(int speed) = 0;

  // Codes of the emulated keyboard, 0 to 127, see keymap.hpp.
  virtual void key(uint8_t code, bool down) = 0;
  virtual void mouse_move(int dx, int dy) = 0;
  virtual void mouse_button(int button, bool down) = 0;  // 0 = left, 1 = right
  virtual void joystick(bool up, bool down, bool left, bool right, bool fire, bool fire2 = false) = 0;

  // What the game has saved: a number that changes with each write, and the
  // contents of the file or disk to keep.
  virtual uint64_t saved_writes() const = 0;
  virtual std::vector<uint8_t> saved_data() const = 0;

  virtual const uint8_t* memory() const = 0;
  virtual size_t memory_size() const = 0;

protected:
  Host* host_ = nullptr;
  std::vector<uint32_t> fb_ = std::vector<uint32_t>(size_t(FB_W) * FB_H);
  uint64_t frame_count_ = 0;
};
