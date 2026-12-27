// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "native_view.hpp"

#include "did/exact.hpp"
#include "did/smooth.hpp"

#include <algorithm>
#include <stdexcept>

namespace {

constexpr uint32_t BEFORE_TREE = 0x8232;   // the scene is ready to be drawn
constexpr uint32_t SWAP_BUFFERS = 0x8518;
constexpr uint32_t DRAWN_SCREEN = 0x10FD4;

uint32_t rgb(uint16_t c) { return uint32_t((c & 0xF00) << 8 | (c & 0xF0) << 4 | (c & 0xF)) * 17; }
uint32_t mix(uint32_t a, uint32_t b) { return (a & b) + ((a ^ b) >> 1 & 0x7F7F7F); }

}  // namespace

NativeView::NativeView(amiga::Machine& machine) : m_(machine) {
  m_.add_observer(this);
  m_.hook(this, BEFORE_TREE);
  m_.hook(this, SWAP_BUFFERS);
}

void NativeView::set_scale(int scale) {
  scale = std::clamp(scale, 0, MAX_SCALE);
  if (scale == scale_) return;
  scale_ = scale;
  forget();
}

void NativeView::forget() {
  for (Scene& s : scenes_) s.screen = 0;
}

void NativeView::execute(amiga::Machine& m, uint32_t pc) {
  if (!scale_) return;
  // Other parts of the game are loaded to the same addresses.
  if (pc == BEFORE_TREE) {
    if (m.read32(pc) == 0x4EB90000 && m.read16(pc + 4) == 0xA764 && m.read32(0xA764) == 0x203AFF68) draw(m.read32(0x119AC));
  } else if (m.read32(pc) == 0x20390001 && m.read16(pc + 4) == 0x0FD4) {
    const uint32_t screen = m.read32(DRAWN_SCREEN);
    for (Scene& s : scenes_) {
      if (s.screen != screen) continue;
      // Without a new scene, something else is on the screen now.
      if (s.finished) s.screen = 0;
      s.finished = true;
    }
  }
}

void NativeView::draw(uint32_t screen) {
  // Replaces the last scene in this buffer, or else the one not displayed.
  const uint32_t shown = m_.lines()[0].plane0;
  Scene& s = scenes_[scenes_[1].screen == screen || (scenes_[0].screen != screen && scenes_[0].screen == shown)];
  s.screen = 0;
  try {
    const did::Guest guest(m_.ram, m_.ram_size);
    const did::Scene scene(guest);
    const did::Viewport view = scene.viewport();
    if (view.max_x != 319 || view.max_y < 0 || view.max_y >= amiga::FB_H) return;
    did::Exact exact(guest, view);
    did::Smooth smooth(guest, view, scale_);
    auto all = [&](auto& out) { out.sky(); out.ground_dots(); scene.draw_tree(out); };
    all(exact);
    all(smooth);
    s.exact = exact.pixels();
    s.smooth = smooth.pixels();
    s.height = exact.height();
    s.finished = false;
    s.screen = screen;
  } catch (const std::runtime_error&) {
    // Not a scene as expected; the original picture is shown.
  }
}

const std::vector<uint32_t>* NativeView::picture() {
  if (!scale_) return nullptr;
  const auto& lines = m_.lines();
  const auto it = std::find_if(scenes_.begin(), scenes_.end(),
                               [&](const Scene& s) { return s.screen && s.finished && s.screen == lines[0].plane0; });
  if (it == scenes_.end()) return nullptr;

  const size_t scale = size_t(scale_), width = 320 * scale;
  picture_.resize(width * size_t(height()));
  std::array<uint32_t, 256> colours{};
  const std::array<uint16_t, 32>* palette = nullptr;
  size_t same = 0;
  for (size_t y = 0; y < amiga::FB_H; ++y) {
    const bool inside = y < size_t(it->height);
    if (inside && (!palette || *palette != lines[y].palette)) {
      palette = &lines[y].palette;
      for (size_t i = 0; i < 256; ++i) colours[i] = mix(rgb((*palette)[i & 15]), rgb((*palette)[i >> 4]));
    }
    const uint32_t* shown = &m_.framebuffer()[y * amiga::FB_W];
    for (size_t x = 0; x < 320; ++x) {
      const uint32_t c = shown[2 * x];
      uint32_t* out = &picture_[y * scale * width + x * scale];
      // The top byte marks sprites.
      if (inside && c == colours[it->exact[y * 320 + x] * 17u]) {
        ++same;
        const uint8_t* in = &it->smooth[y * scale * width + x * scale];
        for (size_t j = 0; j < scale; ++j)
          for (size_t i = 0; i < scale; ++i) out[j * width + i] = colours[in[j * width + i]];
      } else {
        for (size_t j = 0; j < scale; ++j) std::fill_n(out + j * width, scale, c & 0xFFFFFF);
      }
    }
  }
  // Mostly something else: the game shows another picture.
  return same * 2 >= it->exact.size() ? &picture_ : nullptr;
}
