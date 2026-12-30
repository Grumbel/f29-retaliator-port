// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "media.hpp"

#include "amiga/floppy.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <zlib.h>

namespace media {

namespace {

using Bytes = std::vector<uint8_t>;
constexpr size_t MAX_MEMBER = 64u << 20;

// The DOS version is in one directory: a program and its two resource files.
constexpr const char* RESOURCES[] = {"RETAL.00", "RETAL.01"};
constexpr size_t MAX_DOS_FILE = 1u << 20;

struct Found {
  std::vector<Game> amiga;
  std::map<std::string, Game> dos;  // by directory
};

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

// Takes the file if it is one of the DOS version.
bool is_dos_file(const std::string& path, size_t size) {
  return size <= MAX_DOS_FILE && (has_extension(path, ".exe") || has_extension(path, "retal.00") ||
                                  has_extension(path, "retal.01") || has_extension(path, "retal.log"));
}

void add_dos_file(const std::string& path, Bytes data, Found& out) {
  const size_t slash = path.find_last_of("/\\");
  std::string file = path.substr(slash == std::string::npos ? 0 : slash + 1);
  for (char& c : file) c = char(std::toupper(static_cast<unsigned char>(c)));
  const std::string directory = path.substr(0, slash == std::string::npos ? 0 : slash);
  out.dos[directory].files[file] = std::move(data);
}

// The program is the largest one: installers and loaders beside it are smaller.
bool complete(Game& game) {
  for (const char* name : RESOURCES) if (!game.files.count(name)) return false;
  size_t most = 0;
  for (auto it = game.files.begin(); it != game.files.end();) {
    if (!has_extension(it->first, ".exe")) { ++it; continue; }
    if (it->second.size() > most) { most = it->second.size(); game.program = it->first; }
    ++it;
  }
  std::erase_if(game.files, [&](const auto& f) { return has_extension(f.first, ".exe") && f.first != game.program; });
  return most > 0;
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

bool unzip(const Bytes& z, int depth, const std::string& path, Found& out, std::string& error) {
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
    const bool adf = has_extension(name, ".adf") && size == amiga::ADF_SIZE;
    const bool dos = is_dos_file(name, size);
    const bool nested = depth < 2 && has_extension(name, ".zip") && size <= MAX_MEMBER;
    if (!adf && !dos && !nested) continue;
    Bytes b;
    if (local + 30 > z.size() ||
        !unpack(z, local + 30 + le(z, local + 26, 2) + le(z, local + 28, 2), csize, size, method, b)) {
      error = "cannot unpack " + name;
      return false;
    }
    if (adf) out.amiga.push_back({Platform::Amiga, path + "/" + name, std::move(b), {}, {}});
    else if (dos) add_dos_file(path + "/" + name, std::move(b), out);
    else if (is_zip(b) && !unzip(b, depth + 1, path + "/" + name, out, error)) return false;
  }
  return true;
}

bool load(const std::filesystem::path& path, Bytes& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out.assign(std::istreambuf_iterator<char>(in), {});
  return true;
}

bool read_file(const std::filesystem::path& path, Found& out, std::string& error) {
  Bytes b;
  if (!load(path, b)) { error = "cannot open file"; return false; }
  if (is_zip(b)) return unzip(b, 0, path.string(), out, error);
  if (b.size() != amiga::ADF_SIZE) { error = "neither a ZIP file nor an 880 KB ADF disk image"; return false; }
  out.amiga.push_back({Platform::Amiga, path.string(), std::move(b), {}, {}});
  return true;
}

// Archives and disk images are taken from the directory itself, the DOS version
// also from below it.
void read_directory(const std::filesystem::path& path, int depth, Found& out) {
  std::error_code ec;
  std::vector<std::filesystem::path> files;
  for (std::filesystem::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) files.push_back(it->path());
  std::sort(files.begin(), files.end());
  for (const auto& f : files) {
    const std::string name = f.string();
    std::error_code file_ec;
    if (std::filesystem::is_directory(f, file_ec)) {
      if (depth < 2 && f.filename().string()[0] != '.') read_directory(f, depth + 1, out);
    } else if (is_dos_file(name, size_t(std::filesystem::file_size(f, file_ec))) && !file_ec) {
      Bytes b;
      if (load(f, b)) add_dos_file(name, std::move(b), out);
    } else if (depth == 0 && (has_extension(name, ".adf") || has_extension(name, ".zip"))) {
      std::string ignored;  // other archives may lie there too
      read_file(f, out, ignored);
    }
  }
}

}  // namespace

bool find_games(const std::string& path, std::vector<Game>& out, std::string& error) {
  std::error_code ec;
  Found found;
  std::filesystem::path at = path;
  const bool program = has_extension(path, ".exe");  // stands for its directory
  if (program) at = at.has_parent_path() ? at.parent_path() : ".";
  const bool directory = std::filesystem::is_directory(at, ec);
  if (directory) read_directory(at, program ? 2 : 0, found);
  else if (!read_file(at, found, error)) return false;
  const size_t before = out.size();
  for (Game& game : found.amiga) out.push_back(std::move(game));
  for (auto& [where, game] : found.dos) {
    if (!complete(game)) continue;
    game.platform = Platform::Pc;
    game.name = where + "/" + game.program;
    out.push_back(std::move(game));
  }
  if (out.size() > before) return true;
  error = directory ? "the game is not in this directory" : "the game is not inside";
  return false;
}

}  // namespace media
