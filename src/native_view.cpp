// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "native_view.hpp"

#include "did/exact.hpp"
#include "did/smooth.hpp"

#include <algorithm>
#include <stdexcept>

namespace {

constexpr uint32_t BEFORE_TREE = 0x8232;   // the scene is ready to be drawn
constexpr uint32_t HUD_START = 0x162BE;    // HUD symbology inside $1624c
constexpr uint32_t HUD_END = 0x8418;       // right after jsr $1624c returns
constexpr uint32_t SWAP_BUFFERS = 0x8518;
constexpr uint32_t DRAWN_SCREEN = 0x10FD4;

uint32_t rgb(uint16_t c) { return uint32_t((c & 0xF00) << 8 | (c & 0xF0) << 4 | (c & 0xF)) * 17; }
uint32_t mix(uint32_t a, uint32_t b) { return (a & b) + ((a ^ b) >> 1 & 0x7F7F7F); }

}  // namespace

NativeView::NativeView(amiga::Machine& machine) : m_(machine) {
  m_.add_observer(this);
  m_.hook(this, BEFORE_TREE);
  m_.hook(this, HUD_START);
  m_.hook(this, HUD_END);
  m_.hook(this, SWAP_BUFFERS);
}

NativeView::~NativeView() { stop_hud_watch(); }

void NativeView::stop_hud_watch() {
  if (!hud_screen_) return;
  m_.watch_size = 0;
  hud_screen_ = nullptr;
  hud_base_ = 0;
}

void NativeView::configure(const Config& config) {
  if (config.on != config_.on) forget();
  config_ = config;
}

void NativeView::forget() {
  stop_hud_watch();
  for (Screen& s : screens_) s.address = 0;
  moving_ = false;
}

void NativeView::execute(amiga::Machine& m, uint32_t pc) {
  if (!config_.on) return;
  // Other parts of the game are loaded to the same addresses.
  if (pc == BEFORE_TREE) {
    stop_hud_watch();
    if (m.read32(pc) == 0x4EB90000 && m.read16(pc + 4) == 0xA764 && m.read32(0xA764) == 0x203AFF68)
      record(m.read32(0x119AC));
  } else if (pc == HUD_START) {
    if (m.read32(pc) == 0x4A790001 && m.read16(pc + 4) == 0x6C10) {
      const uint32_t screen = m.read32(DRAWN_SCREEN);
      for (Screen& s : screens_) {
        if (s.address != screen || s.finished) continue;
        s.hud_mask.assign(320 * amiga::FB_H, 0);
        hud_screen_ = &s;
        hud_base_ = screen;
        // Watch planes 0..3 (4 * 8000 = 32000 bytes) of the drawn screen.
        m.watch_start = screen;
        m.watch_size = 32000;
        break;
      }
    }
  } else if (pc == HUD_END) {
    stop_hud_watch();
  } else if (pc == SWAP_BUFFERS && m.read32(pc) == 0x20390001 && m.read16(pc + 4) == 0x0FD4) {
    stop_hud_watch();
    const uint32_t screen = m.read32(DRAWN_SCREEN);
    for (Screen& s : screens_) {
      if (s.address != screen) continue;
      // Without a new scene, something else is on the screen now.
      if (s.finished) s.address = 0;
      s.finished = true;
    }
  }
}

void NativeView::memory_write(uint32_t addr, uint16_t opaque) {
  if (!hud_screen_ || !opaque || addr < hud_base_) return;
  const uint32_t off = addr - hud_base_;
  if (off >= 32000) return;
  const uint32_t in_plane = off % 8000;
  const int y = int(in_plane / 40);
  if (y >= hud_screen_->height) return;
  const int x0 = int((in_plane % 40) / 2) * 16;
  if (x0 + 16 > 320) return;
  uint8_t* row = &hud_screen_->hud_mask[size_t(y) * 320 + size_t(x0)];
  for (int b = 0; b < 16; ++b)
    if (opaque >> (15 - b) & 1) row[b] = 1;
}

void NativeView::record(uint32_t screen) {
  // Replaces the last scene in this buffer, or else the one not displayed.
  const uint32_t shown = m_.lines()[0].plane0;
  Screen& s = screens_[screens_[1].address == screen || (screens_[0].address != screen && screens_[0].address == shown)];
  s.address = 0;
  s.hud_mask.assign(320 * amiga::FB_H, 0);
  try {
    const did::Guest guest(m_.ram, m_.ram_size);
    const did::Scene scene(guest);
    const did::Viewport view = scene.viewport();
    if (view.max_x != 319 || view.max_y < 0 || view.max_y >= amiga::FB_H) return;
    did::Exact exact(guest, view);
    exact.sky();
    exact.ground_dots();
    scene.draw_tree(exact);
    s.exact = exact.pixels();
    s.height = exact.height();
    s.frame = did::record(guest, config_.distance, config_.smooth);
    s.finished = false;
    s.address = screen;
  } catch (const std::runtime_error&) {
    return;  // Not a scene as expected; the original picture is shown.
  }
  // Goes on from where the picture is now.
  const uint64_t frame = m_.frame_count() + 1;
  if (moving_ && frame - step_at_ < 25) {
    from_ = at(double(frame));
    step_length_ += (double(std::max<uint64_t>(1, frame - step_at_)) - step_length_) / 4;
  } else {
    from_ = s.frame;
  }
  to_ = s.frame;
  step_at_ = frame;
  moving_ = true;
}

