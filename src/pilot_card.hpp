// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// How to fly, drawn in the room around a rectangle. The window leaves that
// room on the left, the right and the bottom of the emulated picture. Face
// symbols follow the connected pad: SDL's button label (A/B/X/Y or
// Cross/Circle/Square/Triangle) and the pad family for the shoulders.
#pragma once

#include "font6x12.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace pilot_card {

struct Pad {
  enum class Family { Xbox, PlayStation, Nintendo };
  enum class Face { A, B, X, Y, Cross, Circle, Square, Triangle };
  Family family = Family::Xbox;
  Face south = Face::A, east = Face::B, west = Face::X, north = Face::Y;
};

struct Rect { int x = 0, y = 0, w = 0, h = 0; };

namespace {

// The menu draws this same 6x12 font at its native size, on a 16px line.
constexpr int SCALE = 1;
constexpr int LINE = 16;
constexpr uint32_t INK = 0xFFE4ECF8, GOLD = 0xFFFFE070, DIM = 0xFF8AA0B8, WHITE = 0xFFFFFFFF;
constexpr uint32_t BLACK = 0xFF101418;

constexpr uint32_t premul(uint32_t argb) {
  const uint32_t a = argb >> 24;
  if (a == 255) return argb;
  if (a == 0) return 0;
  return (a << 24) | (((argb >> 16 & 0xFF) * a / 255) << 16) | (((argb >> 8 & 0xFF) * a / 255) << 8) |
         ((argb & 0xFF) * a / 255);
}

struct Canvas {
  uint32_t* px;
  int w, h;
  int c0 = 0, r0 = 0, c1 = 0, r1 = 0;

