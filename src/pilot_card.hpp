// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// How to fly: two columns with the controls and a brief. A window has them in the
// room on the left, the right and the bottom of the emulated picture; in VR they
// are panels of their own. Face symbols follow the connected pad: SDL's button
// label (A/B/X/Y or Cross/Circle/Square/Triangle) and the pad family for the
// shoulders.
#pragma once

#include "ui.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <string_view>

namespace pilot_card {

struct Pad {
  enum class Family { Xbox, PlayStation, Nintendo };
  enum class Face { A, B, X, Y, Cross, Circle, Square, Triangle };
  Family family = Family::Xbox;
  Face south = Face::A, east = Face::B, west = Face::X, north = Face::Y;
  bool look = false;  // one can look around in the 3D cockpit
  bool dos = false;   // the keys of the DOS version
  bool operator==(const Pad&) const = default;
};

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool operator==(const Rect&) const = default;
};

namespace {

constexpr float LINE = 16, TEXT = ui::Canvas::TEXT, ICON = 12;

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

// An icon is 12 units high and hangs in a line of text whose top is `y`.
void icon(ui::Canvas& d, float x, float y, std::string_view name, const Pad& pad) {
  const float cx = x + ICON / 2, cy = y + ICON / 2;
  auto arrow = [&](float dx, float dy) {
    d.line(cx - dx * 4.5f, cy - dy * 4.5f, cx + dx * 4, cy + dy * 4, 1.8f, ui::WHITE);
    for (float side : {-1.f, 1.f})
      d.line(cx + dx * 4.5f, cy + dy * 4.5f, cx + dx + dy * side * 3.5f, cy + dy + dx * side * 3.5f, 1.8f, ui::WHITE);
  };
  if (name == "up") return arrow(0, -1);
  if (name == "down") return arrow(0, 1);
  if (name == "left") return arrow(-1, 0);
  if (name == "right") return arrow(1, 0);
  if (name == "lb" || name == "rb" || name == "lt" || name == "rt") {
    const bool right = name[0] == 'r', trigger = name[1] == 't';
    const char* label = right ? (trigger ? "RT" : "RB") : (trigger ? "LT" : "LB");
    if (pad.family == Pad::Family::PlayStation) label = right ? (trigger ? "R2" : "R1") : (trigger ? "L2" : "L1");
    else if (pad.family == Pad::Family::Nintendo) label = right ? (trigger ? "ZR" : "R") : (trigger ? "ZL" : "L");
    d.round_rect({x, y, 18, ICON}, 3, ui::BEZEL);
    d.text(x + (18 - d.text_width(label, 7) + 1.5f) / 2, y + 2.5f, label, ui::WHITE, 7);
    return;
  }
  if (name == "ls" || name == "rs" || name == "l3" || name == "r3") {
    d.ring(cx, cy, 5.5f, 1.4f, ui::WHITE);
    d.disc(cx, cy, name[1] == '3' ? 3.4f : 1.8f, ui::WHITE);
    return;
  }
  if (name == "start") {
    for (float dy : {-3.f, 0.f, 3.f}) d.line(cx - 4, cy + dy, cx + 4, cy + dy, 1.5f, ui::WHITE);
    return;
  }
  const Pad::Face face = name == "south" ? pad.south : name == "east" ? pad.east : name == "west" ? pad.west : pad.north;
  const uint32_t color = face_color(face);
  if (!shape_symbol(face)) {
    const char letter[] = {face_letter(face), 0};
    d.disc(cx, cy, 6, color);
    d.text(cx - (d.text_width(letter, 7, true) - 2) / 2, cy - 3.5f, letter, ui::BLACK, 7, true);
    return;
  }
  d.disc(cx, cy, 6, ui::BEZEL_DARK);
  auto lines = [&](std::initializer_list<std::array<float, 4>> all) {
    for (const auto& l : all) d.line(cx + l[0], cy + l[1], cx + l[2], cy + l[3], 1.4f, color);
  };
  if (face == Pad::Face::Cross) lines({{-3, -3, 3, 3}, {-3, 3, 3, -3}});
  else if (face == Pad::Face::Circle) d.ring(cx, cy, 4.2f, 1.4f, color);
  else if (face == Pad::Face::Square) lines({{-3, -3, 3, -3}, {3, -3, 3, 3}, {3, 3, -3, 3}, {-3, 3, -3, -3}});
  else lines({{0, -3.8f, 3.6f, 2.4f}, {3.6f, 2.4f, -3.6f, 2.4f}, {-3.6f, 2.4f, 0, -3.8f}});
}

float icon_width(std::string_view name) {
  return name == "lb" || name == "rb" || name == "lt" || name == "rt" ? 18 : ICON;
}

// Draws `{token}` as an icon and the rest as text.
void rich(ui::Canvas& d, float x, float y, std::string_view s, uint32_t color, const Pad& pad) {
  while (!s.empty()) {
    if (s[0] == '{') {
      const size_t end = s.find('}');
      const auto name = s.substr(1, end - 1);
      icon(d, x, y - (ICON - TEXT) / 2, name, pad);
      x += icon_width(name);
      s.remove_prefix(end + 1);
    } else {
      const auto part = s.substr(0, s.find('{'));
      x += d.text(x, y, part, color);
      s.remove_prefix(part.size());
    }
  }
}

// Breaks `s` into lines no wider than `width`, and draws them if `draw`.
// Returns the height.
float wrapped(ui::Canvas& d, float x, float y, float width, std::string_view s, uint32_t color, bool draw) {
  constexpr float STEP = 13;
  const float top = y;
  while (!s.empty()) {
    size_t n = s.size();
    while (d.text_width(s.substr(0, n)) > width) {
      const size_t space = n ? s.rfind(' ', n - 1) : std::string_view::npos;
      if (space == std::string_view::npos || space == 0) break;
      n = space;
    }
    if (draw) d.text(x, y, s.substr(0, n), color);
    y += STEP;
    s.remove_prefix(std::min(n + 1, s.size()));
  }
  return y - top;
}

struct Row { const char* icon; const char* label; const char* hint; };

}  // namespace

