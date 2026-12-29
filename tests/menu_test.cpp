// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The menu's pages: an empty one, a list longer than the page, and a picture.
#include "error_page.hpp"
#include "menu.hpp"

#include <cstdio>
#include <string>

namespace {

int fail(const char* what) {
  std::fprintf(stderr, "menu_test: %s\n", what);
  return 1;
}

bool has(const ui::Canvas& canvas, uint32_t color) {
  for (uint32_t c : canvas.pixels())
    if (c == color) return true;
  return false;
}

// The strokes stay on the grid, and letters are not mistaken for each other.
int font() {
  namespace f = stroke_font;
  for (char c = 33; c < 127; ++c) {
    const std::string_view g = f::glyph(c);
    if (g.empty()) return fail("a letter is missing");
    for (size_t i = 0; i < g.size(); i += g[i] == ' ' ? 1 : 2) {
      if (g[i] == ' ') continue;
      if (i + 1 >= g.size() || f::digit(g[i]) < 0 || f::digit(g[i]) > 10 || f::digit(g[i + 1]) < 0 ||
          f::digit(g[i + 1]) > f::CAP + f::DESCENT)
        return fail("a letter leaves the grid");
    }
    for (char d = 33; d < c; ++d)
      if (f::glyph(d) == g && !(d == '0' && c == 'O')) return fail("two letters are the same");
  }
  ui::Canvas canvas;
  for (float scale : {.625f, 1.f, 1.37f, 2.5f}) {
    canvas.reset(100, 20, scale);
    const float drawn = canvas.text(2, 2, "Retaliator 29", ui::GREEN);
    if (drawn != canvas.text_width("Retaliator 29")) return fail("text is not as wide as measured");
    if (drawn < 60 || drawn > 100) return fail("the width of text depends on the scale");
    if (canvas.text_width("0123456789") != canvas.text_width("1111111111")) return fail("digits differ in width");
    if (!has(canvas, ui::GREEN)) return fail("strokes are not sharp");
  }
  return 0;
}

// Long paths and other alphabets stay on the page, at any size of the window.
int errors() {
  ui::Canvas canvas;
  canvas.reset(400, 200, 1);
  const std::string path(300, 'm');
  const auto lines = error_page::wrap(canvas, "a b\n\n" + path + " end", 100);
  if (lines.size() < 5 || lines[0] != "a b" || !lines[1].empty()) return fail("wrong line breaks");
  std::string joined;
  for (const std::string& line : lines) {
    if (canvas.text_width(line) > 100) return fail("a line is too wide");
    joined += line;
  }
  if (joined.find(path) == std::string::npos) return fail("a cut word lost letters");
  if (error_page::printable("\xC3\xBC/x\t") != "?/x?") return fail("UTF-8 is not replaced by letter");
  for (const auto& [w, h] : {std::pair{1024, 600}, {640, 480}, {200, 900}, {1, 1}}) {
    error_page::draw(canvas, w, h, "TITLE", path, "quit");
    if (canvas.w() != w || canvas.h() != h) return fail("the error does not fill the window");
  }
  return 0;
}

}  // namespace

int main() {
  if (font() || errors()) return 1;
  Menu menu;
  menu.push({"LOAD", {}});
  menu.key(Menu::Key::Up);
  menu.key(Menu::Key::Down);
  menu.key(Menu::Key::Select);
  menu.key(Menu::Key::Delete);
  if (!menu.open()) return fail("an empty page closed itself");
  menu.message = "There are no savestates";
  const auto& empty = menu.draw();
  if (empty.w() != Menu::W || empty.h() != Menu::H || !has(empty, ui::TITLE)) return fail("empty page is not drawn");
  const ui::Rect panel = menu.panel();
  if (panel.x != 40 || panel.y != 6 || panel.w != 400 || panel.h <= 0 || panel.y + panel.h >= Menu::H)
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
  if (!has(scrolled, ui::TITLE) || !has(scrolled, ui::SELECTED)) return fail("a long list scrolls off the page");

  if (menu.panel().y + menu.panel().h > Menu::H) return fail("a long list leaves the picture");
  const auto& large = menu.draw(2.5f);
  if (large.w() != Menu::W * 5 / 2 || large.h() != Menu::H * 5 / 2) return fail("the menu does not follow the scale");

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
