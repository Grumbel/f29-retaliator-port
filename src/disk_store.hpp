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

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

// Number in "prefix<digits>extension", or 0 when the name is something else.
inline int numbered_name(const std::string& name, std::string_view prefix, std::string_view extension) {
  if (name.size() <= prefix.size() + extension.size() || !name.starts_with(prefix) || !name.ends_with(extension)) return 0;
  const char* const begin = name.data() + prefix.size();
  const char* const end = name.data() + name.size() - extension.size();
  int number = 0;
  const auto parsed = std::from_chars(begin, end, number);
  return parsed.ec == std::errc{} && parsed.ptr == end && number > 0 ? number : 0;
}

inline int state_file_number(const std::filesystem::path& path) {
  const std::string name = path.filename().string();
  if (const int n = numbered_name(name, "state-", ".sav")) return n;
  return numbered_name(name, "slot-", ".state");
}

// Savestates are <root>/savestates/state-NNN.sav, numbered upward from 001.
// The earlier menu wrote <root>/states/<disk>/slot-N.state; those stay listed.
struct StateFiles {
  std::filesystem::path directory;
  std::vector<std::filesystem::path> existing;
  std::filesystem::path next;
};

inline StateFiles find_state_files(const std::filesystem::path& root) {
  StateFiles out;
  if (root.empty()) return out;
  out.directory = root / "savestates";
  int highest = 0;
  auto collect = [&](const std::filesystem::path& dir, std::string_view prefix, std::string_view extension, bool counts) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
      std::error_code file_ec;
      if (!it->is_regular_file(file_ec)) continue;
      const int n = numbered_name(it->path().filename().string(), prefix, extension);
      if (!n) continue;
      out.existing.push_back(it->path());
      if (counts) highest = std::max(highest, n);
    }
  };
  collect(out.directory, "state-", ".sav", true);
  const std::filesystem::path legacy = root / "states";
  std::error_code ec;
  if (std::filesystem::is_directory(legacy, ec)) {
    for (std::filesystem::recursive_directory_iterator it(legacy, std::filesystem::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
      std::error_code file_ec;
      if (!it->is_regular_file(file_ec)) continue;
      if (!numbered_name(it->path().filename().string(), "slot-", ".state")) continue;
      out.existing.push_back(it->path());
    }
  }
  std::string number = std::to_string(highest + 1);
  if (number.size() < 3) number.insert(0, 3 - number.size(), '0');
  out.next = out.directory / ("state-" + number + ".sav");
  return out;
}

class DiskStore {
public:
  static constexpr size_t DISKS = 1;

  // What to do when there is no usable disk.
  static constexpr const char* HINT =
#ifdef __EMSCRIPTEN__
      "Choose an ADF image of F-29 Retaliator, or a ZIP file with one inside. "
#else
      "The game's disk is not included. Put an ADF image of F-29 Retaliator, or a ZIP file with one inside, "
      "in the folder f29rx is started from, or start f29rx with that file. "
#endif
      "The version named [cr SKR] is known to work.";

  // False with the reason, for the user to read, in `error`.
  bool open(const std::vector<std::string>& paths, const std::string& save_dir, bool save,
            std::vector<std::vector<uint8_t>>& disks, std::string& error) {
    std::vector<amiga::DiskImage> found;
    for (const std::string& path : paths)
      if (!amiga::read_disk_images(path, found, error)) {
        std::error_code ec;
        const std::filesystem::path full = std::filesystem::canonical(path, ec);  // "." says little
        error = (ec ? path : full.string()) + ": " + error + "\n\n" + HINT;
        return false;
      }
    disks.assign(DISKS, {});
    if (!choose(found, disks)) {
      error = std::string("Several disk images, but none is known to be the game's. Use a single one.\n\n") + HINT;
      return false;
    }
    const std::filesystem::path dir = save_dir.empty() ? user_dir("XDG_DATA_HOME", ".local/share") : std::filesystem::path(save_dir);
    if (dir.empty()) return true;
    root_ = dir;
    if (!save) return true;
    for (size_t i = 0; i < DISKS; ++i) {
      paths_[i] = dir / (name(i) + ".adf");
      if (!std::filesystem::exists(paths_[i])) continue;
      std::vector<amiga::DiskImage> saved;
      if (!amiga::read_disk_images(paths_[i].string(), saved, error)) {
        error = paths_[i].string() + ": " + error +
                "\n\nThis is the port's own copy of the disk, with the pilot's log. Without it, f29rx starts with the original.";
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
  // Empty when there is nowhere to put them.
  std::filesystem::path states_dir() const { return root_.empty() ? root_ : root_ / "savestates"; }
  std::vector<std::filesystem::path> state_files() const { return find_state_files(root_).existing; }
  std::filesystem::path new_state_path() const { return find_state_files(root_).next; }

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
      if (!pick[i]) return false;
      checksum_[i] = crc(*pick[i]);
      disks[i] = pick[i]->data;
      printf("f29rx: disk: %s\n", pick[i]->name.c_str());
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
    if (!out || ec) fprintf(stderr, "f29rx: cannot save the disk to %s\n", path.c_str());
  }

  std::array<std::filesystem::path, DISKS> paths_;
  std::filesystem::path root_;
  std::array<uint32_t, DISKS> checksum_{};  // of the original disks
  std::array<uint64_t, DISKS> seen_{}, saved_{};
  std::array<int, DISKS> idle_{};
};
