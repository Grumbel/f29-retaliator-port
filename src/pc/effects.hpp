// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// New sound effects in place of those the game plays on the PC speaker. The game
// starts all of them through one routine of its sound driver, by number and on one
// of two channels. That routine is watched and goes on as before, so that the game
// itself does not notice; only the speaker is not heard. See docs/game.md.
#pragma once

#include "pc/sound_tools.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace pc {

class Jet;

// What the sound of the engine and of the air follows.
struct JetState {
  bool outside = false;  // the view
  float engine = 0;      // how loud, 0 to 1
  float air = 0;         // the wind, 0 to 1; it also needs speed
  float power = 0;       // throttle, 0 to 1
  float speed = 0;       // of the plane, 1 is 800 knots
  float burner = 0;      // afterburner, 0 to 1
  float height = 10000;  // above the ground, in feet
  float load = 0;        // g more or less than 1
  float gear = 0, flaps = 0, brakes = 0;  // 1 when they are out
};

class Effects {
public:
  // The numbers are the game's, except for the last four.
  static constexpr int WIND = 1, ENGINE_OUTSIDE = 2, ENGINE_INSIDE = 3, THREAT = 4, EJECT_ALARM = 27,
                       AFTERBURNER = 31, GEAR = 32, FLAPS = 33, BRAKES = 34, COUNT = 35;
  // Of the file with a replacement, without ".wav"; null for 0, which means silence.
  static const char* name(int effect);
  static bool loops(int effect);
  // The new sound, -1 to 1. One that loops has no seam. The engine and afterburner
  // are an example at full throttle: they are made while they play, see jet.hpp.
  static std::vector<float> synthesize(int effect, int sample_rate);

  explicit Effects(int sample_rate);
  ~Effects();

  void set_on(bool on);
  bool on() const { return on_; }
  // 0 to 1. An engine and wind at 1 nearly drown the others.
  struct Volumes { float engine = .6f, wind = .6f, weapons = 1, cockpit = 1; };
  void set_volumes(const Volumes& volumes) { volumes_ = volumes; }
  // Something else than the built-in sound, at the sample rate of the machine.
  void replace(int effect, std::vector<float> samples);
  void forget();  // everything that is playing

  // Linear address of the driver's routine. AL is the effect, DL the channel.
  static uint32_t routine(uint16_t program) { return driver(program) + 0xC92; }
  // Whether the driver is in memory. Other versions of the game may have another.
  static bool found(const uint8_t* ram, uint16_t program);
  // The routine is called, `delay` samples after the start of the next mix().
  void start(int effect, size_t delay);
  // Adds `frames` stereo samples. What goes on for longer is read from the state of
  // the driver, so that it is there again after loading a savestate.
  void mix(const uint8_t* ram, uint16_t program, std::vector<int16_t>& audio, size_t frames);

private:
  struct Voice { int effect = 0; size_t at = 0, delay = 0; float gain = 1; };
  struct Loop {
    int effect = 0;
    double at = 0;
    float gain = 0, rate = 1, to_gain = 0, to_rate = 1;
  };

  static uint32_t driver(uint16_t program) { return uint32_t(uint16_t(program + 0x5452)) << 4; }
  void follow(const uint8_t* ram, uint16_t program, size_t frames);

  int rate_;
  bool on_ = false;
  Volumes volumes_;
  std::array<std::vector<float>, COUNT> sounds_;
  std::array<bool, COUNT> replaced_{};
  std::vector<Voice> voices_;
  std::array<Loop, 5> loops_ = {{{WIND}, {ENGINE_OUTSIDE}, {ENGINE_INSIDE}, {AFTERBURNER}, {EJECT_ALARM}}};
  std::unique_ptr<Jet> jet_;
  JetState flight_;
  Filter canopy_;          // between the cockpit and sounds from outside
  float outside_ = 0;      // follows the view
  void levers(const uint8_t* game, size_t frames);
  bool moving(const uint8_t* game, size_t frames);

  std::array<uint8_t, 12> position_{};
  size_t moving_ = 0;      // samples left until the plane counts as standing
  int levers_ = -1;        // gear, flaps and brakes as they were; -1 is unknown
  size_t key_ = 0;         // samples left in which a lever may follow a key
  size_t quiet_ = 0;       // samples since the engine's channel fell silent
  double next_beep_ = 0;   // of the threat warning, in samples
  float volume_ = 0;       // follows the game's own switch
  std::vector<float> sum_, far_;
};

}  // namespace pc
