// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "native_view.hpp"

#include "did/exact.hpp"
#include "did/smooth.hpp"
#include "did/specks.hpp"

#include <algorithm>
#include <stdexcept>

namespace {

uint32_t mix(uint32_t a, uint32_t b) { return (a & b) + ((a ^ b) >> 1 & 0x7F7F7F); }

}  // namespace

std::unique_ptr<NativeView> NativeView::create(Computer& machine) {
  return machine.platform() == Platform::Pc ? make_pc_view(machine) : make_amiga_view(machine);
}

void NativeView::configure(const Config& config) {
  if (config.on != config_.on) forget();
  config_ = config;
}

void NativeView::forget() {
  end_hud();
  for (Screen& s : screens_) s.address = 0;
  steps_.clear();
  clock_.stop();
  jolts_ = {};
}

bool NativeView::begin_hud(uint32_t screen) {
  for (Screen& s : screens_) {
    if (s.address != screen || s.finished) continue;
    s.hud_mask.assign(320 * FB_H, 0);
    hud_screen_ = &s;
    return true;
  }
  return false;
}

void NativeView::hud_pixel(int x, int y) {
  if (hud_screen_ && x >= 0 && x < 320 && y >= 0 && y < hud_screen_->height) hud_screen_->hud_mask[size_t(y) * 320 + size_t(x)] = 1;
}

void NativeView::show(uint32_t screen) {
  end_hud();
  for (Screen& s : screens_) {
    if (s.address != screen) continue;
    // Without a new scene, something else is on the screen now.
    if (s.finished) s.address = 0;
    s.finished = true;
  }
}

void NativeView::record(uint32_t screen, std::vector<uint8_t> drawn) {
  // Replaces the last scene in this buffer, or else one that is not displayed.
  const uint32_t shown = shown_screen();
  auto it = std::find_if(screens_.begin(), screens_.end(), [&](const Screen& s) { return s.address == screen; });
  if (it == screens_.end()) it = std::find_if(screens_.begin(), screens_.end(), [](const Screen& s) { return !s.address; });
  if (it == screens_.end()) it = std::find_if(screens_.begin(), screens_.end(), [&](const Screen& s) { return s.address != shown; });
  Screen& s = *it;
  s.address = 0;
  const uint64_t frame = machine_.frame_count() + 1;
  const double now = double(frame);
  bool follows = false;
  did::Frame before;  // the picture until now
  s.hud_mask.assign(320 * FB_H, 0);
  try {
    const did::Guest guest = this->guest();
    const did::Scene scene(guest);
    const did::Viewport view = scene.viewport();
    if (view.max_x != 319 || view.max_y < 0 || view.max_y >= FB_H) return;
    s.height = view.max_y + 1;
    if (drawn.empty()) {
      did::Exact exact(guest, view);
      exact.sky();
      exact.ground_dots();
      scene.draw_tree(exact);
      s.exact = exact.pixels();
    } else {
      if (drawn.size() != size_t(320 * s.height)) return;
      s.exact = std::move(drawn);
    }
    if (!steps_.empty()) before = at(now);
    follows = clock_.add(now, step_length());
    const did::Attitude attitude{exact_angles(), turn_of_step() * clock_.ahead()};
    s.frame = did::record(guest, config_.distance, config_.smooth ? &attitude : nullptr);
    adjust(s.frame);
    s.finished = false;
    s.address = screen;
  } catch (const std::runtime_error&) {
    return;  // Not a scene as expected; the original picture is shown.
  }
  if (!follows) {
    // Goes on from where the picture is now, unless the game has paused.
    const bool paused = steps_.empty() || frame - step_at_ >= 25;
    steps_.clear();
    if (!paused) steps_.push_back({clock_.shown(now), std::move(before)});
  }
  steps_.push_back({clock_.time(), s.frame});
  while (steps_.size() > 2 && steps_[1].time <= clock_.shown(now)) steps_.pop_front();
  step_at_ = frame;
}

did::Frame NativeView::at(double time) const {
  const double shown = clock_.shown(time);
  size_t next = 1;
  while (next < steps_.size() && steps_[next].time <= shown) ++next;
  if (next >= steps_.size()) return steps_.back().frame;
  const Step& a = steps_[next - 1];
  const Step& b = steps_[next];
  return did::interpolate(a.frame, b.frame, std::max(0.0, (shown - a.time) / (b.time - a.time)));
}

