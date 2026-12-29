// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The port's own menu, drawn over the game: a stack of pages with items.
#pragma once

#include "ui.hpp"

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
  static constexpr int W = 480, H = 360, PIC_W = 160, PIC_H = 100, VISIBLE = 15;
  enum class Key { Up, Down, Left, Right, Select, Back, Delete };
  bool open() const { return !stack_.empty(); }
  void push(MenuPage page) { stack_.push_back(std::move(page)); message.clear(); }
  void replace(MenuPage page) { if (open()) stack_.back() = std::move(page); else push(std::move(page)); }
  void pop() { if (open()) stack_.pop_back(); }
  void close() { stack_.clear(); }
  std::string message;  // last line, until the next key
  // Where the last draw() put the panel, in units. It stays at the top.
  ui::Rect panel() const { return panel_; }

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

  // W x H units, each `scale` pixels wide.
  const ui::Canvas& draw(float scale = 1) {
    canvas_.reset(W, H, scale);
    panel_ = {};
    if (!open()) return canvas_;
    const MenuPage& p = stack_.back();
    constexpr float LINE = 17, X = 40, TOP = 6, WIDTH = W - 2 * X, FOOT = 22, TEXT = ui::Canvas::TEXT;
    constexpr float ABOVE = ui::Canvas::BORDER + ui::Canvas::BAR + 7;  // from the top of the panel to the items
    const int n = int(p.items.size());
    const int shown = std::min(n, VISIBLE);
    const bool pictures = std::any_of(p.items.begin(), p.items.end(), [](const MenuItem& m) { return bool(m.picture); });
    float height = LINE * float(std::max(shown, 1));
    if (pictures) height = std::max(height, PIC_H + 4.f);
    panel_ = {X, TOP, WIDTH, ABOVE + height + 5 + FOOT + ui::Canvas::BORDER};
    const ui::Rect in = canvas_.screen(panel_);
    canvas_.title(in, p.title);

    const int at = n ? std::clamp(p.at, 0, n - 1) : 0;
    const int first = std::clamp(at - shown / 2, 0, n - shown);
    const float left = in.x + 8, top = panel_.y + ABOVE;
    const float right = in.x + in.w - 10 - (pictures ? PIC_W + 12.f : 0);
    for (int row = 0; row < shown; ++row) {
      const int i = first + row;
      const MenuItem& item = p.items[size_t(i)];
      const float y = top + float(row) * LINE, text_y = y + (LINE - TEXT) / 2;
      const bool selected = i == at;
      if (selected) {
        canvas_.fill({in.x + 2, y, right + 4 - in.x, LINE}, ui::SELECTED);
        canvas_.fill({in.x + 2, y, 2, LINE}, ui::AMBER);
      }
      // Two spaces make it part of the item above.
      const size_t indent = std::min(item.text.find_first_not_of(' '), item.text.size());
      canvas_.text(left + 6.f * float(indent), text_y, item.text.substr(indent), selected ? ui::WHITE : ui::GREEN);
      if (item.value) {
        const std::string value = item.value();
        const float arrows = item.change ? 12 : 0;
        const float x = right - arrows - canvas_.text_width(value);
        canvas_.text(x, text_y, value, selected || item.change ? ui::AMBER : ui::DIM);
        if (item.change && selected) {
          arrow(x - 9, text_y + TEXT / 2, -4, 0);
          arrow(right - 5, text_y + TEXT / 2, 4, 0);
        }
      }
      if (selected && item.picture)
        if (const uint32_t* from = item.picture()) picture(from, in.x + in.w - 10 - PIC_W, top + 2);
    }
    // There is more above or below.
    if (first > 0) arrow(in.x + in.w - 5, top + 5, 0, -3);
    if (first + shown < n) arrow(in.x + in.w - 5, top + LINE * float(shown) - 5, 0, 3);

    const float foot = in.y + in.h - FOOT;
    canvas_.fill({in.x + 8, foot, in.w - 16, 1}, ui::LINE);
    const std::string line = !message.empty() ? message : p.hint.empty() ? std::string("Arrows, Return, Escape") : p.hint;
    canvas_.text(left, foot + 8, line, message.empty() ? ui::DIM : ui::AMBER);
    return canvas_;
  }

private:
  // A tip at (dx, dy) from the middle.
  void arrow(float x, float y, float dx, float dy) {
    canvas_.line(x - dx / 2 - dy, y - dy / 2 - dx, x + dx / 2, y + dy / 2, 1.5f, ui::AMBER);
    canvas_.line(x - dx / 2 + dy, y - dy / 2 + dx, x + dx / 2, y + dy / 2, 1.5f, ui::AMBER);
  }
  void picture(const uint32_t* from, float x, float y) {
    canvas_.fill(ui::Rect{x, y, PIC_W, PIC_H}.inset(-1), ui::BEZEL);
    for (int r = 0; r < PIC_H; ++r)
      for (int c = 0; c < PIC_W; ++c)
        canvas_.fill({x + float(c), y + float(r), 1, 1}, 0xFF000000 | from[r * PIC_W + c]);
  }

  std::vector<MenuPage> stack_;
  ui::Canvas canvas_;
  ui::Rect panel_{};
};
