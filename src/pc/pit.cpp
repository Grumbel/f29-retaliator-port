// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "pc/pit.hpp"

namespace pc {

uint16_t Pit::Channel::count() const {
  if (mode != 3) return uint16_t(remaining);
  // Counts down by two, twice per period.
  const uint32_t half = (reload + 1) / 2;
  return uint16_t((remaining > half ? remaining - half : remaining) * 2);
}

bool Pit::speaker_high() const {
  const Channel& c = channels_[2];
  if (!(control_ & 1)) return true;
  if (c.mode == 3) return c.remaining > c.reload / 2;
  if (c.mode == 2) return c.remaining != 1;
  return c.terminal;
}

void Pit::advance(int64_t ticks) {
  refresh_ += uint32_t(ticks);
  // The level is averaged over each sample, which keeps effects made of pulses.
  constexpr int LOUD = 3000;
  Channel& speaker = channels_[2];
  // The game does not switch the speaker off but leaves it at 149 kHz. What no sample
  // can hold would come back as a beep, so such a tone is silent.
  const bool too_high = (control_ & 1) && speaker.mode == 3 && !speaker.terminal &&
                        speaker.reload * uint64_t(sample_rate_) < 2 * uint64_t(FREQUENCY);
  for (int64_t i = 0; i < ticks; ++i) {
    if ((control_ & 2) && !too_high) audio_sum_ += speaker_high() ? LOUD : -LOUD;
    ++audio_ticks_;
    if (control_ & 1) {
      if (speaker.remaining > 1) --speaker.remaining;
      else if (speaker.one_shot()) speaker.terminal = true;
      else speaker.remaining = speaker.reload;
    }
    audio_fraction_ += sample_rate_;
    if (audio_fraction_ >= uint32_t(FREQUENCY)) {
      audio_fraction_ -= uint32_t(FREQUENCY);
      audio.push_back(int16_t(audio_sum_ / audio_ticks_));
      audio_sum_ = audio_ticks_ = 0;
    }
  }
  for (size_t i = 0; i < 2; ++i) {
    Channel& c = channels_[i];
    if (ticks < c.remaining) { c.remaining -= uint32_t(ticks); continue; }
    const int64_t over = ticks - c.remaining;
    if (i == 0 && !c.terminal) irq_ = true;
    if (c.one_shot()) {
      c.terminal = true;
      c.remaining = uint32_t(65536 - over % 65536);
    } else {
      c.remaining = uint32_t(c.reload - over % c.reload);
    }
  }
}

void Pit::out(uint16_t port, uint8_t v) {
  if (port == 0x61) {
    if (!(control_ & 1) && (v & 1)) channels_[2].remaining = channels_[2].reload;
    control_ = v & 15;
    return;
  }
  if (port == 0x43) {
    if (v >> 6 == 3) return;  // the 8253 cannot read back
    Channel& c = channels_[v >> 6];
    const uint8_t access = v >> 4 & 3;
    if (!access) {
      if (!c.latch_valid) c.latched = c.count();
      c.latch_valid = true;
      return;
    }
    c.access = access;
    c.mode = v >> 1 & 7;
    if (c.mode >= 6) c.mode = uint8_t(c.mode - 4);
    c.high_write = c.high_read = c.latch_valid = false;
    c.terminal = true;  // starts when the count is written
    return;
  }
  Channel& c = channels_[port & 3];
  if (c.access == 1) c.write = v;
  else if (c.access == 2) c.write = uint16_t(v << 8);
  else if (!c.high_write) { c.write = v; c.high_write = true; return; }
  else { c.write = uint16_t(c.write | v << 8); c.high_write = false; }
  const bool running = !c.terminal && !c.one_shot();
  c.reload = c.write ? c.write : 65536;
  if (c.reload == 1 && !c.one_shot()) c.reload = 2;
  // A periodic counter first goes on to the end of its period.
  if (!running || c.remaining > c.reload) c.remaining = c.reload;
  c.terminal = false;
}

uint8_t Pit::in(uint16_t port) {
  if (port == 0x61) return uint8_t(control_ | (refresh_ / 18 & 1) << 4 | (speaker_high() ? 0x20 : 0));
  if (port == 0x43) return 0xFF;
  Channel& c = channels_[port & 3];
  const uint16_t v = c.latch_valid ? c.latched : c.count();
  const bool high = c.access == 2 || (c.access == 3 && c.high_read);
  if (c.access == 3) c.high_read = !c.high_read;
  if (c.access != 3 || high) c.latch_valid = false;
  return uint8_t(high ? v >> 8 : v);
}

void Pit::serialize(State& s) {
  for (Channel& c : channels_) {
    s(c.reload, c.remaining, c.write, c.latched, c.access, c.mode, c.high_write, c.high_read, c.latch_valid, c.terminal);
    if (!c.reload || c.reload > 65536) s.fail();
  }
  s(irq_, control_, refresh_, audio_fraction_, audio_sum_, audio_ticks_);
}

}  // namespace pc
