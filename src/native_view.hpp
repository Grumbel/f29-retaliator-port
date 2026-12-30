// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Takes the 3D scenes out of the running game, to be drawn natively, and what
// the game shows over them, like the cockpit and HUD. How a scene is found in the
// memory of the Amiga is in native_amiga.cpp, and of the PC in native_pc.cpp.
#pragma once

#include "computer.hpp"
#include "did/frame.hpp"
#include "motion.hpp"
#include "step_clock.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <utility>
#include <vector>

class NativeView {
public:
  static constexpr int MAX_SCALE = 8;
  struct Config {
    bool on = false;
    bool smooth = true;  // move between the steps of the game
    int distance = 4;    // how far one can see, multiple of the original
    bool specks = true;  // on the ground, to see how fast one flies
    bool haze = true;    // aerial perspective: distant things fade toward the sky
  };

  static std::unique_ptr<NativeView> create(Computer& machine);
  virtual ~NativeView() = default;

  void configure(const Config& config);
  // After loading a savestate.
  virtual void forget();

  // Prepares a picture that is shown `later`, 0 to 1 frames after the last one of
  // the machine. False if there is no scene.
  bool update(double later = 0);
  bool smooth() const { return config_.smooth; }
  bool haze() const { return config_.haze; }

  // After update() returned true:
  void draw(did::Painter& out) const;
  void draw_frame(const did::Frame& frame, did::Painter& out) const;
  const did::Frame& frame() const { return now_; }
  const did::Viewport& viewport() const { return now_.viewport; }
  virtual did::Guest guest() const = 0;  // memory in the layout of the Amiga version
  // XRGB for the styles of did::FILL. KEEP is half transparent, as is the top
  // byte then; else that is 255.
  std::array<uint32_t, did::FILLS> colours() const;
  // 320x200 pixels, ARGB: transparent where the scene is.
  const std::vector<uint32_t>& overlay() const { return overlay_; }
  // For VR: HUD symbology alone (collimated at infinity) and the cockpit/panel
  // without those HUD pixels. Both 320x200 ARGB.
  const std::vector<uint32_t>& hud() const { return hud_; }
  const std::vector<uint32_t>& panel_overlay() const { return panel_overlay_; }
  // The player's plane, what has happened to it since the last call, and whether the
  // game goes on: it draws no new scenes while it is paused.
  virtual Flight flight() const = 0;
  Jolts take_jolts() { return std::exchange(jolts_, {}); }
  bool flying() const { return !steps_.empty() && machine_.frame_count() - step_at_ < 25; }
  // Both, drawn with the CPU, as XRGB pixels at a multiple of 320x200. Null if
  // that is not possible.
  const std::vector<uint32_t>* picture(int scale);

protected:
  explicit NativeView(Computer& machine) : machine_(machine) {}

  // The screen buffer that is displayed, and the 16 colours of a line of it.
  virtual uint32_t shown_screen() const = 0;
  virtual std::array<uint32_t, 16> palette(size_t y) const = 0;

  // What differs from the Amiga version in a recorded scene.
  virtual void adjust(did::Frame&) const {}
  // The angles of the flight model, before the game has rounded them.
  virtual did::Angles exact_angles() const { return did::flight_angles(guest()); }
  // What each step adds to the heading, however long it is.
  virtual double turn_of_step() const { return 0; }
  // By how many frames the last step of the game has moved the world, if it knows,
  // or else 0: all steps are the same.
  virtual double step_length() const { return 0; }

  // The game is about to draw a scene to a screen buffer; what it draws next is
  // the HUD; that is done; and it is about to show the buffer.
  // `drawn` has the original's colours of the scene, if it has been drawn already.
  void record(uint32_t screen, std::vector<uint8_t> drawn = {});
  bool begin_hud(uint32_t screen);  // false if there is no scene
  void end_hud() { hud_screen_ = nullptr; }
  void hud_pixel(int x, int y);
  void show(uint32_t screen);
  bool on() const { return config_.on; }
  Jolts jolts_;

private:
  // What has been drawn to one of the game's screen buffers.
  struct Screen {
    uint32_t address = 0;  // 0: no scene
    bool finished = false;
    int height = 0;              // in original pixels
    std::vector<uint8_t> exact;  // colours of the original
    std::vector<uint8_t> hud_mask;  // 320x200: 1 where the HUD has been drawn
    did::Frame frame;
  };

  did::Frame at(double time) const;

  Computer& machine_;
  Config config_;
  std::array<Screen, 3> screens_;  // the PC has three pages
  Screen* hud_screen_ = nullptr;
  struct Step { double time; did::Frame frame; };
  did::Frame now_;
  std::deque<Step> steps_;  // of the game, from the one before the picture to the last
  StepClock clock_;         // when they are shown
  // Times are in frames of the machine. What happens while frame_count() is n is
  // shown from n + 1 on.
  uint64_t step_at_ = 0;
  std::vector<uint32_t> overlay_, hud_, panel_overlay_, picture_;
};

std::unique_ptr<NativeView> make_amiga_view(Computer& machine);
std::unique_ptr<NativeView> make_pc_view(Computer& machine);
