// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The pilot card around the menu, and the gamepad binding table.
#include "files.hpp"
#include "input.hpp"
#include "menu.hpp"
#include "pilot_card.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int fail(const char* what) {
  std::fprintf(stderr, "card_test: %s\n", what);
  return 1;
}

pilot_card::Rect placed(ui::Rect m) {
  const float s = 600.f / float(Menu::H);
  const float ox = (1024.f - float(Menu::W) * s) / 2.f;
  const float x0 = ox + m.x * s, y0 = m.y * s;
  const float x1 = ox + (m.x + m.w) * s, y1 = (m.y + m.h) * s;
  return {int(std::floor(x0)), int(std::floor(y0)), int(std::ceil(x1)) - int(std::floor(x0)),
          int(std::ceil(y1)) - int(std::floor(y0))};
}

bool painted(const std::vector<uint32_t>& px, int x, int y, int w, int h, int stride) {
  for (int j = y; j < y + h; ++j)
    for (int i = x; i < x + w; ++i)
      if (px[size_t(j * stride + i)]) return true;
  return false;
}

bool clear(const std::vector<uint32_t>& px, pilot_card::Rect r, int stride) {
  for (int j = r.y + 2; j < r.y + r.h - 2; ++j)
    for (int i = r.x + 2; i < r.x + r.w - 2; ++i)
      if (px[size_t(j * stride + i)]) return false;
  return true;
}

std::vector<uint32_t> card(int w, int h, pilot_card::Rect avoid, const pilot_card::Pad& pad) {
  ui::Canvas canvas;
  canvas.reset(float(w), float(h), 1);
  pilot_card::draw(canvas, w, h, avoid, pad);
  return canvas.pixels();
}

// Ink in one side of a 12px arrow, the same size as a menu glyph.
// side: 0 left, 1 right, 2 top, 3 bottom.
int arrow_ink(const std::vector<uint32_t>& px, int stride, int ix, int iy, int side) {
  const int x0 = side == 1 ? 8 : 0, y0 = side == 3 ? 8 : 0;
  const int rw = side >= 2 ? 12 : 4, rh = side >= 2 ? 4 : 12;
  int n = 0;
  for (int j = 0; j < rh; ++j)
    for (int i = 0; i < rw; ++i)
      if (px[size_t((iy + y0 + j) * stride + ix + x0 + i)] == ui::WHITE) ++n;
  return n;
}

// The SYSTEMS column lays its first four arrows out at a fixed step. toward is
// -1 or +1 on one axis (x right, y down).
bool arrow_points(const std::vector<uint32_t>& px, int stride, int ix, int iy, int toward_x, int toward_y) {
  const int left = arrow_ink(px, stride, ix, iy, 0), right = arrow_ink(px, stride, ix, iy, 1);
  const int top = arrow_ink(px, stride, ix, iy, 2), bottom = arrow_ink(px, stride, ix, iy, 3);
  if (toward_x < 0) return left > right * 2;
  if (toward_x > 0) return right > left * 2;
  if (toward_y < 0) return top > bottom * 2;
  return bottom > top * 2;
}

