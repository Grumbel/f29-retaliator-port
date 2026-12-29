// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Keyboard and gamepad to the keyboard and joystick of the emulated computer.
#pragma once

#include "computer.hpp"
#include "keymap.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <utility>
#include <vector>

class Input {
public:
  explicit Input(Computer& machine) : m_(machine) {}

  static constexpr int BUTTONS = SDL_GAMEPAD_BUTTON_COUNT;

  // What one gamepad button sends. LB and RB are shifts: RB changes the D-pad,
  // LB changes the face buttons. A shift applies only when it is already held.
  struct Binding {
    enum class Act { None, Fire, Key, View };
    Act act = Act::None;
    SDL_Scancode key = SDL_SCANCODE_UNKNOWN;
  };

  static Binding binding(int button, bool lb, bool rb, int view = 0) {
    const bool dpad = button == SDL_GAMEPAD_BUTTON_DPAD_UP || button == SDL_GAMEPAD_BUTTON_DPAD_DOWN
        || button == SDL_GAMEPAD_BUTTON_DPAD_LEFT || button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
    const bool face = button == SDL_GAMEPAD_BUTTON_SOUTH || button == SDL_GAMEPAD_BUTTON_EAST
        || button == SDL_GAMEPAD_BUTTON_WEST || button == SDL_GAMEPAD_BUTTON_NORTH;
    if (dpad && rb) {
      switch (button) {
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return key(SDL_SCANCODE_1);   // MFD 1
        case SDL_GAMEPAD_BUTTON_DPAD_UP: return key(SDL_SCANCODE_2);     // MFD 2
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return key(SDL_SCANCODE_3);  // MFD 3
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return key(SDL_SCANCODE_S);   // stealth
        default: break;
      }
    }
    if (face && lb) {
      switch (button) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return key(SDL_SCANCODE_8);          // afterburner
        case SDL_GAMEPAD_BUTTON_EAST: return key(SDL_SCANCODE_R);           // radar range
        case SDL_GAMEPAD_BUTTON_WEST: return view_key(view);                // cockpit view
        case SDL_GAMEPAD_BUTTON_NORTH: return key(SDL_SCANCODE_H);          // HUD
        default: break;
      }
    }
    switch (button) {
      case SDL_GAMEPAD_BUTTON_SOUTH: return {Binding::Act::Fire, {}};       // fire
      case SDL_GAMEPAD_BUTTON_EAST: return key(SDL_SCANCODE_RETURN);        // next weapon
      case SDL_GAMEPAD_BUTTON_WEST: return key(SDL_SCANCODE_T);             // lock target
      case SDL_GAMEPAD_BUTTON_NORTH: return key(SDL_SCANCODE_X);            // drop the lock
      case SDL_GAMEPAD_BUTTON_LEFT_STICK: return key(SDL_SCANCODE_KP_0);    // chaff
      case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return key(SDL_SCANCODE_KP_PERIOD);  // flare
      case SDL_GAMEPAD_BUTTON_DPAD_UP: return key(SDL_SCANCODE_B);          // brakes
      case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return key(SDL_SCANCODE_G);        // gear
      case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return key(SDL_SCANCODE_F);        // flaps
      case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return key(SDL_SCANCODE_HOME);    // level the wings
      default: return {};
    }
  }

  // Right stick Y, SDL's up is negative. 1 is more thrust. 0 inside the dead zone.
  static int throttle_direction(int ry) {
    constexpr int dead = 10000;
    if (ry < -dead) return 1;
    if (ry > dead) return -1;
    return 0;
  }
  // How many of each four frames the throttle key is held. 4 is constant.
  static int throttle_level(int ry) {
    constexpr int dead = 10000, full = 26000;
    const int mag = std::abs(ry);
    if (mag <= dead) return 0;
    if (mag >= full) return 4;
    const int level = (mag - dead) * 4 / (full - dead);
    return std::clamp(level, 1, 4);
  }

  static SDL_Scancode cockpit_view(int index) {
    constexpr SDL_Scancode keys[] = {
        SDL_SCANCODE_F1, SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_F4};
    return keys[index & 3];
  }

  // Host key. The cursor keys and, but for the PC, the right Ctrl are the joystick
  // as well.
  void key(SDL_Scancode sc, bool down) {
    if (held_[size_t(sc)] == down) return;
    held_[size_t(sc)] = down;
    press(code(sc), down);
    joystick();
  }

  void button(int b, bool down) {
    if (b < 0 || b >= BUTTONS || pad_[size_t(b)] == down) return;
    pad_[size_t(b)] = down;
    if (b == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER || b == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) return;
    if (down) engage(b);
    else disengage(b);
    joystick();
  }

  // Sticks -32768 to 32767, triggers 0 to 32767. Right stick Y is the throttle.
  // Right trigger fires. Left stick X and Y are the joystick; right stick X is not used.
  void axes(int x, int y, int /*rx*/, int ry, int /*left_trigger*/, int right_trigger) {
    const int dead = 11000;
    stick_ = {y < -dead, y > dead, x < -dead, x > dead};
    fire_ = right_trigger > (fire_ ? 8000 : 14000);
    throttle(ry);
    joystick();
  }

  // Set by scripts.
  void script_joystick(bool up, bool down, bool left, bool right, bool fire, bool fire2) {
    script_ = {up, down, left, right, fire, fire2};
    joystick();
  }

  // For `frames` from now, whatever else is held.
  void tap(SDL_Scancode sc, uint64_t delay = 0, uint64_t frames = 5) {
    const uint64_t now = m_.frame_count();
    timed_.push_back({now + delay, code(sc), true});
    timed_.push_back({now + delay + frames, code(sc), false});
  }
  void update() {
    for (size_t i = 0; i < timed_.size();)
      if (timed_[i].frame <= m_.frame_count()) {
        press(timed_[i].code, timed_[i].down);
        timed_.erase(timed_.begin() + long(i));
      } else {
        ++i;
      }
  }

  void release_buttons() {
    for (int b = 0; b < BUTTONS; ++b) button(b, false);
    axes(0, 0, 0, 0, 0, 0);
  }
  void release_all() {
    for (size_t sc = 0; sc < held_.size(); ++sc) key(SDL_Scancode(sc), false);
    release_buttons();
  }
  // After a savestate has been loaded: nothing is pressed as far as the game
  // knows; what still is has to be pressed again.
  void forget() {
    held_ = {}; pad_ = {}; count_ = {}; sent_ = {}; stick_keys_ = {};
    fire_ = throttle_up_ = throttle_down_ = false;
    view_ = 0;
    stick_ = {}; script_ = {};
    timed_.clear();
    joystick();
  }