bool NativeView::update(double later) {
  if (!config_.on) return false;
  const uint32_t shown = shown_screen();
  const auto it = std::find_if(screens_.begin(), screens_.end(),
                               [&](const Screen& s) { return s.address && s.finished && s.address == shown; });
  if (it == screens_.end()) return false;

  // Where the game shows the colour of its scene, that is not covered.
  overlay_.resize(320 * FB_H);
  hud_.assign(320 * FB_H, 0);
  panel_overlay_.resize(320 * FB_H);
  size_t same = 0;
  const bool has_hud_mask = it->hud_mask.size() == 320 * FB_H;
  for (size_t y = 0; y < FB_H; ++y) {
    const bool inside = y < size_t(it->height);
    const std::array<uint32_t, 16> colours = palette(y);
    for (size_t x = 0; x < 320; ++x) {
      const size_t idx = y * 320 + x;
      // The top byte marks sprites.
      const uint32_t c = machine_.framebuffer()[y * FB_W + 2 * x];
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

  now_ = config_.smooth && !steps_.empty() ? at(double(machine_.frame_count()) + later) : it->frame;
  // The view changes together with what is around it.
  if (now_.view != it->frame.view || now_.cockpit_dir != it->frame.cockpit_dir ||
      now_.viewport.max_y != it->frame.viewport.max_y)
    now_ = it->frame;
  return true;
}

void NativeView::draw(did::Painter& out) const { draw_frame(now_, out); }

void NativeView::draw_frame(const did::Frame& frame, did::Painter& out) const {
  try {
    did::draw(guest(), frame, config_.distance, out, config_.specks);
  } catch (const std::runtime_error&) {
    // A model is gone. The rest of the scene stays as it is.
  }
}

std::array<uint32_t, did::FILLS> NativeView::colours() const {
  std::array<uint32_t, did::FILLS> c;
  const std::array<uint32_t, 16> palette = this->palette(0);
  for (size_t i = 0; i < c.size(); ++i) {
    const did::Fill f = did::FILL[i];
    c[i] = f.even == did::KEEP ? 0x80000000 | palette[f.odd] : 0xFF000000 | mix(palette[f.odd], palette[f.even]);
  }
  return c;
}

const std::vector<uint32_t>* NativeView::picture(int scale) {
  if (scale < 1 || scale > MAX_SCALE) return nullptr;
  did::Smooth scene(now_.viewport, scale, config_.specks, config_.haze);
  draw(scene);
  std::array<uint32_t, 256> colours;
  const std::array<uint32_t, 16> palette = this->palette(0);
  const uint32_t sky = palette[did::SKY];
  for (size_t i = 0; i < 256; ++i) colours[i] = mix(palette[i & 15], palette[i >> 4]);
  const size_t n = size_t(scale), width = 320 * n;
  picture_.resize(width * FB_H * n);
  for (size_t y = 0; y < FB_H * n; ++y)
    for (size_t x = 0; x < width; ++x) {
      const uint32_t over = overlay_[y / n * 320 + x / n];
      const size_t at = y * width + x;
      uint32_t& to = picture_[at];
      to = over ? over & 0xFFFFFF : colours[scene.pixels()[at]];
      if (over) continue;
      if (!scene.shades().empty()) {
        if (int shade = scene.shades()[at]) {
          if (did::is_water(to)) shade = int(127 * did::on_water(shade / 127.0));
          uint32_t c = 0;
          for (int bits = 0; bits < 24; bits += 8) {
            const int v = int(to >> bits & 255);
            c |= uint32_t(v + (shade < 0 ? v : 255 - v) * shade / 127) << bits;
          }
          to = c;
        }
      }
      if (!scene.haze().empty()) {
        if (const int h = scene.haze()[at]) {
          uint32_t c = 0;
          for (int bits = 0; bits < 24; bits += 8) {
            const int a = int(to >> bits & 255), b = int(sky >> bits & 255);
            c |= uint32_t(a + (b - a) * h / 255) << bits;
          }
          to = c;
        }
      }
    }
  return &picture_;
}
