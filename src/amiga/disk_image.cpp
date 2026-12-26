// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "amiga/disk_image.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <zlib.h>

namespace amiga {

namespace {

using Bytes = std::vector<uint8_t>;
constexpr size_t MAX_MEMBER = 64u << 20;

uint32_t le(const Bytes& b, size_t at, int n) {
  uint32_t v = 0;
  for (int i = 0; i < n; ++i) v |= uint32_t(b[at + size_t(i)]) << (8 * i);
  return v;
}

bool has_extension(const std::string& name, const char* ext) {
  const size_t n = std::strlen(ext);
  return name.size() >= n && std::equal(name.end() - long(n), name.end(), ext,
                                        [](unsigned char a, unsigned char b) { return std::tolower(a) == b; });
}

bool is_zip(const Bytes& b) { return b.size() >= 4 && !std::memcmp(b.data(), "PK\3\4", 4); }

bool unpack(const Bytes& z, size_t data, uint32_t csize, uint32_t size, uint32_t method, Bytes& out) {
  if (data > z.size() || csize > z.size() - data) return false;
  if (method == 0) {
    if (csize != size) return false;
    out.assign(z.begin() + long(data), z.begin() + long(data + size));
    return true;
  }
  if (method != 8) return false;
  out.resize(size);
  z_stream s{};
  if (inflateInit2(&s, -MAX_WBITS) != Z_OK) return false;
  s.next_in = const_cast<Bytef*>(z.data() + data);
  s.avail_in = csize;
  s.next_out = out.data();
  s.avail_out = size;
  const int r = inflate(&s, Z_FINISH);
  inflateEnd(&s);
  return r == Z_STREAM_END && s.total_out == size;
}

bool unzip(const Bytes& z, int depth, std::vector<DiskImage>& out, std::string& error) {
  if (z.size() < 22) { error = "truncated ZIP file"; return false; }
  size_t eocd = z.size() - 22;
  while (le(z, eocd, 4) != 0x06054B50) {
    if (eocd == 0) { error = "ZIP file without a directory"; return false; }
    --eocd;
  }
  const size_t count = le(z, eocd + 10, 2);
  size_t at = le(z, eocd + 16, 4);
  for (size_t i = 0; i < count && at + 46 <= z.size(); ++i) {
    if (le(z, at, 4) != 0x02014B50) break;
    const uint32_t method = le(z, at + 10, 2), csize = le(z, at + 20, 4), size = le(z, at + 24, 4);
    const size_t nlen = le(z, at + 28, 2), local = le(z, at + 42, 4);
    if (at + 46 + nlen > z.size()) break;
    const std::string name(z.begin() + long(at + 46), z.begin() + long(at + 46 + nlen));
    at += 46 + nlen + le(z, at + 30, 2) + le(z, at + 32, 2);
    const bool adf = has_extension(name, ".adf") && size == ADF_SIZE;
    const bool nested = depth < 2 && has_extension(name, ".zip") && size <= MAX_MEMBER;
    if (!adf && !nested) continue;
    Bytes b;
    if (local + 30 > z.size() ||
        !unpack(z, local + 30 + le(z, local + 26, 2) + le(z, local + 28, 2), csize, size, method, b)) {
      error = "cannot unpack " + name;
      return false;
    }
    if (adf) out.push_back({name, std::move(b)});
    else if (is_zip(b) && !unzip(b, depth + 1, out, error)) return false;
  }
  return true;
}

bool read_file(const std::filesystem::path& path, std::vector<DiskImage>& out, std::string& error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) { error = "cannot open file"; return false; }
  Bytes b((std::istreambuf_iterator<char>(in)), {});
  if (is_zip(b)) return unzip(b, 0, out, error);
  if (b.size() != ADF_SIZE) { error = "not an 880 KB ADF disk image"; return false; }
  out.push_back({path.filename().string(), std::move(b)});
  return true;
}

}  // namespace

bool read_disk_images(const std::string& path, std::vector<DiskImage>& out, std::string& error) {
  std::error_code ec;
  if (!std::filesystem::is_directory(path, ec)) {
    const size_t before = out.size();
    if (!read_file(path, out, error)) return false;
    if (out.size() == before) { error = "no 880 KB .adf disk image inside"; return false; }
    return true;
  }
  std::vector<std::filesystem::path> files;
  for (const auto& e : std::filesystem::directory_iterator(path, ec))
    if (has_extension(e.path().string(), ".adf") || has_extension(e.path().string(), ".zip")) files.push_back(e.path());
  std::sort(files.begin(), files.end());
  // Other archives may lie there too.
  for (const auto& f : files) { std::string ignored; read_file(f, out, ignored); }
  if (out.empty()) { error = "no disk images in this directory"; return false; }
  return true;
}

}  // namespace amiga
