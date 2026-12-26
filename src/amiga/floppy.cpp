// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "amiga/floppy.hpp"

#include <algorithm>
#include <cstring>

namespace amiga {

namespace {

constexpr uint32_t MFM_MASK = 0x55555555;
constexpr uint16_t SYNC = 0x4489;

}  // namespace

void Floppy::set_disks(std::vector<std::vector<uint8_t>> disks) {
  disks_ = std::move(disks);
  writes_.assign(disks_.size(), 0);
  current_ = 0;
  mfm_track_ = -1;
  changed_ = false;
}

void Floppy::insert(size_t index) {
  if (index >= disks_.size() || index == current_) return;
  current_ = index;
  mfm_track_ = -1;
  changed_ = true;
}

void Floppy::control(uint8_t prb) {
  uint8_t old = prb_;
  prb_ = prb;
  bool was_selected = selected_;
  selected_ = !(prb & 0x08);
  side_ = (prb & 0x04) ? 0 : 1;
  if (!selected_) return;
  if (!was_selected) motor_ = !(prb & 0x80);  // latched by the select edge
  if ((old & 1) && !(prb & 1)) {
    cylinder_ = std::clamp(cylinder_ + ((prb & 2) ? -1 : 1), 0, CYLINDERS - 1);
    changed_ = empty();
  }
}

uint8_t Floppy::status() const {
  uint8_t v = 0x3C;
  if (!selected_) return v;
  if (changed_ || empty()) v &= uint8_t(~0x04);
  if (cylinder_ == 0) v &= uint8_t(~0x10);
  if (motor_ && !empty()) v &= uint8_t(~0x20);
  return v;
}

// Standard AmigaDOS track: 11 sectors with odd/even split MFM longwords.
void Floppy::encode() {
  mfm_track_ = track();
  mfm_.clear();
  auto put_raw = [&](uint16_t w) { mfm_.push_back(w); };
  // Data bits are given in the 0x5555 positions; insert the clock bits.
  auto put = [&](uint32_t bits) {
    uint32_t prev = mfm_.empty() ? 0 : mfm_.back() & 1u;
    uint32_t left = (bits >> 1) | (prev << 31);
    uint32_t v = bits | (~(left | (bits << 1)) & 0xAAAAAAAAu);
    put_raw(uint16_t(v >> 16));
    put_raw(uint16_t(v));
  };
  const uint8_t* src = image().data() + size_t(mfm_track_) * SECTORS * SECTOR_SIZE;
  for (int s = 0; s < SECTORS; ++s, src += SECTOR_SIZE) {
    put(0);
    put_raw(SYNC);
    put_raw(SYNC);
    uint32_t info = 0xFF000000u | uint32_t(mfm_track_) << 16 | uint32_t(s) << 8 | uint32_t(SECTORS - s);
    uint32_t sum = 0;
    auto put_sum = [&](uint32_t v) { sum ^= v & MFM_MASK; put(v & MFM_MASK); };
    put_sum(info >> 1);
    put_sum(info);
    for (int i = 0; i < 8; ++i) put_sum(0);  // sector label
    put(0);
    put(sum);
    uint32_t odd[128], even[128];
    sum = 0;
    for (int i = 0; i < 128; ++i) {
      uint32_t v = uint32_t(src[i * 4]) << 24 | uint32_t(src[i * 4 + 1]) << 16 |
                   uint32_t(src[i * 4 + 2]) << 8 | src[i * 4 + 3];
      odd[i] = (v >> 1) & MFM_MASK;
      even[i] = v & MFM_MASK;
      sum ^= odd[i] ^ even[i];
    }
    put(0);
    put(sum);
    for (uint32_t v : odd) put(v);
    for (uint32_t v : even) put(v);
  }
  while (mfm_.size() < TRACK_WORDS) put(0);
}

uint16_t Floppy::read_word(bool& index) {
  index = false;
  if (empty()) return 0;
  if (mfm_track_ != track()) encode();
  uint16_t w = mfm_[pos_];
  if (++pos_ >= mfm_.size()) {
    pos_ = 0;
    index = true;
  }
  return w;
}

int Floppy::write_track(const std::vector<uint16_t>& raw) {
  int written = 0;
  auto lng = [&](size_t at) { return (uint32_t(raw[at]) << 16 | raw[at + 1]) & MFM_MASK; };
  constexpr size_t SECTOR_WORDS = 4 + 16 + 4 + 4 + 512;  // info, label, two sums, data
  // Software may write a track at any bit offset, so a sync mark is only
  // accepted word-aligned, as this drive's own stream always is.
  for (size_t i = 0; i + 1 + SECTOR_WORDS <= raw.size(); ++i) {
    if (raw[i] != SYNC || raw[i + 1] == SYNC) continue;
    size_t at = i + 1;
    uint32_t info = lng(at) << 1 | lng(at + 2);
    uint32_t sum = 0;
    for (size_t k = 0; k < 20; k += 2) sum ^= lng(at + k);
    int trk = int(info >> 16 & 0xFF), sec = int(info >> 8 & 0xFF);
    if ((info >> 24) != 0xFF || trk != track() || sec >= SECTORS) continue;
    if (sum != (lng(at + 20) << 1 | lng(at + 22))) continue;
    size_t data = at + 28;
    sum = 0;
    for (size_t k = 0; k < 512; k += 2) sum ^= lng(data + k);
    if (sum != (lng(at + 24) << 1 | lng(at + 26))) continue;
    uint8_t* dst = disks_[current_].data() + size_t(trk * SECTORS + sec) * SECTOR_SIZE;
    for (size_t k = 0; k < 128; ++k) {
      uint32_t v = lng(data + k * 2) << 1 | lng(data + 256 + k * 2);
      for (int b = 0; b < 4; ++b) dst[k * 4 + size_t(b)] = uint8_t(v >> (24 - 8 * b));
    }
    ++written;
  }
  if (written) mfm_track_ = -1;
  writes_[current_] += uint64_t(written);
  return written;
}

}  // namespace amiga