private:
  int code(SDL_Scancode sc) const { return key_code(m_.platform(), sc); }
  static Binding key(SDL_Scancode sc) { return {Binding::Act::Key, sc}; }
  static Binding view_key(int view) { return {Binding::Act::View, cockpit_view(view)}; }

  // Two host controls may mean the same key.
  void press(int code, bool down) {
    if (code < 0) return;
    int& n = count_[size_t(code & 0x7F)];
    if (down ? n++ == 0 : n > 0 && --n == 0) m_.key(uint8_t(code), down);
  }

  void engage(int b) {
    const Binding bind = binding(b, pad_[SDL_GAMEPAD_BUTTON_LEFT_SHOULDER], pad_[SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER], view_);
    sent_[size_t(b)] = bind;
    if (bind.act == Binding::Act::Key || bind.act == Binding::Act::View) press(code(game_key(m_.platform(), bind.key)), true);
  }
  void disengage(int b) {
    const Binding bind = sent_[size_t(b)];
    sent_[size_t(b)] = {};
    if (bind.act == Binding::Act::Key || bind.act == Binding::Act::View) press(code(game_key(m_.platform(), bind.key)), false);
    if (bind.act == Binding::Act::View) view_ = (view_ + 1) & 3;
  }

  // The game repeats `-` and `=` every step they are held. Further from the
  // centre holds the key for more of each four frames. The DOS version counts how
  // often they are pressed, so there they are pressed more often instead.
  void throttle(int ry) {
    const int level = throttle_level(ry);
    const int dir = throttle_direction(ry);
    const int period = m_.platform() == Platform::Pc ? 14 - 3 * level : 4;
    const int held = m_.platform() == Platform::Pc ? period / 2 : level;
    const bool on = level > 0 && int(m_.frame_count() % uint64_t(period)) < held;
    const bool up = on && dir > 0;
    const bool down = on && dir < 0;
    if (up != throttle_up_) press(code(SDL_SCANCODE_EQUALS), throttle_up_ = up);
    if (down != throttle_down_) press(code(SDL_SCANCODE_MINUS), throttle_down_ = down);
  }

  void joystick() {
    auto k = [this](SDL_Scancode sc) { return held_[size_t(sc)]; };
    bool up = k(SDL_SCANCODE_UP) || stick_[0] || script_[0];
    bool down = k(SDL_SCANCODE_DOWN) || stick_[1] || script_[1];
    bool left = k(SDL_SCANCODE_LEFT) || stick_[2] || script_[2];
    bool right = k(SDL_SCANCODE_RIGHT) || stick_[3] || script_[3];
    // No joystick can do both.
    if (up && down) up = down = false;
    if (left && right) left = right = false;
    const bool pc = m_.platform() == Platform::Pc;
    const bool south = pad_[SDL_GAMEPAD_BUTTON_SOUTH] && sent_[SDL_GAMEPAD_BUTTON_SOUTH].act == Binding::Act::Fire;
    const bool fire = (!pc && k(SDL_SCANCODE_RCTRL)) || south || fire_ || script_[4];
    m_.joystick(up, down, left, right, fire, script_[5]);
    // The DOS version looks at the joystick only after J has been pressed, but
    // always at the keys.
    if (!pc) return;
    const std::array<bool, 5> keys{stick_[0] || script_[0], stick_[1] || script_[1], stick_[2] || script_[2],
                                   stick_[3] || script_[3], fire};
    constexpr SDL_Scancode CODES[] = {SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_SPACE};
    for (size_t i = 0; i < keys.size(); ++i)
      if (keys[i] != stick_keys_[i]) press(code(CODES[i]), stick_keys_[i] = keys[i]);
  }

  struct Timed { uint64_t frame; int code; bool down; };
  Computer& m_;
  std::array<bool, SDL_SCANCODE_COUNT> held_{};
  std::array<bool, BUTTONS> pad_{};
  std::array<Binding, BUTTONS> sent_{};
  std::array<int, 128> count_{};
  std::array<bool, 4> stick_{};
  std::array<bool, 6> script_{};
  std::array<bool, 5> stick_keys_{};  // pressed for the stick
  bool fire_ = false, throttle_up_ = false, throttle_down_ = false;
  int view_ = 0;  // next cockpit view for LB + west: front, rear, left, right
  std::vector<Timed> timed_;
};
