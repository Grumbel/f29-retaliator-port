// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The page that says why the port cannot start, in the look of its menu.
#pragma once

#include "ui.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace error_page {

constexpr float W = 400, H = 234;  // units that always fit into the window
constexpr float LINE_H = 14, MARGIN = 14;

// The font has only ASCII: any other character of UTF-8 becomes one '?'.
inline std::string printable(std::string_view s) {
  std::string out;
  for (char c : s)
    if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) out += c == '\n' || (c >= 32 && c < 127) ? c : '?';
  return out;
}

// Lines at most `width` wide. Words that are longer, such as paths, are cut.
inline std::vector<std::string> wrap(ui::Canvas& canvas, std::string_view message, float width) {
  const std::string text = printable(message);
  std::vector<std::string> lines(1);
  auto fits = [&](const std::string& s) { return canvas.text_width(s) <= width; };
  for (size_t at = 0; at < text.size();) {
    if (text[at] == '\n') { lines.emplace_back(); ++at; continue; }
    if (text[at] == ' ') { ++at; continue; }
    const std::string word = text.substr(at, text.find_first_of(" \n", at) - at);
    at += word.size();
    if (!lines.back().empty() && fits(lines.back() + ' ' + word)) { lines.back() += ' ' + word; continue; }
    if (!lines.back().empty()) lines.emplace_back();
    for (char c : word) {
      if (!lines.back().empty() && !fits(lines.back() + c)) lines.emplace_back();
      lines.back() += c;
    }
  }
  return lines;
}

// Fills a window of w x h pixels.
inline void draw(ui::Canvas& canvas, int w, int h, std::string_view title, std::string_view message, std::string_view footer) {
  const float scale = std::max(.1f, std::min(float(w) / W, float(h) / H));
  const float uw = float(w) / scale, uh = float(h) / scale;
  canvas.reset(uw, uh, scale);
  const float width = W - 20;
  const auto lines = wrap(canvas, message, width - 2 * (ui::Canvas::BORDER + MARGIN));
  const float wanted = 2 * ui::Canvas::BORDER + ui::Canvas::BAR + 2 * MARGIN + float(lines.size() + 2) * LINE_H;
  const float height = std::min(wanted, H - 8);
  canvas.fill({0, 0, uw + 1, uh + 1}, ui::BLACK);
  const ui::Rect in = canvas.screen({(uw - width) / 2, (uh - height) / 2, width, height});
  canvas.title(in, title);
  const float bottom = in.y + in.h - MARGIN - ui::Canvas::TEXT;
  float y = in.y + ui::Canvas::BAR + MARGIN;
  for (const std::string& line : lines) {
    if (y + LINE_H > bottom) break;
    canvas.text(in.x + MARGIN, y, line, ui::GREEN);
    y += LINE_H;
  }
  canvas.text(in.x + MARGIN, bottom, footer, ui::AMBER);
}

}  // namespace error_page
