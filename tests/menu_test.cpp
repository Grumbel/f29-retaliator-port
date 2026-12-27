// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The menu's pages: an empty one, a list longer than the page, and a picture.
#include "menu.hpp"

#include <cstdio>
#include <string>

namespace {

int fail(const char* what) {
  std::fprintf(stderr, "menu_test: %s\n", what);
  return 1;
}

bool has(const std::vector<uint32_t>& pixels, uint32_t color) {
  for (uint32_t c : pixels)
    if (c == color) return true;
  return false;
}

}  // namespace

int main() {
  Menu menu;
  menu.push({"LOAD", {}});
  menu.key(Menu::Key::Up);
  menu.key(Menu::Key::Down);
  menu.key(Menu::Key::Select);
  menu.key(Menu::Key::Delete);
  if (!menu.open()) return fail("an empty page closed itself");
  menu.message = "There are no savestates";
  const auto& empty = menu.draw();
  if (empty.size() != size_t(Menu::W * Menu::H) || !has(empty, 0xFF1C3C9C)) return fail("empty page is not drawn");
  const Menu::Rect panel = menu.panel();
  if (panel.x != 40 || panel.y != 8 || panel.w != 400 || panel.h <= 0 || panel.y + panel.h >= Menu::H)
    return fail("the panel is not kept at the top");
  menu.key(Menu::Key::Back);
  if (menu.open()) return fail("Back did not close the only page");

  int removed = 0;
  MenuPage page{"SAVE", {}};
  page.items.push_back({.text = "New save"});
  page.items.push_back({.text = "2026-12-25 21:14", .remove = [&] { ++removed; }});
  menu.push(std::move(page));
  menu.key(Menu::Key::Down);
  menu.key(Menu::Key::Delete);
  if (removed != 1) return fail("Delete did not remove the selected state");
  menu.key(Menu::Key::Up);
  menu.key(Menu::Key::Delete);
  if (removed != 1) return fail("Delete removed New save");

  MenuPage long_page{"SAVE", {}};
  for (int i = 0; i < 20; ++i) long_page.items.push_back({.text = "item " + std::to_string(i)});
  menu.close();
  menu.push(std::move(long_page));
  menu.key(Menu::Key::Up);
  if (!menu.open()) return fail("Up closed the menu");
  const auto& scrolled = menu.draw();
  if (!has(scrolled, 0xFF1C3C9C) || !has(scrolled, 0xFF2C4C80)) return fail("a long list scrolls off the page");

  uint32_t picture[Menu::PIC_W * Menu::PIC_H] = {};
  picture[0] = 0x112233;
  MenuPage shots{"LOAD", {}};
  shots.items.push_back({.text = "first"});
  shots.items.push_back({.text = "second", .picture = [&] { return picture; }});
  menu.close();
  menu.push(std::move(shots));
  if (has(menu.draw(), 0xFF112233)) return fail("a picture is shown before it is selected");
  menu.key(Menu::Key::Down);
  if (!has(menu.draw(), 0xFF112233)) return fail("the selected state has no picture");
  menu.key(Menu::Key::Down);
  if (has(menu.draw(), 0xFF112233)) return fail("the picture stays after moving on");
  return 0;
}