int bindings() {
  using B = Input::Binding;
  auto is = [](int button, bool lb, bool rb, int view, B::Act act, SDL_Scancode key) {
    const B b = Input::binding(button, lb, rb, view);
    return b.act == act && b.key == key;
  };
  const auto fire = B::Act::Fire, key = B::Act::Key, none = B::Act::None, view = B::Act::View;
  if (!is(SDL_GAMEPAD_BUTTON_SOUTH, false, false, 0, fire, SDL_SCANCODE_UNKNOWN)) return fail("south does not fire");
  if (!is(SDL_GAMEPAD_BUTTON_EAST, false, false, 0, key, SDL_SCANCODE_RETURN)) return fail("east is not the next weapon");
  if (!is(SDL_GAMEPAD_BUTTON_WEST, false, false, 0, key, SDL_SCANCODE_T)) return fail("west does not lock");
  if (!is(SDL_GAMEPAD_BUTTON_NORTH, false, false, 0, key, SDL_SCANCODE_X)) return fail("north does not drop the lock");
  if (!is(SDL_GAMEPAD_BUTTON_DPAD_UP, false, false, 0, key, SDL_SCANCODE_B)) return fail("pad up is not the brakes");
  if (!is(SDL_GAMEPAD_BUTTON_DPAD_DOWN, false, false, 0, key, SDL_SCANCODE_G)) return fail("pad down is not the gear");
  if (!is(SDL_GAMEPAD_BUTTON_DPAD_LEFT, false, false, 0, key, SDL_SCANCODE_F)) return fail("pad left is not the flaps");
  if (!is(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, false, false, 0, key, SDL_SCANCODE_HOME)) return fail("pad right does not level the wings");
  if (!is(SDL_GAMEPAD_BUTTON_LEFT_STICK, false, false, 0, key, SDL_SCANCODE_KP_0)) return fail("left stick click is not chaff");
  if (!is(SDL_GAMEPAD_BUTTON_RIGHT_STICK, false, false, 0, key, SDL_SCANCODE_KP_PERIOD)) return fail("right stick click is not the flare");
  if (!is(SDL_GAMEPAD_BUTTON_DPAD_LEFT, false, true, 0, key, SDL_SCANCODE_1)) return fail("RB+left is not MFD 1");
  if (!is(SDL_GAMEPAD_BUTTON_DPAD_UP, false, true, 0, key, SDL_SCANCODE_2)) return fail("RB+up is not MFD 2");
  if (!is(SDL_GAMEPAD_BUTTON_DPAD_RIGHT, false, true, 0, key, SDL_SCANCODE_3)) return fail("RB+right is not MFD 3");
  if (!is(SDL_GAMEPAD_BUTTON_DPAD_DOWN, false, true, 0, key, SDL_SCANCODE_S)) return fail("RB+down is not stealth");
  if (!is(SDL_GAMEPAD_BUTTON_DPAD_UP, true, false, 0, key, SDL_SCANCODE_B)) return fail("LB changes the D-pad");
  if (!is(SDL_GAMEPAD_BUTTON_SOUTH, true, false, 0, key, SDL_SCANCODE_8)) return fail("LB+south is not the afterburner");
  if (!is(SDL_GAMEPAD_BUTTON_EAST, true, false, 0, key, SDL_SCANCODE_R)) return fail("LB+east is not the radar");
  if (!is(SDL_GAMEPAD_BUTTON_WEST, true, false, 0, view, SDL_SCANCODE_F1)) return fail("LB+west does not start at the front view");
  if (!is(SDL_GAMEPAD_BUTTON_WEST, true, false, 2, view, SDL_SCANCODE_F3)) return fail("LB+west does not walk the views");
  if (!is(SDL_GAMEPAD_BUTTON_WEST, true, false, 4, view, SDL_SCANCODE_F1)) return fail("the view cycle does not wrap");
  if (!is(SDL_GAMEPAD_BUTTON_NORTH, true, false, 0, key, SDL_SCANCODE_H)) return fail("LB+north is not the HUD");
  if (!is(SDL_GAMEPAD_BUTTON_SOUTH, false, true, 0, fire, SDL_SCANCODE_UNKNOWN)) return fail("RB changes the face buttons");
  if (!is(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, false, false, 0, none, SDL_SCANCODE_UNKNOWN)) return fail("LB sends a key on its own");
  if (!is(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true, true, 0, none, SDL_SCANCODE_UNKNOWN)) return fail("RB sends a key on its own");
  if (Input::throttle_direction(0) || Input::throttle_direction(-10000) || Input::throttle_direction(10000))
    return fail("the throttle dead zone is wrong");
  if (Input::throttle_direction(-10001) != 1 || Input::throttle_direction(32767) != -1)
    return fail("the right stick does not raise and lower the throttle");
  if (Input::throttle_level(0) != 0 || Input::throttle_level(10001) != 1 || Input::throttle_level(32767) != 4)
    return fail("the throttle does not speed up away from the centre");
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (bindings()) return 1;

  Menu menu;
  MenuPage page{"F-29", {}};
  for (int i = 0; i < 9; ++i) page.items.push_back({.text = "item"});
  menu.push(std::move(page));
  menu.draw();
  const pilot_card::Rect avoid = placed(menu.panel());
  if (avoid.x < 100 || avoid.y > 40 || avoid.y + avoid.h > 500) return fail("the menu does not leave room below");

  constexpr int W = 1024, H = 600;
  const std::vector<uint32_t> xbox = card(W, H, avoid, {});
  if (!clear(xbox, avoid, W)) return fail("the card draws over the menu");
  if (!painted(xbox, 4, 4, avoid.x - 8, 40, W)) return fail("nothing is left of the menu");
  if (!painted(xbox, avoid.x + avoid.w + 4, 4, W - (avoid.x + avoid.w) - 8, 40, W)) return fail("nothing is right of the menu");
  if (!painted(xbox, avoid.x, avoid.y + avoid.h + 4, avoid.w, H - (avoid.y + avoid.h) - 8, W))
    return fail("nothing is below the menu");

  // Same placement as column(): gap 4, bezel, title bar, then Brakes Gear Flaps Level.
  const int icon_x = avoid.x + avoid.w + 4 + 4 + 6 + 3;
  const int icon_y = 4 + 4 + 20 + 6 + 2;
  if (!arrow_points(xbox, W, icon_x, icon_y, 0, -1)) return fail("the brakes arrow does not point up");
  if (!arrow_points(xbox, W, icon_x, icon_y + 16, 0, 1)) return fail("the gear arrow does not point down");
  if (!arrow_points(xbox, W, icon_x, icon_y + 32, -1, 0)) return fail("the flaps arrow does not point left");
  if (!arrow_points(xbox, W, icon_x, icon_y + 48, 1, 0)) return fail("the level arrow does not point right");

  pilot_card::Pad ps;
  ps.family = pilot_card::Pad::Family::PlayStation;
  ps.south = pilot_card::Pad::Face::Cross;
  ps.east = pilot_card::Pad::Face::Circle;
  ps.west = pilot_card::Pad::Face::Square;
  ps.north = pilot_card::Pad::Face::Triangle;
  const std::vector<uint32_t> play = card(W, H, avoid, ps);
  if (play == xbox) return fail("a PlayStation pad is drawn as an Xbox pad");

  pilot_card::Pad ns;
  ns.family = pilot_card::Pad::Family::Nintendo;
  ns.south = pilot_card::Pad::Face::B;
  ns.east = pilot_card::Pad::Face::A;
  ns.west = pilot_card::Pad::Face::Y;
  ns.north = pilot_card::Pad::Face::X;
  const std::vector<uint32_t> sw = card(W, H, avoid, ns);
  if (sw == xbox) return fail("a Nintendo pad keeps the Xbox letters");

  pilot_card::Pad look;
  look.look = true;
  if (card(W, H, avoid, look) == xbox) return fail("the card does not tell how to look around");

  // In VR the panels have their own pictures, and room for everything.
  using namespace pilot_card;
  for (const bool flight : {true, false}) {
    ui::Canvas canvas;
    canvas.reset(COLUMN_W, COLUMN_H, 1);
    column(canvas, {0, 0, COLUMN_W, COLUMN_H}, look, flight);
    int dim = 0;
    for (int y = int(COLUMN_H) - 60; y < int(COLUMN_H); ++y)
      for (int x = 0; x < int(COLUMN_W); ++x) dim += canvas.pixels()[size_t(y * canvas.w() + x)] == ui::DIM;
    if (dim < 200) return fail("the note does not fit into the column");
  }

  // The card sits in the window, around the emulated picture.
  const auto frame = pilot_card::place(1024, 600, 1024, 600);
  if (frame.w < 1000 || frame.h < 580) return fail("the frame is not the window");
  if (frame.game.y != 0) return fail("the picture does not stay at the top");
  if (frame.game.x < 80 || frame.game.x + frame.game.w > frame.w - 80) return fail("no room beside the picture");
  if (frame.game.y + frame.game.h > frame.h - 80) return fail("no room under the picture");
  if (std::abs(double(frame.game.w) / frame.game.h - 1024.0 / 600.0) > 0.02) return fail("the picture is stretched");
  const std::vector<uint32_t> window = card(frame.w, frame.h, frame.game, {});
  if (!clear(window, frame.game, frame.w)) return fail("the card draws on the picture");
  if (!painted(window, 4, 4, frame.game.x - 8, 40, frame.w)) return fail("nothing is left of the window");
  if (!painted(window, frame.game.x + frame.game.w + 4, 4, frame.w - (frame.game.x + frame.game.w) - 8, 40, frame.w))
    return fail("nothing is right of the window");
  if (!painted(window, frame.game.x, frame.game.y + frame.game.h + 4, frame.game.w, frame.h - (frame.game.y + frame.game.h) - 8, frame.w))
    return fail("nothing is below the picture");
  const auto wide = pilot_card::place(1920, 1080, 1024, 600);
  if (std::abs(double(wide.w) / wide.h - 1920.0 / 1080.0) > 0.02) return fail("the frame does not follow the window");
  if (wide.game.x < 80 || wide.h - (wide.game.y + wide.game.h) < 80) return fail("a wide window has no margin");

  if (argc > 1 && !write_ppm(argv[1], xbox, W, H, 1)) return fail("cannot write the picture");
  if (argc > 2 && !write_ppm(argv[2], play, W, H, 1)) return fail("cannot write the PlayStation picture");
  return 0;
}
