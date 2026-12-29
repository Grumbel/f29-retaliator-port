// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// A 3.5" DD drive (DF0:) and the disks for it: head position, motor and the raw
// MFM bit stream that the game's trackloader reads through disk DMA.
#pragma once

#include "state.hpp"

#include <cstdint>
#include <vector>

namespace amiga {

using state::State;

constexpr size_t ADF_SIZE = 901120;

class Floppy {
public:
  static constexpr int CYLINDERS = 80, SECTORS = 11, SECTOR_SIZE = 512;
  static constexpr int TRACK_WORDS = 6334;  // 300 rpm at 14 clocks of 7.09 MHz per bit cell; the game relies on the gap

  // The first one is in the drive.
  void set_disks(std::vector<std::vector<uint8_t>> disks);
  // Swaps the disk; the drive reports the change until the head is stepped.
  void insert(size_t index);
  size_t current() const { return current_; }
  size_t count() const { return disks_.size(); }
  const std::vector<uint8_t>& image() const { return disks_[current_]; }
  const std::vector<uint8_t>& image(size_t index) const { return disks_[index]; }
  // Sectors written to a disk so far.
  uint64_t writes(size_t index) const { return writes_[index]; }

  // CIA-B port B outputs (active low motor, select, side, dir, step).
  void control(uint8_t prb);
  // CIA-A port A inputs /CHNG /WPRO /TK0 /RDY (bits 2..5).
  uint8_t status() const;

  bool spinning() const { return motor_; }
  // Next word passing under the head; `index` is set at the index hole.
  uint16_t read_word(bool& index);
  // Store the sectors contained in raw MFM data written at the current track.
  // Returns the number of sectors written.
  int write_track(const std::vector<uint16_t>& raw);

  // Mechanics and which disk is inserted, not what is on it.
  void serialize(State& state);

  int track() const { return cylinder_ * 2 + side_; }

private:
  void encode();

  bool empty() const { return disks_.empty(); }

  std::vector<std::vector<uint8_t>> disks_;
  std::vector<uint64_t> writes_;
  size_t current_ = 0;
  std::vector<uint16_t> mfm_;
  int mfm_track_ = -1;
  int cylinder_ = 0, side_ = 0;
  size_t pos_ = 0;
  bool motor_ = false, selected_ = false, changed_ = false;
  uint8_t prb_ = 0xFF;
};

}  // namespace amiga
