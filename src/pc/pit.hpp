// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// 8253 timer and the gate of the speaker at port 61h. Times are in its input
// ticks. From the port of JetFighter.
#pragma once

#include "state.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace pc {

class Pit {
public:
  static constexpr int64_t FREQUENCY = 1193182;

  explicit Pit(int sample_rate) : sample_rate_(uint32_t(sample_rate)) {}

  uint8_t in(uint16_t port);
  void out(uint16_t port, uint8_t v);
  void advance(int64_t ticks);
  // Ticks until channel 0 asks for an interrupt, or a second after a single one.
  int64_t until_irq() const { return channels_[0].terminal ? FREQUENCY : channels_[0].remaining; }
  bool take_irq() { const bool irq = irq_; irq_ = false; return irq; }

  // Of the speaker, one channel.
  std::vector<int16_t> audio;

  void serialize(State& s);

private:
  struct Channel {
    uint32_t reload = 65536, remaining = 65536;
    uint16_t write = 0, latched = 0;
    uint8_t access = 3, mode = 3;
    bool high_write = false, high_read = false, latch_valid = false, terminal = false;
    bool one_shot() const { return mode != 2 && mode != 3; }
    uint16_t count() const;
  };
  bool speaker_high() const;

  uint32_t sample_rate_;
  std::array<Channel, 3> channels_{};
  bool irq_ = false;
  uint8_t control_ = 0;
  uint32_t refresh_ = 0, audio_fraction_ = 0;
  int32_t audio_sum_ = 0, audio_ticks_ = 0;
};

}  // namespace pc
