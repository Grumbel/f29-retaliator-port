// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Finds the game in files, directories and ZIP archives, also nested ones: disk
// images of the Amiga version and the files of the DOS version.
#pragma once

#include "computer.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace media {

struct Game {
  Platform platform = Platform::Amiga;
  std::string name;  // path where it was found, also inside of archives
  std::vector<uint8_t> disk;                         // Amiga: an ADF image
  std::map<std::string, std::vector<uint8_t>> files;  // DOS: by name, in capitals
  std::string program;                               // DOS: the one to start
};

// Adds every 880 KB *.adf and every directory with the DOS version found at
// `path`. False with the reason in `error`.
bool find_games(const std::string& path, std::vector<Game>& out, std::string& error);

}  // namespace media
