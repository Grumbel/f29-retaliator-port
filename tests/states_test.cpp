// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Savestate names, and a load that refuses a file before it changes the machine.
#include "amiga/machine.hpp"
#include "disk_store.hpp"
#include "slots.hpp"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;

namespace {

int fail(const char* what) {
  std::fprintf(stderr, "states_test: %s\n", what);
  return 1;
}

void touch(const fs::path& path) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out << "x";
}

}  // namespace

int main() {
  const fs::path root = fs::temp_directory_path() / ("f29-states-" + std::to_string(::getpid()));
  struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};
  fs::remove_all(root);
  touch(root / "savestates" / "state-001.sav");
  touch(root / "savestates" / "state-003.sav");
  touch(root / "savestates" / "state-003.sav.tmp");
  touch(root / "savestates" / "notes.txt");
  fs::create_directories(root / "savestates" / "state-009.sav");
  touch(root / "states" / "disk1-91e9e134" / "slot-2.state");
  touch(root / "states" / "disk1-91e9e134" / "slot-0.state");

  const StateFiles files = find_state_files(root);
  if (files.directory != root / "savestates") return fail("savestates directory");
  if (files.next != root / "savestates" / "state-004.sav") return fail("next number skips nothing and ignores old slots");
  if (files.existing.size() != 3) return fail("listed a file that is not a savestate");
  if (!find_state_files({}).next.empty()) return fail("a missing home directory still has a path");

  {  // The directory from before the rename to f29rx is taken over once.
    const fs::path base = root / "home";
    if (app_dir(base) != base / "f29rx" || fs::exists(base)) return fail("a new user's directory");
    touch(base / "f29-retaliator" / "old");
    if (app_dir(base) != base / "f29rx" || !fs::exists(base / "f29rx" / "old") || fs::exists(base / "f29-retaliator"))
      return fail("the old directory was not renamed");
    touch(base / "f29-retaliator" / "older");
    if (app_dir(base) != base / "f29rx" || !fs::exists(base / "f29-retaliator" / "older"))
      return fail("an existing directory was replaced");
  }

  {
    const fs::path from = root / "data", to = root / "state" / "f29rx";
    touch(from / "savestates" / "state-001.sav");
    touch(from / "disk1-91e9e134.adf");
    touch(from / "dos-b0190a19.log");
    touch(from / "sounds" / "cannon.wav");
    touch(to / "dos-b0190a19.log");
    move_saved_files(from, to);
    if (!fs::exists(to / "savestates" / "state-001.sav") || !fs::exists(to / "disk1-91e9e134.adf") ||
        fs::exists(from / "savestates") || fs::exists(from / "disk1-91e9e134.adf"))
      return fail("the saved files were not moved");
    if (!fs::exists(from / "dos-b0190a19.log")) return fail("a saved file was dropped or replaced another");
    if (!fs::exists(from / "sounds" / "cannon.wav")) return fail("the sounds were moved");
  }

  amiga::Machine machine({});
  machine.floppy.set_disks({std::vector<uint8_t>(amiga::ADF_SIZE)});
  machine.ram[0] = 0x5A;
  const fs::path good = root / "savestates" / "good.sav";
  if (const std::string error = write_state(good, machine, 0x91e9e134); !error.empty()) return fail(error.c_str());
  machine.ram[0] = 0x11;
  if (const std::string error = read_state(good, machine, 0x91e9e134); !error.empty()) return fail(error.c_str());
  if (machine.ram[0] != 0x5A) return fail("a good savestate did not load");

  machine.ram[0] = 0x22;
  if (read_state(good, machine, 1) != "belongs to another disk" || machine.ram[0] != 0x22)
    return fail("a savestate for another disk was applied");

  {
    std::ifstream in(good, std::ios::binary);
    StateHeader header;
    const StateHeaderKind kind = read_state_header(in, header);
    if (!lists_state(kind, header, 0x91e9e134)) return fail("a savestate of this game is hidden");
    if (lists_state(kind, header, 1)) return fail("a savestate of another game is listed");
    if (lists_state(StateHeaderKind::Bad, header, 0x91e9e134)) return fail("a damaged header is listed");
  }

  {
    std::fstream out(good, std::ios::binary | std::ios::in | std::ios::out);
    out.seekp(8);
    const uint32_t version = 99;
    out.write(reinterpret_cast<const char*>(&version), sizeof version);
  }
  if (read_state(good, machine, 0x91e9e134) != "from another version" || machine.ram[0] != 0x22)
    return fail("a savestate from another version was applied");

  {
    StateHeader header;
    header.version = 2;
    std::ofstream out(root / "short.sav", std::ios::binary);
    out.write(reinterpret_cast<const char*>(&header), 12);
  }
  if (read_state(root / "short.sav", machine, 0) != "from another version" || machine.ram[0] != 0x22)
    return fail("a short header of another version was applied");

  if (const std::string error = write_state(good, machine, 7); !error.empty()) return fail(error.c_str());
  machine.ram[0] = 0x33;
  {
    std::fstream out(good, std::ios::binary | std::ios::in | std::ios::out | std::ios::ate);
    out.seekp(-1, std::ios::end);
    const char broken = 'Z';
    out.write(&broken, 1);
  }
  if (read_state(good, machine, 7) != "damaged" || machine.ram[0] != 0x33)
    return fail("a damaged savestate was applied");
  if (read_state(root / "missing.sav", machine, 7).empty()) return fail("a missing file loaded");
  return 0;
}