did::Frame NativeView::at(double time) const {
  return did::interpolate(from_, to_, std::clamp((time - double(step_at_)) / step_length_, 0.0, 1.0));
}

bool NativeView::update(double later) {
  if (!config_.on) return false;
  const auto& lines = m_.lines();
  const auto it = std::find_if(screens_.begin(), screens_.end(),
                               [&](const Screen& s) { return s.address && s.finished && s.address == lines[0].plane0; });
  if (it == screens_.end()) return false;

  // Where the game shows the colour of its scene, that is not covered.
  overlay_.resize(320 * amiga::FB_H);
  hud_.assign(320 * amiga::FB_H, 0);
  panel_overlay_.resize(320 * amiga::FB_H);
  size_t same = 0;
  const bool has_hud_mask = it->hud_mask.size() == 320 * amiga::FB_H;
  for (size_t y = 0; y < amiga::FB_H; ++y) {
    const bool inside = y < size_t(it->height);
    std::array<uint32_t, 16> colours;
    for (size_t i = 0; i < 16; ++i) colours[i] = rgb(lines[y].palette[i]);
    for (size_t x = 0; x < 320; ++x) {
      const size_t idx = y * 320 + x;
      // The top byte marks sprites.
      const uint32_t c = m_.framebuffer()[y * amiga::FB_W + 2 * x];
      const bool scene = inside && c == colours[it->exact[idx]];
      same += scene;
      const uint32_t px = scene ? 0 : c | 0xFF000000;
      overlay_[idx] = px;
      const bool is_hud = inside && has_hud_mask && it->hud_mask[idx] != 0;
      if (is_hud) {
        hud_[idx] = c | 0xFF000000;
        panel_overlay_[idx] = 0;
      } else {
        panel_overlay_[idx] = px;
      }
    }
  }
  // Mostly something else: the game shows another picture.
  if (same * 2 < it->exact.size()) return false;

  now_ = config_.smooth && moving_ ? at(double(m_.frame_count()) + later) : it->frame;
  // The view changes together with what is around it.
  if (now_.view != it->frame.view || now_.cockpit_dir != it->frame.cockpit_dir ||
      now_.viewport.max_y != it->frame.viewport.max_y)
    now_ = it->frame;
  return true;
}

void NativeView::draw(did::Painter& out) const { draw_frame(now_, out); }

void NativeView::draw_frame(const did::Frame& frame, did::Painter& out) const {
  try {
    did::draw(did::Guest(m_.ram, m_.ram_size), frame, config_.distance, out);
  } catch (const std::runtime_error&) {
    // A model is gone. The rest of the scene stays as it is.
  }
}

std::array<uint32_t, did::FILLS> NativeView::colours() const {
  std::array<uint32_t, did::FILLS> c;
  const auto& palette = m_.lines()[0].palette;
  for (size_t i = 0; i < c.size(); ++i) {
    const did::Fill f = did::FILL[i];
    c[i] = f.even == did::KEEP ? 0x80000000 | rgb(palette[f.odd]) : 0xFF000000 | mix(rgb(palette[f.odd]), rgb(palette[f.even]));
  }
  return c;
}

const std::vector<uint32_t>* NativeView::picture(int scale) {
  if (scale < 1 || scale > MAX_SCALE) return nullptr;
  did::Smooth scene(now_.viewport, scale);
  draw(scene);
  std::array<uint32_t, 256> colours;
  const auto& palette = m_.lines()[0].palette;
  for (size_t i = 0; i < 256; ++i) colours[i] = mix(rgb(palette[i & 15]), rgb(palette[i >> 4]));
  const size_t n = size_t(scale), width = 320 * n;
  picture_.resize(width * amiga::FB_H * n);
  for (size_t y = 0; y < amiga::FB_H * n; ++y)
    for (size_t x = 0; x < width; ++x) {
      const uint32_t over = overlay_[y / n * 320 + x / n];
      picture_[y * width + x] = over ? over & 0xFFFFFF : colours[scene.pixels()[y * width + x]];
    }
  return &picture_;
}
