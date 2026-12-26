// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Pictures and sound written for tests.
#pragma once

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

// Writes a picture with every line repeated `repeat` times.
inline bool write_ppm(const std::string& path, const std::vector<uint32_t>& pixels, int w, int h, int repeat) {
  std::ofstream out(path, std::ios::binary);
  out << "P6\n" << w << " " << h * repeat << "\n255\n";
  for (int y = 0; y < h * repeat; ++y)
    for (int x = 0; x < w; ++x) {
      uint32_t c = pixels[size_t(y / repeat) * size_t(w) + size_t(x)];
      out.put(char(c >> 16)).put(char(c >> 8)).put(char(c));
    }
  return bool(out.flush());
}

class WavWriter {
public:
  bool open(const std::string& path, int rate) {
    rate_ = uint32_t(rate);
    out_.open(path, std::ios::binary);
    header();
    return bool(out_);
  }
  void add(const int16_t* s, size_t frames) {
    if (!out_.is_open()) return;
    for (size_t i = 0; i < frames * 2; ++i) put(uint16_t(s[i]), 2);
    bytes_ += uint32_t(frames * 4);
  }
  ~WavWriter() {
    if (!out_.is_open()) return;
    out_.seekp(0);
    header();
  }

private:
  void put(uint32_t v, int n) { for (; n; --n, v >>= 8) out_.put(char(v)); }
  void header() {
    out_ << "RIFF"; put(36 + bytes_, 4);
    out_ << "WAVEfmt "; put(16, 4); put(1, 2); put(2, 2);
    put(rate_, 4); put(rate_ * 4, 4); put(4, 2); put(16, 2);
    out_ << "data"; put(bytes_, 4);
  }
  std::ofstream out_;
  uint32_t rate_ = 0, bytes_ = 0;
};
