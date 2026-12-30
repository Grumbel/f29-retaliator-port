// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Finds the game among the files given, and keeps what belongs to it.
// The original files are never modified: a disk the Amiga version has written to
// is saved as a copy, and so is the pilot's log of the DOS version. They are
// named after the checksum of the original.
#pragma once

#include "computer.hpp"
#include "media.hpp"
#include "pc/machine.hpp"
#include "settings.hpp"

#include <zlib.h>

#include <algorithm>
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

// Earlier the pilots' logs and the savestates were in the directory for data,
// `from`. Moves them to `to`, but replaces nothing there.
inline void move_saved_files(const std::filesystem::path& from, const std::filesystem::path& to) {
  namespace fs = std::filesystem;
  std::error_code ec;
  if (from.empty() || to.empty() || from == to || !fs::is_directory(from, ec)) return;
  std::vector<fs::path> names;
  for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = it->path().filename().string();
    if (name == "savestates" || name == "states" || (name.starts_with("disk1-") && name.ends_with(".adf")) ||
        (name.starts_with("dos-") && name.ends_with(".log")))
      names.push_back(it->path().filename());
  }
  for (const fs::path& name : names) {
    const fs::path source = from / name, target = to / name;
    if (fs::exists(target, ec)) continue;
    fs::create_directories(to, ec);
    fs::rename(source, target, ec);
    if (ec) {  // perhaps another file system; the original goes only when the copy is complete
      fs::path copy = target;
      copy += ".tmp";
      std::error_code ignored;
      fs::remove_all(copy, ignored);
      fs::copy(source, copy, fs::copy_options::recursive, ec);
      if (!ec) fs::rename(copy, target, ec);
      if (!ec) fs::remove_all(source, ignored);
      else fs::remove_all(copy, ignored);
    }
    if (ec) fprintf(stderr, "f29rx: cannot move %s to %s: %s\n", source.string().c_str(), to.string().c_str(), ec.message().c_str());
    else printf("f29rx: moved %s to %s\n", source.string().c_str(), to.string().c_str());
  }
}

class DiskStore {
public:
  static constexpr size_t DISKS = 1;  // of the Amiga version

  // What to do when there is no usable disk.
  static constexpr const char* HINT =
#ifdef __EMSCRIPTEN__
      "Choose an ADF image of the Amiga version of F-29 Retaliator, or a ZIP file with one or with the DOS version inside. "
#else
      "The game is not included. Put an ADF image of the Amiga version of F-29 Retaliator, the directory of the DOS "
      "version, or a ZIP file with one of them, in the folder f29rx is started from, or start f29rx with it. "
#endif
      "Of the Amiga versions, [cr SKR] is known to work. The DOS version has the files RETAL.00 and RETAL.01.";

  enum class Which { Any, Amiga, Pc };

  // False with the reason, for the user to read, in `error`.
  bool open(const std::vector<std::string>& paths, Which which, const std::string& save_dir, bool save,
            media::Game& game, std::string& error) {
    std::vector<media::Game> found;
    for (const std::string& path : paths)
      if (!media::find_games(path, found, error)) {
        std::error_code ec;
        const std::filesystem::path full = std::filesystem::canonical(path, ec);  // "." says little
        error = (ec ? path : full.string()) + ": " + error + "\n\n" + HINT;
        return false;
      }
    if (which != Which::Any) {
      const Platform platform = which == Which::Pc ? Platform::Pc : Platform::Amiga;
      std::erase_if(found, [&](const media::Game& g) { return g.platform != platform; });
      if (found.empty()) {
        error = std::string("There is no ") + (which == Which::Pc ? "DOS" : "Amiga") + " version of the game here.\n\n" + HINT;
        return false;
      }
    }
    const media::Game* pick = choose(found);
    if (!pick) {
      error = std::string("Several disk images, but none is known to be the game's. Use a single one.\n\n") + HINT;
      return false;
    }
    game = *pick;
    checksum_ = checksum_of(game);
    sounds_ = data_dir(save_dir);
    if (!sounds_.empty()) sounds_ /= "sounds";
    const std::filesystem::path dir = state_dir(save_dir);
    if (dir.empty()) return true;
    root_ = dir;
    if (!save) return true;
    char name[32];
    snprintf(name, sizeof name, game.platform == Platform::Pc ? "dos-%08x.log" : "disk1-%08x.adf", checksum_);
    path_ = dir / name;
    std::error_code ec;
    if (!std::filesystem::exists(path_, ec)) return true;
    std::ifstream in(path_, std::ios::binary);
    std::vector<uint8_t> saved((std::istreambuf_iterator<char>(in)), {});
    if (game.platform == Platform::Pc && in && !saved.empty()) {
      game.files[pc::Machine::SAVED_FILE] = std::move(saved);
    } else if (game.platform == Platform::Amiga && in && saved.size() == game.disk.size()) {
      game.disk = std::move(saved);
    } else {
      error = path_.string() + ": cannot be read, or has the wrong size." +
              "\n\nThis is the port's own copy, with the pilot's log. Without it, f29rx starts with the original.";
      return false;
    }
    return true;
  }

