// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The picture of the running game with its 3D scenes drawn natively at a
// higher resolution. What the game shows over a scene, like the cockpit, stays.
#pragma once

#include "amiga/machine.hpp"

#include <array>
#include <cstdint>
#include <vector>

class NativeView final : public amiga::Observer {
public:
  static constexpr int MAX_SCALE = 8;

  explicit NativeView(amiga::Machine& machine);

  // Multiple of 320x200; 0 turns it off.
  void set_scale(int scale);
  int scale() const { return scale_; }
  int width() const { return 320 * scale_; }
  int height() const { return amiga::FB_H * scale_; }

  // The last frame of the machine as XRGB pixels, or null if it has no scene.
  const std::vector<uint32_t>* picture();
  // After loading a savestate.
  void forget();

  void execute(amiga::Machine& machine, uint32_t pc) override;

private:
  // What has been drawn to one of the game's screen buffers.
  struct Scene {
    uint32_t screen = 0;  // address of the buffer, 0: none
    bool finished = false;
    int height = 0;               // in original pixels
    std::vector<uint8_t> exact;   // colours of the original
    std::vector<uint8_t> smooth;  // see did::Smooth
  };

  void draw(uint32_t screen);

  amiga::Machine& m_;
  int scale_ = 0;
  std::array<Scene, 2> scenes_;
  std::vector<uint32_t> picture_;
};