  void put(int x, int y, uint32_t color) {
    if (x < c0 || y < r0 || x >= c1 || y >= r1) return;
    px[size_t(y * w + x)] = color;
  }
  void fill(int x, int y, int rw, int rh, uint32_t color) {
    for (int j = y; j < y + rh; ++j)
      for (int i = x; i < x + rw; ++i) put(i, j, color);
  }
  void block(int x, int y, int scale, uint32_t color) {
    for (int j = 0; j < scale; ++j)
      for (int i = 0; i < scale; ++i) put(x + i, y + j, color);
  }
};

void text_at(Canvas& d, int x, int y, std::string_view s, uint32_t color, int scale) {
  for (char ch : s) {
    const int g = ch >= 32 && ch < 127 ? ch - 32 : '?' - 32;
    for (int j = 0; j < font6x12::H; ++j)
      for (int i = 0; i < font6x12::W; ++i)
        if (font6x12::glyphs[g * 12 + j] >> (5 - i) & 1)
          d.block(x + i * scale, y + j * scale, scale, color);
    x += font6x12::W * scale;
  }
}

bool disk(int i, int j, int r2) {
  const int dx = i * 2 - 11, dy = j * 2 - 11;
  return dx * dx + dy * dy <= r2;
}

// 12x12 up arrow, bit 11 is the leftmost pixel. dir 1..3 turn it down, left and right.
// The head is the small-y end, so a left turn keeps that end at a small i.
constexpr uint16_t UP_ARROW[12] = {0x000, 0x060, 0x0F0, 0x1F8, 0x060, 0x060, 0x060, 0x060, 0x060, 0x060, 0x000, 0x000};

bool arrow_on(int dir, int i, int j) {
  int x = i, y = j;
  if (dir == 1) y = 11 - j;
  else if (dir == 2) { x = j; y = i; }
  else if (dir == 3) { x = j; y = 11 - i; }
  return x >= 0 && x < 12 && y >= 0 && y < 12 && (UP_ARROW[y] >> (11 - x) & 1);
}

uint32_t face_color(Pad::Face face) {
  switch (face) {
    case Pad::Face::B: case Pad::Face::Circle: return 0xFFFF5A45;
    case Pad::Face::X: case Pad::Face::Cross: return 0xFF4C8CFF;
    case Pad::Face::Y: case Pad::Face::Triangle: return 0xFFFFD23A;
    case Pad::Face::Square: return 0xFFE85BA8;
    case Pad::Face::A: default: return 0xFF3DDC54;
  }
}

char face_letter(Pad::Face face) {
  switch (face) {
    case Pad::Face::B: return 'B';
    case Pad::Face::X: return 'X';
    case Pad::Face::Y: return 'Y';
    default: return 'A';
  }
}

bool shape_symbol(Pad::Face face) {
  return face == Pad::Face::Cross || face == Pad::Face::Circle || face == Pad::Face::Square || face == Pad::Face::Triangle;
}

// Squared distance from (px, py) to the segment (x1, y1)-(x2, y2).
float seg_d2(float px, float py, float x1, float y1, float x2, float y2) {
  const float dx = x2 - x1, dy = y2 - y1, l2 = dx * dx + dy * dy;
  const float t = l2 ? std::clamp(((px - x1) * dx + (py - y1) * dy) / l2, 0.f, 1.f) : 0;
  const float x = x1 + t * dx - px, y = y1 + t * dy - py;
  return x * x + y * y;
}

void blit_icon(Canvas& d, int x, int y, int scale, std::string_view name, const Pad& pad) {
  Pad::Face face = Pad::Face::A;
  const char* pill = nullptr;
  int arrow = -1;
  int stick = 0;  // 1 outline, 2 pressed
  bool start = false;
  if (name == "south") face = pad.south;
  else if (name == "east") face = pad.east;
  else if (name == "west") face = pad.west;
  else if (name == "north") face = pad.north;
  else if (name == "lb" || name == "rb" || name == "lt" || name == "rt") {
    const bool right = name == "rb" || name == "rt";
    const bool trigger = name == "lt" || name == "rt";
    if (pad.family == Pad::Family::PlayStation) pill = right ? (trigger ? "R2" : "R1") : (trigger ? "L2" : "L1");
    else if (pad.family == Pad::Family::Nintendo) pill = right ? (trigger ? "ZR" : "R") : (trigger ? "ZL" : "L");
    else pill = right ? (trigger ? "RT" : "RB") : (trigger ? "LT" : "LB");
  } else if (name == "up") arrow = 0;
  else if (name == "down") arrow = 1;
  else if (name == "left") arrow = 2;
  else if (name == "right") arrow = 3;
  else if (name == "ls" || name == "rs") stick = 1;
  else if (name == "l3" || name == "r3") stick = 2;
  else if (name == "start") start = true;
  else return;

  auto on = [&](int i, int j, uint32_t color) { d.block(x + i * scale, y + j * scale, scale, color); };

  if (pill) {
    for (int j = 1; j < 11; ++j)
      for (int i = 0; i < 16; ++i) {
        const bool end = (i == 0 || i == 15) && (j < 3 || j > 8);
        if (!end) on(i, j, 0xFF243656);
      }
    const int n = pill[1] ? 2 : 1;
    const int ox = n == 2 ? 2 : 5;
    text_at(d, x + ox * scale, y, std::string_view(pill, size_t(n)), WHITE, scale);
    return;
  }
  if (arrow >= 0) {
    for (int j = 0; j < 12; ++j)
      for (int i = 0; i < 12; ++i)
        if (arrow_on(arrow, i, j)) on(i, j, INK);
    return;
  }
  if (stick) {
    for (int j = 0; j < 12; ++j)
      for (int i = 0; i < 12; ++i) {
        if (disk(i, j, stick == 2 ? 36 : 16)) on(i, j, INK);
        else if (disk(i, j, 100) && !disk(i, j, 64)) on(i, j, INK);
      }
    return;
  }
  if (start) {
    for (int bar = 0; bar < 3; ++bar)
      for (int i = 2; i < 10; ++i) on(i, 2 + bar * 3, INK);
    return;
  }

  const uint32_t color = face_color(face);
  for (int j = 0; j < 12; ++j)
    for (int i = 0; i < 12; ++i) {
      if (!disk(i, j, shape_symbol(face) ? 110 : 100)) continue;
      on(i, j, shape_symbol(face) ? 0xFF1A2030 : color);
    }
  if (!shape_symbol(face)) {
    const char letter = face_letter(face);
    const int g = letter - 32;
    for (int j = 0; j < font6x12::H; ++j)
      for (int i = 0; i < font6x12::W; ++i)
        if ((font6x12::glyphs[g * 12 + j] >> (5 - i) & 1) && disk(i + 3, j, 108))
          d.block(x + (i + 3) * scale, y + j * scale, scale, BLACK);
    return;
  }
  const uint32_t mark = face_color(face);
  for (int j = 0; j < 12; ++j)
    for (int i = 0; i < 12; ++i) {
      bool on_shape = false;
      if (face == Pad::Face::Cross) on_shape = std::abs(i - j) <= 1 || std::abs(i + j - 11) <= 1;
      else if (face == Pad::Face::Circle) on_shape = disk(i, j, 78) && !disk(i, j, 32);
      else if (face == Pad::Face::Square) on_shape = i >= 2 && i <= 9 && j >= 2 && j <= 9 && (i <= 3 || i >= 8 || j <= 3 || j >= 8);
      else on_shape = seg_d2(float(i), float(j), 5.5f, 1.5f, 1.2f, 10.f) < 1.6f
          || seg_d2(float(i), float(j), 5.5f, 1.5f, 9.8f, 10.f) < 1.6f
          || seg_d2(float(i), float(j), 1.2f, 10.f, 9.8f, 10.f) < 1.6f;
      if (on_shape && disk(i, j, 110)) on(i, j, mark);
    }
}

int icon_width(std::string_view name) {
  return (name == "lb" || name == "rb" || name == "lt" || name == "rt") ? 16 : 12;
}

// Draws `{token}` as a glyph and the rest as text. Returns the width used.
int rich(Canvas& d, int x, int y, std::string_view s, uint32_t color, int scale, const Pad& pad) {
  const int x0 = x;
  for (size_t i = 0; i < s.size();) {
    if (s[i] == '{') {
      const size_t end = s.find('}', i);
      if (end == std::string_view::npos) break;
      const auto name = s.substr(i + 1, end - i - 1);
      blit_icon(d, x, y, scale, name, pad);
      x += icon_width(name) * scale;
      i = end + 1;
    } else {
      size_t j = i;
      while (j < s.size() && s[j] != '{') ++j;
      text_at(d, x, y, s.substr(i, j - i), color, scale);
      x += int(j - i) * font6x12::W * scale;
      i = j;
    }
  }
  return x - x0;
}

int text_width(std::string_view s, int scale) { return int(s.size()) * font6x12::W * scale; }

// Words of `s` within [x, max_x), stopping at max_y. Returns the y after the last line.
int wrapped(Canvas& d, int x, int y, int max_x, int max_y, std::string_view s, uint32_t color, int scale) {
  const int lh = font6x12::H * scale, space = font6x12::W * scale;
  int cx = x;
  while (!s.empty() && y + lh <= max_y) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    if (s.empty()) break;
    const size_t n = s.find(' ');
    const auto word = s.substr(0, n);
    const int ww = text_width(word, scale);
    if (cx > x && cx + ww > max_x) {
      cx = x;
      y += lh;
      if (y + lh > max_y) break;
    }
    text_at(d, cx, y, word, color, scale);
    cx += ww + space;
    if (n == std::string_view::npos) break;
    s.remove_prefix(n);
  }
  return y + lh;
}

