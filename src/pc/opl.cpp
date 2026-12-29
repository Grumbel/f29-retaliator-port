// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "pc/opl.hpp"

#include "opl3.h"

#include <algorithm>

namespace pc {

Opl::Opl(int sample_rate) : sample_rate_(sample_rate), chip_(std::make_unique<opl3_chip>()) { reset(); }
Opl::~Opl() = default;

void Opl::reset() { OPL3_Reset(chip_.get(), uint32_t(sample_rate_)); }

bool Opl::expired(unsigned timer, double now_us) const {
  const int period = (256 - registers_[2 + timer]) * (timer ? 320 : 80);
  return (control_ >> timer & 1) && !(control_ & 0x40 >> timer) && now_us - started_[timer] >= period;
}

uint8_t Opl::in(uint16_t port, double now_us) const {
  if (port & 1) return 0xFF;
  const bool a = expired(0, now_us), b = expired(1, now_us);
  return uint8_t(6 | (a ? 0x40 : 0) | (b ? 0x20 : 0) | (a || b ? 0x80 : 0));
}

void Opl::out(uint16_t port, uint8_t v, double now_us) {
  if (!(port & 1)) { address_ = v; return; }
  if (address_ == 4) {
    if (v & 0x80) {
      started_ = {now_us, now_us};  // the other bits are ignored
    } else {
      for (unsigned i = 0; i < 2; ++i) if ((v >> i & 1) && !(control_ >> i & 1)) started_[i] = now_us;
      control_ = v;
    }
  }
  registers_[address_] = v;
  used_ = used_ || address_ >= 0x20;
  OPL3_WriteRegBuffered(chip_.get(), address_, v);
}

void Opl::mix(std::vector<int16_t>& audio, size_t frames) {
  const size_t old = audio.size();
  audio.resize(old + 2 * frames);
  if (!used_ || !frames) return;
  OPL3_GenerateStream(chip_.get(), &audio[old], uint32_t(frames));
}

// The chip itself is not kept, but notes that are held start again.
void Opl::serialize(State& s) {
  s(registers_, address_, control_, used_, started_);
  if (!s.reading()) return;
  reset();
  for (unsigned r = 0; r < 256; ++r)
    if (r != 4) OPL3_WriteReg(chip_.get(), uint16_t(r), registers_[r]);
}

}  // namespace pc