// The size of the panels in VR. The columns fit all their rows and the note.
constexpr float COLUMN_W = 176, COLUMN_H = 352, BRIEF_W = 440, BRIEF_H = 172;

inline void column(ui::Canvas& d, ui::Rect panel, const Pad& pad, bool flight) {
  const ui::Rect in = d.screen(panel);
  d.title(in, flight ? "FLIGHT" : "SYSTEMS");
  constexpr float MARGIN = 6;
  const float left = in.x + MARGIN, right = in.x + in.w - MARGIN, label_x = left + 23;
  float y = in.y + ui::Canvas::BAR + 6;
  d.clip(in);

  auto row = [&](const Row& r) {
    icon(d, left + (18 - icon_width(r.icon)) / 2, y + (LINE - ICON) / 2, r.icon, pad);
    const float used = d.text(label_x, y + (LINE - TEXT) / 2, r.label, ui::GREEN);
    if (r.hint) {
      const float w = d.text_width(r.hint) - 2;
      if (label_x + used + 4 + w <= right) d.text(right - w, y + (LINE - TEXT) / 2, r.hint, ui::DIM);
    }
    y += LINE;
  };
  auto head = [&](const char* title) {
    y += 6;
    d.text(left, y + (LINE - TEXT) / 2, title, ui::AMBER);
    y += LINE;
    d.fill({left, y - 1, right - left, 1}, ui::LINE);
    y += 2;
  };

  if (flight) {
    for (const Row& r : std::initializer_list<Row>{
             {"ls", "Fly", "arrows"}, {"rs", "Throttle", "- ="}, {"rt", "Fire", "Space"},
             {"south", "Fire", nullptr}, {"east", "Weapon", "Return"}, {"west", "Target", "T"},
             {"north", "Drop lock", pad.dos ? "Backsp" : "X"},
             {"l3", "Chaff", pad.dos ? "C" : "Kp 0"}, {"r3", "Flare", pad.dos ? "V" : "Kp ."}}) row(r);
    if (pad.look) {
      head("HOLD TO LOOK AROUND");
      row({"lt", "Look", "right mouse"});
    }
  } else {
    for (const Row& r : std::initializer_list<Row>{
             {"up", "Brakes", "B"}, {"down", "Gear", "G"}, {"left", "Flaps", "F"}, 
             {"right", pad.dos ? "Autopilot" : "Level", pad.dos ? "A" : "Home"}}) row(r);
    head(pad.family == Pad::Family::PlayStation ? "HOLD R1" : pad.family == Pad::Family::Nintendo ? "HOLD R" : "HOLD RB");
    for (const Row& r : std::initializer_list<Row>{
             {"left", "MFD 1", "1"}, {"up", "MFD 2", "2"}, {"right", "MFD 3", "3"}, {"down", "Stealth", "S"}}) row(r);
    head(pad.family == Pad::Family::PlayStation ? "HOLD L1" : pad.family == Pad::Family::Nintendo ? "HOLD L" : "HOLD LB");
    for (const Row& r : std::initializer_list<Row>{
             {"south", "Burner", pad.dos ? "Z" : "8"}, {"east", "Radar", "R"}, {"west", "View", "F1-F4"}, {"north", "HUD", "H"}}) row(r);
  }

  const char* note = flight
      ? "Pull back to raise the nose. The HUD ladder reads 0 when level. Blackout comes past 8g, redout near -3g."
      : "Afterburner ramps the thrust to full. Gear warns at 240 mph and breaks at 320. Flaps rip off above 360 mph.";
  const float note_y = in.y + in.h - 4 - wrapped(d, left, 0, right - left, note, ui::DIM, false);
  if (note_y >= y + 4) wrapped(d, left, note_y, right - left, note, ui::DIM, true);
  d.clip();
}