int wrapped_height(int width, std::string_view s, int scale) {
  const int lh = font6x12::H * scale, space = font6x12::W * scale;
  int lines = 1, cx = 0;
  while (!s.empty()) {
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    if (s.empty()) break;
    const size_t n = s.find(' ');
    const int ww = text_width(s.substr(0, n), scale);
    if (cx > 0 && cx + ww > width) { ++lines; cx = 0; }
    cx += ww + space;
    if (n == std::string_view::npos) break;
    s.remove_prefix(n);
  }
  return lines * lh;
}

struct Row { const char* icon; const char* label; const char* hint; };

void column(Canvas& d, Rect panel, const Pad& pad, bool flight) {
  d.fill(panel.x, panel.y, panel.w, panel.h, premul(0xF0101828));
  const int strip = font6x12::H * SCALE + 8;
  d.fill(panel.x, panel.y, panel.w, strip, 0xFF1C3C9C);
  const int pad_x = 8;
  text_at(d, panel.x + pad_x, panel.y + 4, flight ? "FLIGHT" : "SYSTEMS", WHITE, SCALE);

  d.c0 = panel.x;
  d.r0 = panel.y;
  d.c1 = panel.x + panel.w;
  d.r1 = panel.y + panel.h;
  int y = panel.y + strip + 6;
  const int slot = 16 * SCALE;
  const int label_x = panel.x + pad_x + slot + 4;
  const int right = panel.x + panel.w - pad_x;
  const int lh = LINE;

  auto row = [&](const Row& r) {
    const int gw = icon_width(r.icon);
    blit_icon(d, panel.x + pad_x + (16 - gw) / 2 * SCALE, y, SCALE, r.icon, pad);
    text_at(d, label_x, y, r.label, INK, SCALE);
    if (r.hint) {
      const int hw = text_width(r.hint, SCALE);
      if (label_x + text_width(r.label, SCALE) + 8 + hw <= right) text_at(d, right - hw, y, r.hint, DIM, SCALE);
    }
    y += lh;
  };
  auto head = [&](const char* title) {
    y += 8;
    text_at(d, panel.x + pad_x, y, title, GOLD, SCALE);
    y += lh;
  };

  if (flight) {
    const Row rows[] = {
        {"ls", "Fly", "arrows"}, {"rs", "Throttle", nullptr}, {"rt", "Fire", "Space"},
        {"south", "Fire", nullptr}, {"east", "Weapon", nullptr}, {"west", "Target", "T"},
        {"north", "Drop lock", nullptr}, {"l3", "Chaff", "Kp 0"}, {"r3", "Flare", "Kp ."},
    };
    for (const Row& r : rows) row(r);
  } else {
    const Row craft[] = {{"up", "Brakes", "B"}, {"down", "Gear", "G"}, {"left", "Flaps", "F"}, {"right", "Level", "Home"}};
    for (const Row& r : craft) row(r);
    head("HOLD RB");
    const Row mfd[] = {{"left", "MFD 1", "1"}, {"up", "MFD 2", "2"}, {"right", "MFD 3", "3"}, {"down", "Stealth", "S"}};
    for (const Row& r : mfd) row(r);
    head("HOLD LB");
    const Row rest[] = {{"south", "Burner", "8"}, {"east", "Radar", "R"}, {"west", "View", "F1-4"}, {"north", "HUD", "H"}};
    for (const Row& r : rest) row(r);
  }

  const char* note = flight
      ? "Pull back to raise the nose. The HUD ladder reads 0 when level. Blackout comes past 8g, redout near -3g."
      : "Afterburner ramps the thrust to full. Gear warns at 240 mph and breaks at 320. Flaps rip off above 360 mph.";
  const int inner = panel.w - 2 * pad_x;
  const int nh = wrapped_height(inner, note, 1);
  const int note_y = panel.y + panel.h - pad_x - nh;
  if (note_y >= y + 8) wrapped(d, panel.x + pad_x, note_y, panel.x + panel.w - pad_x, panel.y + panel.h - 4, note, DIM, 1);
  d.c0 = 0;
  d.r0 = 0;
  d.c1 = d.w;
  d.r1 = d.h;
}

