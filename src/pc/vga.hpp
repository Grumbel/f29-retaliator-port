// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The part of a VGA that 320x200 pictures with 16 or 256 colours need: planes,
// latches, write modes and palette. From the port of JetFighter.
#pragma once

#include "state.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace pc {

class Vga {
public:
  using Plane = std::array<uint8_t, 65536>;

  void set_mode(uint8_t mode, bool clear);
  uint8_t mode() const { return mode_; }

  uint8_t in(uint16_t port);  // but the status register, which needs the time
  void out(uint16_t port, uint8_t v);
  void status_read() { attr_data_ = false; }

  // The window at A0000.
  uint8_t read(uint32_t at);
  void write(uint32_t at, uint8_t v);

  // At vertical retrace: the start address counts for the next picture.
  void retrace() { shown_ = start(); }
  uint16_t start() const { return uint16_t(crtc_[0x0C] << 8 | crtc_[0x0D]); }
  uint16_t shown() const { return shown_; }
  // 640x200 XRGB pixels.
  void draw(std::vector<uint32_t>& out) const;
  const std::array<Plane, 4>& planes() const { return planes_; }
  std::array<uint32_t, 16> palette() const;
  int bytes_per_line() const { return crtc_[0x13] * 2; }
  // The pixels that a write would change, as bits.
  uint8_t written_bits(uint8_t v) const;

  void serialize(State& s);

private:
  bool chained() const { return seq_[4] & 8; }
  uint32_t rgb(unsigned index) const;
  unsigned dac_index(unsigned color) const;

  uint8_t mode_ = 3;
  std::array<Plane, 4> planes_{};
  std::array<uint8_t, 4> latch_{};
  std::array<uint8_t, 8> seq_{};
  std::array<uint8_t, 16> gc_{};
  std::array<uint8_t, 32> crtc_{}, attr_{};
  std::array<std::array<uint8_t, 3>, 256> dac_{};
  uint8_t seq_index_ = 0, gc_index_ = 0, crtc_index_ = 0, attr_index_ = 0;
  uint8_t dac_read_ = 0, dac_write_ = 0, dac_component_ = 0, dac_mask_ = 255, misc_ = 0x63;
  bool attr_data_ = false;
  uint16_t shown_ = 0;
};

}  // namespace pc