inline void brief(ui::Canvas& d, ui::Rect panel, const Pad& pad) {
  const ui::Rect in = d.screen(panel);
  const float x = in.x + 8;
  float y = in.y + 7;
  d.clip(in);
  rich(d, x, y, "{south} select   {east} back   {west} delete   {start} menu", ui::AMBER, pad);
  y += LINE;
  d.fill({x, y - 2, in.w - 16, 1}, ui::LINE);
  y += 5;
  for (const char* s : {
           "Takeoff: thrust 50%, brakes off, then about 80%.",
           "Rotate near 200 mph. Raise the gear before 300.",
           "Land near 200 mph with flaps and gear down.",
           pad.dos ? "Throttle off, nose down, brake to a stop, then Esc." : "Throttle off, nose down, brake to a stop, then Q.",
           "Dark grey is hostile. Chaff for radar, flares for heat.",
           "Stealth is low and slow. Name, Return, 1-4 or 6 Zulu."}) {
    if (y + TEXT > in.y + in.h) break;
    d.text(x, y, s, ui::GREEN);
    y += LINE;
  }
  const char* keys = pad.dos
      ? "Keys: arrows, - = throttle, Space fire, Return weapon, T lock, Backspace drop, B F G, Z burner, C chaff, V flare."
      : "Keys: arrows, - = throttle, Space fire, Return weapon, T lock, X drop, B F G, 8 burner.";
  y += 2;
  if (y + wrapped(d, x, y, in.w - 16, keys, ui::DIM, false) <= in.y + in.h) wrapped(d, x, y, in.w - 16, keys, ui::DIM, true);
  d.clip();
}

// The logical picture while the menu is open. `game` is the emulated screen,
// in the same units, kept at the top. The picture would be VIEW_W of them wide if
// it filled the window, so the card scales with it.
// A column is wide enough for "Drop lock" beside its icon. The strip under
// the picture holds the button row, the six lines of the brief and the keys.
struct Frame {
  int w = 0, h = 0;
  Rect game;
  bool operator==(const Frame&) const = default;
};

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

// `d` is w x h units. `avoid` is left clear. The card fills the left, the right
// and the space below.
inline void draw(ui::Canvas& d, int w, int h, Rect avoid, const Pad& pad = {}) {
  constexpr int gap = 4;
  auto rect = [](int x, int y, int rw, int rh) { return ui::Rect{float(x), float(y), float(rw), float(rh)}; };
  const ui::Rect left = rect(gap, gap, avoid.x - 2 * gap, h - 2 * gap);
  const ui::Rect right = rect(avoid.x + avoid.w + gap, gap, w - (avoid.x + avoid.w) - 2 * gap, h - 2 * gap);
  const ui::Rect below = rect(avoid.x, avoid.y + avoid.h + gap, avoid.w, h - (avoid.y + avoid.h) - 2 * gap);
  if (left.w > 48 && left.h > 48) column(d, left, pad, true);
  if (right.w > 48 && right.h > 48) column(d, right, pad, false);
  if (below.w > 48 && below.h > 32) brief(d, below, pad);
}

}  // namespace pilot_card