void howto(Canvas& d, Rect panel, const Pad& pad) {
  d.fill(panel.x, panel.y, panel.w, panel.h, premul(0xF0101828));
  d.c0 = panel.x;
  d.r0 = panel.y;
  d.c1 = panel.x + panel.w;
  d.r1 = panel.y + panel.h;
  const int x = panel.x + 10;
  int y = panel.y + 8;
  const int bottom = panel.y + panel.h - 4;
  auto line = [&](std::string_view s, uint32_t color, int scale) {
    if (y + font6x12::H * scale > bottom) return false;
    rich(d, x, y, s, color, scale, pad);
    y += LINE;
    return true;
  };
  line("{south} select   {east} back   {west} delete   {start} menu", GOLD, SCALE);
  y += 4;
  const char* lines[] = {
      "Takeoff: thrust 50%, brakes off, then about 80%.",
      "Rotate near 200 mph. Raise the gear before 300.",
      "Land near 200 mph with flaps and gear down.",
      "Throttle off, nose down, brake to a stop, then Q.",
      "Dark grey is hostile. Chaff for radar, flares for heat.",
      "Stealth is low and slow. Name, Return, 1-4 or 6 Zulu.",
  };
  for (const char* s : lines)
    if (!line(s, INK, SCALE)) break;
  line("Keys: arrows, - = throttle, Space fire, Return weapon, T lock, X drop, B F G, 8 burner.", DIM, 1);
  d.c0 = 0;
  d.r0 = 0;
  d.c1 = d.w;
  d.r1 = d.h;
}

}  // namespace

