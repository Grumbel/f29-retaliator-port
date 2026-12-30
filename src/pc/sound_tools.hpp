// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// What the new sound effects are made of.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pc {

constexpr float TAU = 6.2831853f;

class Noise {
public:
  explicit Noise(uint32_t seed) : state_(seed * 2654435761u | 1) {}
  float operator()() {
    state_ ^= state_ << 13;
    state_ ^= state_ >> 17;
    state_ ^= state_ << 5;
    return float(int32_t(state_)) / 2147483648.f;
  }

private:
  uint32_t state_;
};

// State variable filter; its frequency may change with every sample.
class Filter {
public:
  explicit Filter(float rate) : rate_(rate) {}
  float low(float x, float hz, float q = .7f) { run(x, hz, q); return low_; }
  float high(float x, float hz, float q = .7f) { return x - run(x, hz, q) / q - low_; }
  float band(float x, float hz, float q) { return run(x, hz, q) / q; }  // 1 at `hz`

private:
  float run(float x, float hz, float q) {
    const float g = std::tan(TAU / 2 * std::min(hz, rate_ * .45f) / rate_);
    const float v1 = (a_ + g * (x - b_)) / (1 + g * (g + 1 / q));
    low_ = b_ + g * v1;
    a_ = 2 * v1 - a_;
    b_ = 2 * low_ - b_;
    return v1;
  }
  float rate_, a_ = 0, b_ = 0, low_ = 0;
};

// Keeps noise equally loud, about 1: deep noise goes up and down by itself.
class Leveler {
public:
  Leveler(float rate, float seconds) : step_(1 / (seconds * rate)) {}
  float operator()(float x) {
    power_ += (x * x - power_) * step_;
    return x / std::sqrt(power_ + 1e-6f);
  }

private:
  float step_, power_ = 0;
};

class Tone {
public:
  explicit Tone(float rate) : rate_(rate) {}
  float operator()(float hz) {
    phase_ += hz / rate_;
    phase_ -= std::floor(phase_);
    return std::sin(TAU * phase_);
  }

private:
  float rate_, phase_ = 0;
};

}  // namespace pc
