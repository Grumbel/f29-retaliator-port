// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Takes the 3D scenes out of the running game, to be drawn natively, and what
// the game shows over them, like the cockpit and HUD.
#pragma once

#include "amiga/machine.hpp"
#include "did/frame.hpp"

#include <array>
#include <cstdint>
#include <vector>

class NativeView final : public amiga::Observer {
public:
  static constexpr int MAX_SCALE = 8;
  struct Config {
    bool on = false;
    bool smooth = true;  // move between the steps of the game
    int distance = 4;    // how far one can see, multiple of the original
  };

  explicit NativeView(amiga::Machine& machine);
  ~NativeView() override;

  void configure(const Config& config);
  // After loading a savestate.
  void forget();

  // Prepares a picture that is shown `later`, 0 to 1 frames after the last one of
  // the machine. False if there is no scene.
  bool update(double later = 0);
  bool smooth() const { return config_.smooth; }

  // After update() returned true:
  void draw(did::Painter& out) const;
  void draw_frame(const did::Frame& frame, did::Painter& out) const;
  const did::Frame& frame() const { return now_; }
  const did::Viewport& viewport() const { return now_.viewport; }
  did::Guest guest() const { return did::Guest(m_.ram, m_.ram_size); }
  // XRGB for the styles of did::FILL. KEEP is half transparent, as is the top
  // byte then; else that is 255.
  std::array<uint32_t, did::FILLS> colours() const;
  // 320x200 pixels, ARGB: transparent where the scene is.
  const std::vector<uint32_t>& overlay() const { return overlay_; }
  // For VR: HUD symbology alone (collimated at infinity) and the cockpit/panel
  // without those HUD pixels. Both 320x200 ARGB.
  const std::vector<uint32_t>& hud() const { return hud_; }
  const std::vector<uint32_t>& panel_overlay() const { return panel_overlay_; }
  // Both, drawn with the CPU, as XRGB pixels at a multiple of 320x200. Null if
  // that is not possible.
  const std::vector<uint32_t>* picture(int scale);

  void execute(amiga::Machine& machine, uint32_t pc) override;
  void memory_write(uint32_t addr, uint16_t opaque) override;

private:
  // What has been drawn to one of the game's screen buffers.
  struct Screen {
    uint32_t address = 0;  // 0: no scene
    bool finished = false;
    int height = 0;              // in original pixels
    std::vector<uint8_t> exact;  // colours of the original
    std::vector<uint8_t> hud_mask;  // 320x200: 1 where $162be drew HUD ink
    did::Frame frame;
  };

  void stop_hud_watch();
  void record(uint32_t screen);
  did::Frame at(double time) const;

  amiga::Machine& m_;
  Config config_;
  std::array<Screen, 2> screens_;
  Screen* hud_screen_ = nullptr;
  uint32_t hud_base_ = 0;
  did::Frame now_, from_, to_;  // to_ is the last step of the game
  bool moving_ = false;         // from_ and to_ are valid
  // Times are in frames of the machine. What happens while frame_count() is n is
  // shown from n + 1 on.
  uint64_t step_at_ = 0;
  double step_length_ = 4;      // in frames, averaged
  std::vector<uint32_t> overlay_, hud_, panel_overlay_, picture_;
};