// The logical picture while the menu is open. `game` is the emulated screen,
// in the same pixels, kept at the top. One logical pixel matches one pixel of
// the picture when that picture fills the window, so the card scales with it.
// A column is wide enough for "Drop lock" beside its icon. The strip under
// the picture holds the button row, the six lines of the brief and the keys.
struct Frame { int w = 0, h = 0; Rect game; };

inline Frame place(int window_w, int window_h, int view_w, int view_h) {
  window_w = std::max(window_w, 1);
  window_h = std::max(window_h, 1);
  view_w = std::max(view_w, 1);
  view_h = std::max(view_h, 1);
  const double fit = std::min(double(window_w) / view_w, double(window_h) / view_h);
  const int lw = std::max(1, int(std::lround(window_w / fit)));
  const int lh = std::max(1, int(std::lround(window_h / fit)));
  int side = 176, bottom = 208;
  if (lw < side * 2 + view_w / 2) side = std::max(0, (lw - view_w / 2) / 2);
  if (lh < bottom + view_h / 2) bottom = std::max(0, lh - view_h / 2);
  const int box_w = std::max(1, lw - 2 * side);
  const int box_h = std::max(1, lh - bottom);
  const double scale = std::min(double(box_w) / view_w, double(box_h) / view_h);
  const int gw = std::max(1, int(std::lround(view_w * scale)));
  const int gh = std::max(1, int(std::lround(view_h * scale)));
  return {lw, lh, {side + (box_w - gw) / 2, 0, gw, gh}};
}

// `avoid` is left clear. The card fills the left, the right and the space below.
inline void draw(uint32_t* pixels, int w, int h, Rect avoid, const Pad& pad = {}) {
  if (!pixels || w <= 0 || h <= 0 || avoid.w <= 0 || avoid.h <= 0) return;
  Canvas d{pixels, w, h, 0, 0, w, h};
  constexpr int gap = 4;
  const Rect left{gap, gap, avoid.x - 2 * gap, h - 2 * gap};
  const Rect right{avoid.x + avoid.w + gap, gap, w - (avoid.x + avoid.w + gap) - gap, h - 2 * gap};
  const Rect below{avoid.x, avoid.y + avoid.h + gap, avoid.w, h - (avoid.y + avoid.h + gap) - gap};
  if (left.w > 48 && left.h > 48) column(d, left, pad, true);
  if (right.w > 48 && right.h > 48) column(d, right, pad, false);
  if (below.w > 48 && below.h > 24) howto(d, below, pad);
}

}  // namespace pilot_card
