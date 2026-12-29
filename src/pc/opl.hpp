// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// AdLib card: an OPL2, played by Nuked-OPL3, and its timers.
#pragma once

#include "state.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

struct _opl3_chip;

namespace pc {

class Opl {
public:
  explicit Opl(int sample_rate);
  ~Opl();

  uint8_t in(uint16_t port, double now_us) const;
  void out(uint16_t port, uint8_t v, double now_us);
  // Adds `frames` stereo samples.
  void mix(std::vector<int16_t>& audio, size_t frames);
  void serialize(State& s);

private:
  bool expired(unsigned timer, double now_us) const;
  void reset();

  int sample_rate_;
  std::unique_ptr<_opl3_chip> chip_;
  std::vector<int16_t> block_;
  std::array<uint8_t, 256> registers_{};
  uint8_t address_ = 0, control_ = 0;
  bool used_ = false;
  std::array<double, 2> started_{};
};

}  // namespace pc
