// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// What the pilot in the 3D cockpit feels: forces press them into the seat or lift
// them out of it, and the cockpit shakes. It only moves the eye, never the game.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

// What the game knows of the player's plane.
struct Flight {
  float g = 1;         // the load, as on the HUD
  float speed = 0;     // knots
  bool burner = false, stall = false, ground = false;
  bool damaged = false;  // about to break apart
};

// What has happened since the last picture.
struct Jolts {
  float shock = 0;  // 0 to 1: a hit, a near explosion, touchdown, a missile leaving
  bool cannon = false;
  void add(float strength) { shock = std::max(shock, strength); }
};

class Motion {
public:
  // Of the head against the seat. Metres to the left, up and ahead; radians
  // nodding up, turning right, rolling clockwise.
  struct Pose {
    std::array<double, 3> pos{};
    double pitch = 0, yaw = 0, roll = 0;
  };

  void forget() { *this = {}; }

  // `time` in seconds, of the picture. `roll` is the stick, -1 to 1 to the right.
  // While the game waits, `flying` is false and everything calms down.
  void update(const Flight& f, Jolts jolts, double roll, double time, bool flying) {
    double seconds = time - time_;
    time_ = time;
    if (!started_ || seconds < 0 || seconds > .5) {  // another flight, or a savestate
      *this = {};
      time_ = time;
      started_ = true;
      speed_ = f.speed;
      damaged_ = f.damaged;
      to_ = targets(f, roll, 0);
      for (size_t i = 0; i < AXES; ++i) at_[i] = to_[i];
      return;
    }
    if (flying) {
      if (f.damaged && !damaged_) jolts.add(1);
      damaged_ = f.damaged;
      // A shock also throws the head forward and down, from where the springs return
      // it. Several at once do not add up.
      if (const double kick = std::min(1., double(jolts.shock)) - trauma_; kick > 0) {
        speed_of_[DOWN] += .35 * kick;
        speed_of_[BACK] -= .25 * kick;
        trauma_ += kick;
      }
      if (jolts.cannon) cannon_ = .15;
    }
    for (double left = seconds; left > 1e-9;) {
      const double dt = std::min(left, 1 / 240.);
      left -= dt;
      step(f, roll, flying, dt);
    }
  }

  // `strength` 1 is normal.
  Pose pose(double strength = 1) const {
    Pose p;
    const double s = shake_ * strength;
    p.pos = {strength * at_[SIDE] + .006 * s * noise(0, 19), -strength * at_[DOWN] + .010 * s * noise(1, 23),
             -strength * at_[BACK] + .004 * s * noise(2, 17)};
    p.pitch = -strength * at_[DOWN] * .5 + .011 * s * noise(3, 21);
    p.yaw = .007 * s * noise(4, 15);
    p.roll = strength * at_[SIDE] * .8 + .012 * s * noise(5, 13);
    return p;
  }
  double shaking() const { return shake_; }

private:
  enum { DOWN, BACK, SIDE, AXES };
  using Axes = std::array<double, AXES>;

  // Where the head comes to rest, in metres. `ahead` is the acceleration in g.
  static Axes targets(const Flight& f, double roll, double ahead) {
    return {.055 * std::tanh((double(f.g) - 1) / 2), .05 * std::tanh(ahead / 3), .02 * std::clamp(roll, -1., 1.)};
  }

  void step(const Flight& f, double roll, bool flying, double dt) {
    // The speed changes in steps, so it is compared with a slower copy of itself.
    constexpr double SLOW = .4, KNOTS_PER_SECOND = .0525;  // the latter in g
    const double ahead = flying ? (double(f.speed) - speed_) / SLOW * KNOTS_PER_SECOND : 0;
    speed_ += (double(f.speed) - speed_) * std::min(1., dt / SLOW);
    if (flying) to_ = targets(f, roll, ahead);

    constexpr double STIFF = 9, DAMPING = .65;  // rad/s; the head swings back a little
    for (size_t i = 0; i < AXES; ++i) {
      speed_of_[i] += (STIFF * STIFF * (to_[i] - at_[i]) - 2 * DAMPING * STIFF * speed_of_[i]) * dt;
      at_[i] += speed_of_[i] * dt;
    }

    cannon_ -= dt;
    trauma_ = std::max(0., trauma_ - 1.1 * dt);
    double shake = 0;
    if (flying) {
      if (f.burner) shake += .20;
      if (f.stall) shake += .35;
      if (f.damaged) shake += .45;
      if (cannon_ > 0) shake += .45;
      if (f.ground) shake += .30 * std::clamp(double(f.speed) / 200, 0., 1.);
      shake += .20 * std::clamp((std::abs(double(f.g) - 1) - 1) / 2, 0., 1.);  // buffeting in hard turns
    }
    steady_ += (shake - steady_) * std::min(1., dt / .08);
    shake_ = std::min(1., steady_ + trauma_ * trauma_);
    clock_ += dt;
  }

  // Smooth and irregular, -1 to 1, with the most at about `hz`.
  double noise(int axis, double hz) const {
    const double t = clock_ * 6.283185307 * hz, a = axis * 2.4;
    return (std::sin(t + a) + .7 * std::sin(t * .618 + 2 * a) + .5 * std::sin(t * 1.37 + 3 * a)) / 2.2;
  }

  bool started_ = false, damaged_ = false;
  double time_ = 0, clock_ = 0, speed_ = 0;
  double trauma_ = 0, steady_ = 0, shake_ = 0, cannon_ = 0;
  Axes to_{}, at_{}, speed_of_{};
};
