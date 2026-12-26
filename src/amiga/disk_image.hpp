// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Finds disk images in files, directories and ZIP archives, also nested ones.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace amiga {

constexpr size_t ADF_SIZE = 901120;

struct DiskImage {
  std::string name;
  std::vector<uint8_t> data;
};

// Adds every 880 KB *.adf found at `path`. False with the reason in `error`.
bool read_disk_images(const std::string& path, std::vector<DiskImage>& out, std::string& error);

}  // namespace amiga
