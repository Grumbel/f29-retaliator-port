// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// What the port's menu and help are drawn with: a canvas that takes places in
// logical units and draws them in as many pixels as the display has, and the
// colours of the game's computers and cockpit.
#pragma once

#include "stroke_font.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string_view>
#include <tuple>
#include <vector>

namespace ui {

// ARGB, alpha not multiplied.
constexpr uint32_t SCREEN = 0xF40A0D08, GREEN = 0xFFA4D048, DIM = 0xFF86A652, AMBER = 0xFFF4B840, WHITE = 0xFFF6F3E6,
                   TITLE = 0xFFB81C10, SELECTED = 0xFF38500F, LINE = 0xFF2C3A18, BLACK = 0xFF101210,
                   BEZEL = 0xFF5C5B52, BEZEL_LIGHT = 0xFF9C998A, BEZEL_DARK = 0xFF2C2C28;

constexpr uint32_t premultiplied(uint32_t argb) {
  const uint32_t a = argb >> 24;
  return a << 24 | (argb >> 16 & 255) * a / 255 << 16 | (argb >> 8 & 255) * a / 255 << 8 | (argb & 255) * a / 255;
}

struct Rect {
  float x = 0, y = 0, w = 0, h = 0;
  Rect inset(float n) const { return {x + n, y + n, w - 2 * n, h - 2 * n}; }
};

class Canvas {
public:
  static constexpr float TEXT = 8;  // height of the capitals

  // Transparent, w x h units.
  void reset(float w, float h, float scale) {
    if (scale != scale_) glyphs_.clear();
    scale_ = scale;
    w_ = std::max(1, int(std::lround(w * scale)));
    h_ = std::max(1, int(std::lround(h * scale)));
    pixels_.assign(size_t(w_) * size_t(h_), 0);
    clip();
  }
  int w() const { return w_; }  // in pixels
  int h() const { return h_; }
  float scale() const { return scale_; }
  const std::vector<uint32_t>& pixels() const { return pixels_; }  // ARGB, premultiplied

  void clip() { cx0_ = cy0_ = 0; cx1_ = w_; cy1_ = h_; }
  void clip(Rect r) {
    cx0_ = std::clamp(at(r.x), 0, w_);
    cy0_ = std::clamp(at(r.y), 0, h_);
    cx1_ = std::clamp(at(r.x + r.w), cx0_, w_);
    cy1_ = std::clamp(at(r.y + r.h), cy0_, h_);
  }

  // Edges are at whole pixels.
  void fill(Rect r, uint32_t argb) {
    const uint32_t c = premultiplied(argb);
    const int x0 = std::max(at(r.x), cx0_), x1 = std::min(at(r.x + r.w), cx1_);
    for (int y = std::max(at(r.y), cy0_); y < std::min(at(r.y + r.h), cy1_); ++y)
      for (int x = x0; x < x1; ++x) over(x, y, c, 255);
  }

  void line(float x0, float y0, float x1, float y1, float width, uint32_t argb) {
    const float r = width / 2;
    shape({std::min(x0, x1) - r, std::min(y0, y1) - r, std::abs(x1 - x0) + width, std::abs(y1 - y0) + width}, argb,
          [=](float x, float y) { return r - segment(x, y, x0, y0, x1, y1); });
  }
  void disc(float x, float y, float radius, uint32_t argb) {
    shape({x - radius, y - radius, 2 * radius, 2 * radius}, argb,
          [=](float px, float py) { return radius - std::hypot(px - x, py - y); });
  }
  void ring(float x, float y, float radius, float width, uint32_t argb) {
    shape({x - radius, y - radius, 2 * radius, 2 * radius}, argb,
          [=](float px, float py) { return width / 2 - std::abs(std::hypot(px - x, py - y) - radius + width / 2); });
  }
  void round_rect(Rect b, float radius, uint32_t argb) {
    shape(b, argb, [=](float px, float py) {
      const float dx = std::abs(px - b.x - b.w / 2) - b.w / 2 + radius, dy = std::abs(py - b.y - b.h / 2) - b.h / 2 + radius;
      return radius - std::hypot(std::max(dx, 0.f), std::max(dy, 0.f)) - std::min(std::max(dx, dy), 0.f);
    });
  }

  // `y` is the top of the capitals. Returns the width.
  float text(float x, float y, std::string_view s, uint32_t argb, float size = TEXT, bool bold = false) {
    const uint32_t c = premultiplied(argb);
    int pen = at(x);
    const int start = pen, top = at(y);
    for (char ch : s) {
      const Glyph& g = glyph(ch, size, bold);
      for (int j = 0; j < g.h; ++j)
        for (int i = 0; i < g.w; ++i) {
          const int px = pen + i - g.border, py = top + j - g.border;
          const uint8_t a = g.cover[size_t(j * g.w + i)];
          if (a && px >= cx0_ && px < cx1_ && py >= cy0_ && py < cy1_) over(px, py, c, a);
        }
      pen += g.advance;
    }
    return float(pen - start) / scale_;
  }
  float text_width(std::string_view s, float size = TEXT, bool bold = false) {
    int n = 0;
    for (char ch : s) n += glyph(ch, size, bold).advance;
    return float(n) / scale_;
  }

