// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Keyboard and gamepad to the Amiga's keyboard and joystick.
#pragma once

#include "amiga/machine.hpp"
#include "keymap.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstdlib>
#include <utility>
#include <vector>

class Input {
public:
  explicit Input(amiga::Machine& machine) : m_(machine) {}

  static constexpr int BUTTONS = SDL_GAMEPAD_BUTTON_COUNT;

  // Keys sent by the gamepad's buttons.
  static SDL_Scancode button_key(int b) {
    switch (b) {
      case SDL_GAMEPAD_BUTTON_EAST: return SDL_SCANCODE_RETURN;            // next weapon
      case SDL_GAMEPAD_BUTTON_WEST: return SDL_SCANCODE_T;                 // lock target
      case SDL_GAMEPAD_BUTTON_NORTH: return SDL_SCANCODE_8;                // afterburner
      case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return SDL_SCANCODE_MINUS;    // throttle
      case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return SDL_SCANCODE_EQUALS;
      case SDL_GAMEPAD_BUTTON_LEFT_STICK: return SDL_SCANCODE_F;           // flaps
      case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return SDL_SCANCODE_KP_PERIOD;  // flare
      case SDL_GAMEPAD_BUTTON_BACK: return SDL_SCANCODE_G;                 // gear
      case SDL_GAMEPAD_BUTTON_DPAD_UP: return SDL_SCANCODE_F1;             // views
      case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return SDL_SCANCODE_F2;
      case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return SDL_SCANCODE_F3;
      case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return SDL_SCANCODE_F4;
      default: return SDL_SCANCODE_UNKNOWN;
    }
  }

  // Host key. The cursor keys and the right Ctrl are the joystick as well.
  void key(SDL_Scancode sc, bool down) {
    if (held_[size_t(sc)] == down) return;
    held_[size_t(sc)] = down;
    if (const int code = amiga_rawkey(sc); code >= 0) press(code, down);
    joystick();
  }

  void button(int b, bool down) {
    if (b < 0 || b >= BUTTONS || pad_[size_t(b)] == down) return;
    pad_[size_t(b)] = down;
    if (const SDL_Scancode sc = button_key(b); sc != SDL_SCANCODE_UNKNOWN) press(amiga_rawkey(sc), down);
    joystick();
  }

  // Sticks -32768 to 32767, triggers 0 to 32767. Right trigger: fire, left: brakes on or off.
  void axes(int x, int y, int left_trigger, int right_trigger) {
    // Diagonals need less than the main directions, or they are hard to hold.
    const int dead = 11000;
    stick_ = {y < -dead, y > dead, x < -dead, x > dead};
    const bool brakes = left_trigger > (brakes_ ? 8000 : 14000);
    if (brakes != brakes_) press(amiga_rawkey(SDL_SCANCODE_B), brakes_ = brakes);
    fire_ = right_trigger > (fire_ ? 8000 : 14000);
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
    timed_.push_back({now + delay, amiga_rawkey(sc), true});
    timed_.push_back({now + delay + frames, amiga_rawkey(sc), false});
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
    axes(0, 0, 0, 0);
  }
  void release_all() {
    for (size_t sc = 0; sc < held_.size(); ++sc) key(SDL_Scancode(sc), false);
    release_buttons();
  }
  // After a savestate has been loaded: nothing is pressed as far as the game
  // knows; what still is has to be pressed again.
  void forget() {
    held_ = {}; pad_ = {}; count_ = {};
    fire_ = brakes_ = false;
    stick_ = {}; script_ = {};
    timed_.clear();
    joystick();
  }

private:
  // Two host controls may mean the same key.
  void press(int code, bool down) {
    int& n = count_[size_t(code & 0x7F)];
    if (down ? n++ == 0 : n > 0 && --n == 0) m_.key(uint8_t(code), down);
  }

  void joystick() {
    auto k = [this](SDL_Scancode sc) { return held_[size_t(sc)]; };
    auto b = [this](int button) { return pad_[size_t(button)]; };
    bool up = k(SDL_SCANCODE_UP) || stick_[0] || script_[0];
    bool down = k(SDL_SCANCODE_DOWN) || stick_[1] || script_[1];
    bool left = k(SDL_SCANCODE_LEFT) || stick_[2] || script_[2];
    bool right = k(SDL_SCANCODE_RIGHT) || stick_[3] || script_[3];
    // No joystick can do both.
    if (up && down) up = down = false;
    if (left && right) left = right = false;
    m_.joystick(up, down, left, right,
                k(SDL_SCANCODE_RCTRL) || b(SDL_GAMEPAD_BUTTON_SOUTH) || fire_ || script_[4],
                script_[5]);
  }

  struct Timed { uint64_t frame; int code; bool down; };
  amiga::Machine& m_;
  std::array<bool, SDL_SCANCODE_COUNT> held_{};
  std::array<bool, BUTTONS> pad_{};
  std::array<int, 128> count_{};
  std::array<bool, 4> stick_{};
  std::array<bool, 6> script_{};
  bool fire_ = false, brakes_ = false;
  std::vector<Timed> timed_;
};
