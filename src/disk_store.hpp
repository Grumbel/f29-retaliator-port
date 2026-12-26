// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Finds the disk among the files given, and keeps what belongs to them.
// The original images are never modified: a disk the game has written to is
// saved as a copy, named after the original's checksum.
#pragma once

#include "amiga/disk_image.hpp"
#include "amiga/floppy.hpp"
#include "settings.hpp"

#include <zlib.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

class DiskStore {
public:
  static constexpr size_t DISKS = 1;

  bool open(const std::vector<std::string>& paths, const std::string& save_dir, bool save,
            std::vector<std::vector<uint8_t>>& disks) {
    std::vector<amiga::DiskImage> found;
    std::string error;
    for (const std::string& path : paths)
      if (!amiga::read_disk_images(path, found, error)) {
        fprintf(stderr, "f29-retaliator: %s: %s\n", path.c_str(), error.c_str());
        return false;
      }
    disks.assign(DISKS, {});
    if (!choose(found, disks)) return false;
    const std::filesystem::path dir = save_dir.empty() ? user_dir("XDG_DATA_HOME", ".local/share") : std::filesystem::path(save_dir);
    if (dir.empty()) return true;
    states_ = dir / "states" / name(0);
    if (!save) return true;
    for (size_t i = 0; i < DISKS; ++i) {
      paths_[i] = dir / (name(i) + ".adf");
      if (!std::filesystem::exists(paths_[i])) continue;
      std::vector<amiga::DiskImage> saved;
      if (!amiga::read_disk_images(paths_[i].string(), saved, error)) {
        fprintf(stderr, "f29-retaliator: %s: %s\n", paths_[i].c_str(), error.c_str());
        return false;
      }
      disks[i] = std::move(saved[0].data);
    }
    return true;
  }

  // Called every frame; writes a disk once it has been idle for a second.
  void update(const amiga::Floppy& floppy, bool now = false) {
    for (size_t i = 0; i < DISKS; ++i) {
      if (floppy.writes(i) != seen_[i]) { seen_[i] = floppy.writes(i); idle_[i] = 0; }
      if (paths_[i].empty() || seen_[i] == saved_[i] || (!now && ++idle_[i] < 50)) continue;
      saved_[i] = seen_[i];
      write(paths_[i], floppy.image(i));
    }
  }

  uint32_t checksum() const { return checksum_[0]; }
  std::filesystem::path state(int slot) const {
    return states_.empty() ? states_ : states_ / ("slot-" + std::to_string(slot) + ".state");
  }

private:
  // Dumps that are known to work together, the preferred ones first.
  struct Known { uint32_t crc; size_t disk; };
  static constexpr Known KNOWN[] = {
      {0x91e9e134, 0},  // [cr SKR]
  };

  bool choose(std::vector<amiga::DiskImage>& found, std::vector<std::vector<uint8_t>>& disks) {
    std::array<amiga::DiskImage*, DISKS> pick{};
    for (const Known& k : KNOWN)
      for (amiga::DiskImage& d : found)
        if (!pick[k.disk] && crc(d) == k.crc) pick[k.disk] = &d;
    if (found.size() == DISKS)  // an unknown one: try it
      for (size_t i = 0; i < DISKS; ++i) if (!pick[i]) pick[i] = &found[i];
    for (size_t i = 0; i < DISKS; ++i) {
      if (!pick[i]) {
        fprintf(stderr, "f29-retaliator: none of these is known to be the game's disk; give a single one\n");
        return false;
      }
      checksum_[i] = crc(*pick[i]);
      disks[i] = pick[i]->data;
      printf("f29-retaliator: disk: %s\n", pick[i]->name.c_str());
    }
    return true;
  }

  static uint32_t crc(const amiga::DiskImage& d) { return uint32_t(crc32(0, d.data.data(), uInt(d.data.size()))); }
  std::string name(size_t i) const {
    char text[32];
    snprintf(text, sizeof text, "disk%zu-%08x", i + 1, checksum_[i]);
    return text;
  }

  static void write(const std::filesystem::path& path, const std::vector<uint8_t>& image) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    std::ofstream out(tmp, std::ios::binary);
    out.write(reinterpret_cast<const char*>(image.data()), std::streamsize(image.size()));
    out.close();
    if (out) std::filesystem::rename(tmp, path, ec);
    if (!out || ec) fprintf(stderr, "f29-retaliator: cannot save the disk to %s\n", path.c_str());
  }

  std::array<std::filesystem::path, DISKS> paths_;
  std::filesystem::path states_;
  std::array<uint32_t, DISKS> checksum_{};  // of the original disks
  std::array<uint64_t, DISKS> seen_{}, saved_{};
  std::array<int, DISKS> idle_{};
};