  // Called every frame; writes what the game has saved once that is a second ago.
  void update(const Computer& machine, bool now = false) {
    const uint64_t writes = machine.saved_writes();
    if (writes != seen_) { seen_ = writes; idle_ = 0; }
    if (path_.empty() || seen_ == saved_ || (!now && ++idle_ < 50)) return;
    saved_ = seen_;
    write(path_, machine.saved_data());
  }

  // Where the pilots' log and the savestates go: `save_dir`, or the usual place if
  // that is empty. Those from the earlier place are moved there.
  static std::filesystem::path state_dir(const std::string& save_dir) {
    if (!save_dir.empty()) return save_dir;
    const std::filesystem::path dir = user_dir("XDG_STATE_HOME", ".local/state");
    move_saved_files(data_dir({}), dir);
    return dir;
  }
  // The same for what the user adds.
  static std::filesystem::path data_dir(const std::string& save_dir) {
    return save_dir.empty() ? user_dir("XDG_DATA_HOME", ".local/share") : std::filesystem::path(save_dir);
  }

  uint32_t checksum() const { return checksum_; }
  // The port's copy of the disk or file with the pilots' log. Empty when it is not kept.
  const std::filesystem::path& log_path() const { return path_; }
  // Empty when there is nowhere to put them.
  std::filesystem::path states_dir() const { return root_.empty() ? root_ : root_ / "savestates"; }
  // Sound effects of the user, for the DOS version. Empty when there is no such place.
  std::filesystem::path sounds_dir() const { return sounds_; }
  std::vector<std::filesystem::path> state_files() const { return find_state_files(root_).existing; }
  std::filesystem::path new_state_path() const { return find_state_files(root_).next; }

private:
  // Dumps of the Amiga version that are known to work, the preferred ones first.
  static constexpr uint32_t KNOWN[] = {0x91e9e134};  // [cr SKR]

  static const media::Game* choose(const std::vector<media::Game>& found) {
    const media::Game* amiga = nullptr;
    const media::Game* dos = nullptr;
    size_t disks = 0;
    for (const media::Game& g : found) {
      if (g.platform == Platform::Pc) { if (!dos) dos = &g; continue; }
      amiga = &g;
      ++disks;
    }
    for (const uint32_t known : KNOWN)
      for (const media::Game& g : found)
        if (g.platform == Platform::Amiga && checksum_of(g) == known) return &g;
    if (dos) return dos;
    return disks == 1 ? amiga : nullptr;  // an unknown one: try it
  }

  static uint32_t checksum_of(const media::Game& game) {
    auto add = [](uint32_t crc, const std::vector<uint8_t>& data) { return uint32_t(crc32(crc, data.data(), uInt(data.size()))); };
    if (game.platform == Platform::Amiga) return add(0, game.disk);
    uint32_t crc = 0;
    for (const auto& [name, data] : game.files) if (name != pc::Machine::SAVED_FILE) crc = add(crc, data);
    return crc;
  }

  static void write(const std::filesystem::path& path, const std::vector<uint8_t>& data) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    std::ofstream out(tmp, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    out.close();
    if (out) std::filesystem::rename(tmp, path, ec);
    if (!out || ec) fprintf(stderr, "f29rx: cannot save %s\n", path.string().c_str());
  }

  std::filesystem::path path_, root_, sounds_;
  uint32_t checksum_ = 0;  // of the original
  uint64_t seen_ = 0, saved_ = 0;
  int idle_ = 0;
};
