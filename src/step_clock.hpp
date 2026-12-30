// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// When to show the steps of the game, for smooth motion. A step may move the world
// by more or less than the time it took to arrive: the DOS version counts whole
// ticks of its clock, one or two for each picture. So steps are placed on a line
// of time by the length they have in the game, which follows the time of their
// arrival only slowly, and are shown a little later. Times are in frames.
#pragma once

#include <cmath>

class StepClock {
public:
  void stop() { running_ = false; }

  // A step of this length has arrived; 0 if all are the same. False if it does not
  // go on from the last one.
  bool add(double now, double length) {
    const double since = now - arrived_;
    running_ = running_ && since < PAUSE;
    if (running_) average_ = second_ ? since : average_ + (since - average_) / 4;
    second_ = !running_;
    arrived_ = now;
    if (length <= 0) length = average_;
    const bool follows = running_ && std::abs(now - (time_ + length)) < LOST;
    if (follows) {
      // The last step had to be enough until now.
      const double needed = now - time_;
      delay_ = needed > delay_ ? needed : delay_ + (needed - delay_) / 1024;
      time_ += length;
      time_ += (now - time_) / 16;
      even_ += average_;
      even_ += (now - even_) / 16;
    } else {
      time_ = even_ = now;
      delay_ = length;
    }
    running_ = true;
    return follows;
  }

  double time() const { return time_; }  // of the last step
  // How many steps later that is than if all had the same length.
  double ahead() const { return (time_ - even_) / average_; }
  double shown(double now) const { return now - delay_; }

private:
  static constexpr double LOST = 8, PAUSE = 25;
  bool running_ = false, second_ = false;
  double time_ = 0, even_ = 0, delay_ = 0, arrived_ = 0, average_ = 4;
};