  // A screen in its bezel. Returns the area of the screen.
  static constexpr float BORDER = 4;
  Rect screen(Rect r) {
    fill(r, BEZEL);
    fill({r.x, r.y, r.w, 1}, BEZEL_LIGHT);
    fill({r.x, r.y, 1, r.h}, BEZEL_LIGHT);
    fill({r.x, r.y + r.h - 1, r.w, 1}, BEZEL_DARK);
    fill({r.x + r.w - 1, r.y, 1, r.h}, BEZEL_DARK);
    fill(r.inset(BORDER - 1), BEZEL_DARK);
    const Rect in = r.inset(BORDER);
    clear(in);
    fill(in, SCREEN);
    return in;
  }
  // The bar at the top of a screen, with a hazard stripe at its end.
  static constexpr float BAR = 20;
  void title(Rect in, std::string_view s) {
    const Rect bar{in.x, in.y, in.w, BAR};
    fill(bar, TITLE);
    text(in.x + 8, in.y + (BAR - TEXT) / 2, s, WHITE, TEXT, true);
    const Rect stripe{in.x + in.w - 38, in.y + 6, 30, BAR - 12};
    fill(stripe, BLACK);
    clip(stripe);
    for (float x = stripe.x - 6; x < stripe.x + stripe.w; x += 8) line(x, stripe.y + stripe.h, x + stripe.h, stripe.y, 3, AMBER);
    clip();
  }

private:
  struct Glyph { int w, h, border, advance; std::vector<uint8_t> cover; };

  int at(float v) const { return int(std::lround(v * scale_)); }

  static float segment(float x, float y, float x0, float y0, float x1, float y1) {
    const float dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
    const float t = l2 > 0 ? std::clamp(((x - x0) * dx + (y - y0) * dy) / l2, 0.f, 1.f) : 0;
    return std::hypot(x0 + t * dx - x, y0 + t * dy - y);
  }

  void over(int x, int y, uint32_t c, uint32_t cover) {
    uint32_t& d = pixels_[size_t(y) * size_t(w_) + size_t(x)];
    const uint32_t rest = 255 - (c >> 24) * cover / 255;
    if (cover == 255 && !rest) { d = c; return; }
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8)
      out |= std::min(255u, ((c >> shift & 255) * cover + (d >> shift & 255) * rest + 127) / 255) << shift;
    d = out;
  }
  void clear(Rect r) {
    for (int y = std::max(at(r.y), cy0_); y < std::min(at(r.y + r.h), cy1_); ++y)
      for (int x = std::max(at(r.x), cx0_); x < std::min(at(r.x + r.w), cx1_); ++x) pixels_[size_t(y) * size_t(w_) + size_t(x)] = 0;
  }
  // `inside` is how far a point is inside of the shape.
  template <class F> void shape(Rect r, uint32_t argb, F inside) {
    const uint32_t c = premultiplied(argb);
    const int x0 = std::max(at(r.x) - 1, cx0_), x1 = std::min(at(r.x + r.w) + 1, cx1_);
    for (int y = std::max(at(r.y) - 1, cy0_); y < std::min(at(r.y + r.h) + 1, cy1_); ++y)
      for (int x = x0; x < x1; ++x) {
        const float d = inside((float(x) + .5f) / scale_, (float(y) + .5f) / scale_) * scale_ + .5f;
        if (d > 0) over(x, y, c, uint32_t(std::min(d, 1.f) * 255));
      }
  }

  // Upright and level strokes are whole pixels wide and at whole pixels.
  const Glyph& glyph(char ch, float size, bool bold) {
    const auto key = std::tuple(ch, size, bold);
    if (const auto it = glyphs_.find(key); it != glyphs_.end()) return it->second;
    namespace f = stroke_font;
    const float unit = size * scale_ / f::CAP, across = unit * .86f;
    const float pen = std::max(1.f, std::round(unit * (bold ? 2.5f : 1.7f)));
    const float centre = int(pen) & 1 ? .5f : 0;
    const f::Extent e = f::extent(ch);
    Glyph g;
    g.border = int(pen);
    const int width = int(std::lround(float(e.right - e.left) * across));
    g.advance = ch == ' ' ? width : width + std::max(int(pen) + 1, int(std::lround(f::GAP * across)));
    g.w = width + 2 * g.border + 1;
    g.h = int(std::lround((f::CAP + f::DESCENT) * unit)) + 2 * g.border + 1;
    g.cover.assign(size_t(g.w * g.h), 0);
    const std::string_view points = ch == ' ' ? std::string_view() : f::glyph(ch);
    float lx = 0, ly = 0;
    bool begun = false;
    for (size_t i = 0; i < points.size();) {
      if (points[i] == ' ') { begun = false; ++i; continue; }
      const float x = std::round(float(f::digit(points[i]) - e.left) * across) + centre + float(g.border);
      const float y = std::round(float(f::digit(points[i + 1])) * unit) + centre + float(g.border);
      if (begun)
        for (int py = 0; py < g.h; ++py)
          for (int px = 0; px < g.w; ++px) {
            const float a = std::clamp(pen / 2 + .5f - segment(float(px) + .5f, float(py) + .5f, lx, ly, x, y), 0.f, 1.f);
            uint8_t& cover = g.cover[size_t(py * g.w + px)];
            cover = std::max(cover, uint8_t(a * 255));
          }
      lx = x; ly = y; begun = true;
      i += 2;
    }
    return glyphs_.emplace(key, std::move(g)).first->second;
  }

  std::vector<uint32_t> pixels_;
  int w_ = 0, h_ = 0, cx0_ = 0, cy0_ = 0, cx1_ = 0, cy1_ = 0;
  float scale_ = 1;
  std::map<std::tuple<char, float, bool>, Glyph> glyphs_;
};

}  // namespace ui
