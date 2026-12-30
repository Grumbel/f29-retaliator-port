// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Where the Amiga version draws its 3D scenes. Its memory is read as it is.
#include "amiga/machine.hpp"
#include "native_view.hpp"

#include <cmath>

namespace {

constexpr double EXPLOSION_FELT = 75;  // how far; 4 feet each, as the HUD counts them

constexpr uint32_t BEFORE_TREE = 0x8232;   // the scene is ready to be drawn
constexpr uint32_t HUD_START = 0x162BE;    // HUD symbology inside $1624c
constexpr uint32_t HUD_END = 0x8418;       // right after jsr $1624c returns
constexpr uint32_t SWAP_BUFFERS = 0x8518;
constexpr uint32_t DRAWN_SCREEN = 0x10FD4;
constexpr uint32_t PLAY_SOUND = 0x2B50E;   // d0 is its number
constexpr uint32_t EXPLODE = 0x24BE2;      // at d1, d2, d3
constexpr uint32_t PLANE_AT = 0x119D6;     // three longs

uint32_t rgb(uint16_t c) { return uint32_t((c & 0xF00) << 8 | (c & 0xF0) << 4 | (c & 0xF)) * 17; }

class AmigaView final : public NativeView, public amiga::Observer {
public:
  explicit AmigaView(amiga::Machine& machine) : NativeView(machine), m_(machine) {
    m_.add_observer(this);
    for (uint32_t at : {BEFORE_TREE, HUD_START, HUD_END, SWAP_BUFFERS, PLAY_SOUND, EXPLODE}) m_.hook(this, at);
  }
  ~AmigaView() override { stop_hud_watch(); }

  void forget() override {
    stop_hud_watch();
    NativeView::forget();
  }
  Flight flight() const override {
    const auto word = [this](uint32_t at) { return int16_t(m_.read16(at)); };
    Flight f;
    f.g = float(word(0x13128)) / 10;
    f.speed = float(word(0x13142));
    f.burner = word(0x11AE8);
    f.stall = word(0x13136);
    f.ground = word(PLANE_AT + 4) >= -22;  // the HUD's altitude is 0 at -21
    return f;
  }
  did::Guest guest() const override { return did::Guest(m_.ram, m_.ram_size); }

  void execute(amiga::Machine& m, uint32_t pc) override {
    if (!on()) return;
    // Other parts of the game are loaded to the same addresses.
    if (pc == BEFORE_TREE) {
      stop_hud_watch();
      if (m.read32(pc) == 0x4EB90000 && m.read16(pc + 4) == 0xA764 && m.read32(0xA764) == 0x203AFF68)
        record(m.read32(0x119AC));
    } else if (pc == HUD_START) {
      if (m.read32(pc) != 0x4A790001 || m.read16(pc + 4) != 0x6C10) return;
      const uint32_t screen = m.read32(DRAWN_SCREEN);
      if (!begin_hud(screen)) return;
      hud_base_ = m.watch_start = screen;
      m.watch_size = 32000;  // four planes
    } else if (pc == HUD_END) {
      stop_hud_watch();
    } else if (pc == SWAP_BUFFERS && m.read32(pc) == 0x20390001 && m.read16(pc + 4) == 0x0FD4) {
      stop_hud_watch();
      show(m.read32(DRAWN_SCREEN));
    } else if (pc == PLAY_SOUND && m.read32(pc) == 0x610000AA) {
      switch (m.cpu.d[0] & 0xFFFF) {
        case 2: jolts_.cannon = true; break;
        case 4: jolts_.add(.35f); break;  // a missile leaves
      }
    } else if (pc == EXPLODE && m.read32(pc) == 0x2F09227A) {
      double square = 0;
      for (uint32_t i = 0; i < 3; ++i) {
        const double d = (double(int32_t(m.cpu.d[1 + i])) - double(int32_t(m.read32(PLANE_AT + 4 * i)))) / 65536;
        square += d * d;
      }
      jolts_.add(float(.9 * std::exp(-std::sqrt(square) / EXPLOSION_FELT)));
    }
  }

  void memory_write(uint32_t addr, uint16_t opaque) override {
    if (!hud_base_ || !opaque || addr < hud_base_ || addr - hud_base_ >= 32000) return;
    const uint32_t in_plane = (addr - hud_base_) % 8000;
    const int x = int(in_plane % 40 / 2) * 16, y = int(in_plane / 40);
    for (int b = 0; b < 16; ++b)
      if (opaque >> (15 - b) & 1) hud_pixel(x + b, y);
  }

private:
  uint32_t shown_screen() const override { return m_.lines()[0].plane0; }
  std::array<uint32_t, 16> palette(size_t y) const override {
    std::array<uint32_t, 16> c;
    for (size_t i = 0; i < 16; ++i) c[i] = rgb(m_.lines()[y].palette[i]);
    return c;
  }

  void stop_hud_watch() {
    if (!hud_base_) return;
    m_.watch_size = 0;
    hud_base_ = 0;
    end_hud();
  }

  amiga::Machine& m_;
  uint32_t hud_base_ = 0;
};

}  // namespace

std::unique_ptr<NativeView> make_amiga_view(Computer& machine) {
  return std::make_unique<AmigaView>(dynamic_cast<amiga::Machine&>(machine));
}
