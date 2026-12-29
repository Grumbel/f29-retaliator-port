// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "pc/vga.hpp"

#include "computer.hpp"

namespace pc {

void Vga::set_mode(uint8_t mode, bool clear) {
  mode_ = mode;
  if (clear) for (Plane& p : planes_) p.fill(0);
  seq_.fill(0);
  gc_.fill(0);
  crtc_.fill(0);
  attr_.fill(0);
  latch_.fill(0);
  const bool bytes = mode == 0x13;
  seq_[2] = 15;
  seq_[4] = bytes ? 0x0E : 6;
  gc_[5] = bytes ? 0x40 : 0;
  gc_[6] = 5;
  gc_[7] = 15;
  gc_[8] = 255;
  crtc_[0x13] = bytes ? 40 : 20;
  crtc_[0x18] = 255;
  attr_[0x12] = 15;
  attr_data_ = false;
  dac_mask_ = 255;
  shown_ = 0;
  // The 16 colours of the CGA, with bit 4 for the bright ones.
  for (unsigned i = 0; i < 256; ++i) {
    const unsigned bright = i & 16 ? 21 : 0;
    dac_[i] = {uint8_t((i & 4 ? 42 : 0) + bright), uint8_t((i & 2 ? 42 : 0) + bright), uint8_t((i & 1 ? 42 : 0) + bright)};
    if ((i & 0x17) == 6) dac_[i][1] = 21;  // brown
  }
  for (unsigned i = 0; i < 16; ++i) attr_[i] = uint8_t(bytes ? i : (i & 7) | (i & 8 ? 16 : 0));
}

uint8_t Vga::in(uint16_t port) {
  switch (port) {
    case 0x3C0: return attr_index_;
    case 0x3C1: return attr_[attr_index_ & 31];
    case 0x3C4: return seq_index_;
    case 0x3C5: return seq_[seq_index_ & 7];
    case 0x3C6: return dac_mask_;
    case 0x3C7: return 3;
    case 0x3C8: return dac_write_;
    case 0x3C9: {
      const uint8_t v = dac_[dac_read_][dac_component_];
      if (++dac_component_ == 3) { dac_component_ = 0; ++dac_read_; }
      return v;
    }
    case 0x3CC: return misc_;
    case 0x3CE: return gc_index_;
    case 0x3CF: return gc_[gc_index_ & 15];
    case 0x3D4: return crtc_index_;
    case 0x3D5: return crtc_[crtc_index_ & 31];
    default: return 0xFF;
  }
}

void Vga::out(uint16_t port, uint8_t v) {
  switch (port) {
    case 0x3C0:
      if (attr_data_) attr_[attr_index_ & 31] = v;
      else attr_index_ = v & 63;
      attr_data_ = !attr_data_;
      break;
    case 0x3C2: misc_ = v; break;
    case 0x3C4: seq_index_ = v; break;
    case 0x3C5: seq_[seq_index_ & 7] = v; break;
    case 0x3C6: dac_mask_ = v; break;
    case 0x3C7: dac_read_ = v; dac_component_ = 0; break;
    case 0x3C8: dac_write_ = v; dac_component_ = 0; break;
    case 0x3C9:
      dac_[dac_write_][dac_component_] = v & 63;
      if (++dac_component_ == 3) { dac_component_ = 0; ++dac_write_; }
      break;
    case 0x3CE: gc_index_ = v; break;
    case 0x3CF: gc_[gc_index_ & 15] = v; break;
    case 0x3D4: crtc_index_ = v; break;
    case 0x3D5: crtc_[crtc_index_ & 31] = v; break;
  }
}

uint8_t Vga::read(uint32_t at) {
  if (chained()) return planes_[at & 3][at >> 2];
  for (size_t p = 0; p < 4; ++p) latch_[p] = planes_[p][at];
  if (!(gc_[5] & 8)) return latch_[gc_[4] & 3];
  uint8_t same = 255;
  for (unsigned p = 0; p < 4; ++p)
    if (gc_[7] >> p & 1) same &= uint8_t(latch_[p] ^ (gc_[2] >> p & 1 ? 0 : 255));
  return same;
}

uint8_t Vga::written_bits(uint8_t v) const {
  if (chained() || !(seq_[2] & 15)) return 0;
  switch (gc_[5] & 3) {
    case 1: return 0xFF;
    case 3: {
      const unsigned rotate = gc_[3] & 7;
      return uint8_t(gc_[8] & uint8_t(v >> rotate | v << (8 - rotate)));
    }
    default: return gc_[8];
  }
}

void Vga::write(uint32_t at, uint8_t v) {
  if (chained()) {
    if (seq_[2] >> (at & 3) & 1) planes_[at & 3][at >> 2] = v;
    return;
  }
  const unsigned mode = gc_[5] & 3, rotate = gc_[3] & 7;
  const uint8_t rotated = uint8_t(v >> rotate | v << (8 - rotate));
  const uint8_t mask = mode == 3 ? gc_[8] & rotated : gc_[8];
  for (unsigned p = 0; p < 4; ++p) {
    if (!(seq_[2] >> p & 1)) continue;
    uint8_t& target = planes_[p][at];
    if (mode == 1) { target = latch_[p]; continue; }
    const uint8_t set = gc_[0] >> p & 1 ? 255 : 0;
    uint8_t source = mode == 2 ? (v >> p & 1 ? 255 : 0) : mode == 3 || (gc_[1] >> p & 1) ? set : rotated;
    switch (gc_[3] >> 3 & 3) {
      case 1: source &= latch_[p]; break;
      case 2: source |= latch_[p]; break;
      case 3: source ^= latch_[p]; break;
    }
    target = uint8_t((source & mask) | (latch_[p] & ~mask));
  }
}

uint32_t Vga::rgb(unsigned index) const {
  const auto& c = dac_[index & dac_mask_];
  auto expand = [](uint32_t v) { return v << 2 | v >> 4; };
  return expand(c[0]) << 16 | expand(c[1]) << 8 | expand(c[2]);
}

unsigned Vga::dac_index(unsigned color) const {
  unsigned index = attr_[color & 15] & 63;
  if (attr_[0x10] & 0x80) index = (index & 15) | (attr_[0x14] & 3u) << 4;
  return index | (attr_[0x14] & 12u) << 4;
}

std::array<uint32_t, 16> Vga::palette() const {
  std::array<uint32_t, 16> c;
  for (unsigned i = 0; i < 16; ++i) c[i] = rgb(dac_index(i));
  return c;
}

void Vga::draw(std::vector<uint32_t>& out) const {
  if (mode_ != 0x0D && mode_ != 0x13) {
    std::fill(out.begin(), out.end(), 0);
    return;
  }
  const std::array<uint32_t, 16> colours = palette();
  const unsigned pan = mode_ == 0x13 ? attr_[0x13] >> 1 & 3 : attr_[0x13] & 7;
  for (unsigned y = 0; y < unsigned(FB_H); ++y) {
    const unsigned row = shown_ + y * unsigned(bytes_per_line());
    uint32_t* to = &out[y * unsigned(FB_W)];
    for (unsigned i = 0; i < 320; ++i, to += 2) {
      const unsigned x = i + pan;
      if (mode_ == 0x13) {
        to[0] = to[1] = rgb(planes_[x & 3][(row + x / 4) & 0xFFFF]);
        continue;
      }
      const unsigned at = (row + x / 8) & 0xFFFF, shift = 7 - (x & 7);
      unsigned c = 0;
      for (unsigned p = 0; p < 4; ++p) c |= (planes_[p][at] >> shift & 1u) << p;
      to[0] = to[1] = colours[c & attr_[0x12] & 15];
    }
  }
}

void Vga::serialize(State& s) {
  s(mode_);
  for (Plane& p : planes_) s.bytes(p.data(), p.size());
  s(latch_, seq_, gc_, crtc_, attr_, dac_);
  s(seq_index_, gc_index_, crtc_index_, attr_index_);
  s(dac_read_, dac_write_, dac_component_, dac_mask_, misc_, attr_data_, shown_);
  if (dac_component_ > 2) s.fail();
}

}  // namespace pc
