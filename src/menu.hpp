// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The port's own menu, drawn over the game: a stack of pages with items.
#pragma once

#include "font6x12.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct MenuItem {
  std::string text;
  std::function<std::string()> value = {};  // shown on the right
  std::function<void(int)> change = {};     // left (-1) or right (1); select counts as right
  std::function<void()> select = {};
  std::function<void()> remove = {};              // Delete or the gamepad's X
  std::function<const uint32_t*()> picture = {};  // shown while selected, Menu::PIC_W x PIC_H XRGB
};

struct MenuPage {
  std::string title;
  std::vector<MenuItem> items;
  int at = 0;
  std::string hint = {};  // last line, until there is a message
};

class Menu {
public:
  static constexpr int W = 480, H = 360, PIC_W = 160, PIC_H = 100, VISIBLE = 12;
  enum class Key { Up, Down, Left, Right, Select, Back, Delete };
  struct Rect { int x = 0, y = 0, w = 0, h = 0; };

  // The panel drawn by the last draw(), in menu pixels. The pilot card uses
  // the room around it. The panel stays at the top so that room is below.

  bool open() const { return !stack_.empty(); }
  void push(MenuPage page) { stack_.push_back(std::move(page)); message.clear(); }
  void replace(MenuPage page) { if (open()) stack_.back() = std::move(page); else push(std::move(page)); }
  void pop() { if (open()) stack_.pop_back(); }
  void close() { stack_.clear(); }
  std::string message;  // last line, until the next key
  Rect panel() const { return panel_; }

  void key(Key k) {
    if (!open()) return;
    message.clear();
    if (k == Key::Back) { pop(); return; }
    MenuPage& p = stack_.back();
    const int n = int(p.items.size());
    if (n == 0) return;
    switch (k) {
      case Key::Up: p.at = (p.at + n - 1) % n; return;
      case Key::Down: p.at = (p.at + 1) % n; return;
      default: break;
    }
    if (p.at < 0 || p.at >= n) p.at = 0;
    // A copy: the action may close or replace this page.
    const MenuItem item = p.items[size_t(p.at)];
    if (k == Key::Delete) { if (item.remove) item.remove(); return; }
    if (item.change) item.change(k == Key::Left ? -1 : 1);
    else if (item.select && k == Key::Select) item.select();
  }

  // W x H pixels, ARGB with premultiplied alpha.
  const std::vector<uint32_t>& draw() {
    pixels_.assign(size_t(W * H), 0);
    panel_ = {};
    if (!open()) return pixels_;
    const MenuPage& p = stack_.back();
    constexpr int LINE = 16, X = 40, WIDTH = W - 2 * X;
    const int n = int(p.items.size());
    const int shown = std::min(n, VISIBLE);
    const bool pictures = std::any_of(p.items.begin(), p.items.end(), [](const MenuItem& m) { return bool(m.picture); });
    int height = LINE * (shown + 5);
    if (pictures) height = std::max(height, 32 + PIC_H + 24);
    height = std::min(height, H - 16);
    const int top = 8;
    panel_ = {X, top, WIDTH, height};
    fill(X, top, WIDTH, height, 0xD8101828);
    fill(X, top, WIDTH, 22, 0xFF1C3C9C);
    print(X + 10, top + 5, p.title, 0xFFFFFFFF);
    const int at = n ? std::clamp(p.at, 0, n - 1) : 0;
    int first = 0;
    if (n > shown) {
      first = at - shown / 2;
      if (first < 0) first = 0;
      if (first > n - shown) first = n - shown;
    }
    for (int row = 0; row < shown; ++row) {
      const int i = first + row;
      const MenuItem& item = p.items[size_t(i)];
      const int y = top + 32 + row * LINE;
      const bool selected = i == at;
      const uint32_t* from = selected && item.picture ? item.picture() : nullptr;
      const int right = X + WIDTH - 10 - (pictures ? PIC_W + 10 : 0);
      if (selected) fill(X + 4, y - 2, right - X, LINE, 0xFF2C4C80);
      print(X + 10, y, item.text, selected ? 0xFFFFFFFF : 0xFFC8D0DC);
      if (item.value) {
        const std::string v = item.change ? "< " + item.value() + " >" : item.value();
        print(right - int(v.size()) * font6x12::W, y, v, selected ? 0xFFFFE070 : 0xFFA8B4C8);
      }
      if (!from) continue;
      for (int r = 0; r < PIC_H; ++r)
        for (int c = 0; c < PIC_W; ++c) {
          const int x = X + WIDTH - 10 - PIC_W + c, py = top + 32 + r;
          if (py >= 0 && py < H && x >= 0 && x < W) pixels_[size_t(py * W + x)] = 0xFF000000 | (from[r * PIC_W + c] & 0xFFFFFF);
        }
    }
    const std::string line = !message.empty() ? message : p.hint.empty() ? std::string("Arrows, Return, Escape") : p.hint;
    print(X + 10, top + height - 20, line, message.empty() ? 0xFF7888A0 : 0xFFFFE070);
    return pixels_;
  }

private:
  void fill(int x, int y, int w, int h, uint32_t argb) {
    const uint32_t a = argb >> 24;
    uint32_t c = a << 24;
    for (int shift : {0, 8, 16}) c |= ((argb >> shift & 0xFF) * a / 255) << shift;
    for (int j = std::max(y, 0); j < std::min(y + h, H); ++j) std::fill_n(pixels_.begin() + j * W + x, w, c);
  }
  void print(int x, int y, const std::string& text, uint32_t argb) {
    using namespace font6x12;
    for (char ch : text) {
      const int g = ch >= 32 && ch < 127 ? ch - 32 : '?' - 32;
      for (int j = 0; j < font6x12::H; ++j)
        for (int i = 0; i < font6x12::W; ++i)
          if ((glyphs[g * 12 + j] >> (5 - i) & 1) && x + i < Menu::W && y + j >= 0 && y + j < Menu::H) pixels_[size_t((y + j) * Menu::W + x + i)] = argb;
      x += font6x12::W;
    }
  }

  std::vector<MenuPage> stack_;
  std::vector<uint32_t> pixels_;
  Rect panel_{};
};
