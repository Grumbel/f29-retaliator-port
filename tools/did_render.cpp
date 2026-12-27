// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Draws the scenes of the running game natively and compares each pixel with
// what the game has drawn itself. See docs/rendering.md.
#include "did/exact.hpp"
#include "did/smooth.hpp"
#include "disk_store.hpp"
#include "slots.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <stdexcept>
#include <string>

namespace {

constexpr uint32_t TREE = 0xA764;

// What both have drawn; the original goes to 4 bitplanes at $119ac.
class Comparison {
public:
  std::string dump;  // prefix for pictures of differing scenes
  unsigned differing = 0;
  uint64_t pixels = 0, wrong = 0;
  std::map<std::string, unsigned> primitives;  // reached by the model programs

  void check(amiga::Machine& m, const did::Exact& native, const std::string& name) {
    const uint32_t screen = m.read32(0x119AC);
    const int w = native.width(), h = native.height();
    unsigned bad = 0;
    int first_x = 0, first_y = 0;
    std::vector<uint8_t> original;
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const uint32_t a = screen + uint32_t(y * 40 + x / 8);
        uint8_t c = 0;
        for (uint32_t p = 0; p < 4; ++p) c |= uint8_t((m.read8(a + 8000 * p) >> (7 - x % 8) & 1) << p);
        original.push_back(c);
        if (c != native.pixels()[size_t(y * w + x)] && !bad++) { first_x = x; first_y = y; }
      }
    pixels += original.size();
    wrong += bad;
    if (!bad) return;
    ++differing;
    printf("%s: %u pixels differ, the first at %d,%d\n", name.c_str(), bad, first_x, first_y);
    if (dump.empty()) return;
    // The original, the native picture and the difference below each other.
    FILE* f = fopen((dump + std::to_string(differing) + ".pgm").c_str(), "wb");
    if (!f) return;
    fprintf(f, "P5\n%d %d\n255\n", w, 3 * h);
    for (uint8_t c : original) fputc(c * 17, f);
    for (uint8_t c : native.pixels()) fputc(c * 17, f);
    for (size_t i = 0; i < original.size(); ++i) fputc(original[i] == native.pixels()[i] ? 0 : 255, f);
    fclose(f);
  }
};

// Passes everything on and counts it.
struct Counter {
  did::Exact& out;
  std::map<std::string, unsigned>& count;
  bool near = false;

  void begin(const did::Mesh& m) { near = m.near; ++count[near ? "near mesh" : "mesh"]; out.begin(m); }
  bool turned_away(const int* v) { return out.turned_away(v); }
  void polygon(int style, const int* v, int n) { ++count["fill " + std::to_string(style)]; out.polygon(style, v, n); }
  void line(int c, int a, int b) { ++count[near ? "near line" : "line"]; out.line(c, a, b); }
  void circle(int style, int c, int32_t scale) { ++count[near ? "near circle" : "circle"]; out.circle(style, c, scale); }
  void point(int c, did::Vec at, bool large) { ++count[large ? "large point" : "point"]; out.point(c, at, large); }
  void sprite(const did::Sprite& s, did::Vec at) { ++count["sprite"]; out.sprite(s, at); }
};

class Compare final : public amiga::Observer {
public:
  Compare(amiga::Machine& m, Comparison& result) : guest_(m.ram, m.ram_size), result_(result) {
    m.add_observer(this);
    for (auto pc : {0x8232, 0x8238, 0x1581E, 0x15824}) m.hook(this, pc);
  }

  unsigned scenes = 0, insets = 0;

  void execute(amiga::Machine& m, uint32_t pc) override {
    if (pc == 0x8232 || pc == 0x1581E) {  // before the tree is drawn
      did::Scene scene(guest_);
      native_.emplace(guest_, scene.viewport());
      native_->sky();
      if (pc == 0x8232) native_->ground_dots();
      Counter counter{*native_, result_.primitives};
      scene.draw_tree(counter);
    } else if (native_) {
      const bool inset = pc == 0x15824;
      ++(inset ? insets : scenes);
      result_.check(m, *native_, "frame " + std::to_string(m.frame_count()) + (inset ? " (inset)" : ""));
      native_.reset();
    }
  }

private:
  did::Guest guest_;
  Comparison& result_;
  std::optional<did::Exact> native_;
};

// Writes one picture with the scene in a higher resolution. Where the game shows
// something else, like the cockpit or the HUD, that is kept.
class Picture final : public amiga::Observer {
public:
  Picture(amiga::Machine& m, int scale) : guest_(m.ram, m.ram_size), scale_(scale) {
    m.add_observer(this);
    m.hook(this, 0x8232);
    m.hook(this, 0x8518);  // shows the finished picture
  }

  bool finished = false;

  void execute(amiga::Machine&, uint32_t pc) override {
    if (finished) return;
    if (pc == 0x8518) { finished = exact_.has_value(); return; }
    did::Scene scene(guest_);
    exact_.emplace(guest_, scene.viewport());
    smooth_.emplace(guest_, scene.viewport(), scale_);
    auto draw = [&](auto& out) { out.sky(); out.ground_dots(); scene.draw_tree(out); };
    draw(*exact_);
    draw(*smooth_);
  }

  // Call when the display shows the finished picture.
  void write(const amiga::Machine& m, const std::string& path) const {
    const int s = scale_;
    std::vector<uint8_t> rgb(size_t(320 * s * 200 * s * 3));
    auto expand = [](uint16_t c) { return uint32_t((c & 0xF00) << 8 | (c & 0xF0) << 4 | (c & 0xF)) * 17; };
    for (int y = 0; y < 200; ++y) {
      const auto& palette = m.lines()[size_t(y)].palette;
      for (int x = 0; x < 320; ++x) {
        const uint32_t shown = m.framebuffer()[size_t(y * amiga::FB_W + 2 * x)] & 0xFFFFFF;
        const bool scene = y < exact_->height() && shown == expand(palette[exact_->pixels()[size_t(y * 320 + x)]]);
        for (int i = 0; i < s * s; ++i) {
          const int at = (y * s + i / s) * 320 * s + x * s + i % s;
          const uint8_t mix = scene ? smooth_->pixels()[size_t(at)] : 0;
          const uint32_t a = scene ? expand(palette[mix & 15]) : shown, b = scene ? expand(palette[mix >> 4]) : shown;
          for (int c = 0; c < 3; ++c)
            rgb[size_t(3 * at + c)] = uint8_t(((a >> (16 - 8 * c) & 255) + (b >> (16 - 8 * c) & 255)) / 2);
        }
      }
    }
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) throw std::runtime_error("cannot write " + path);
    fprintf(f, "P6\n%d %d\n255\n", 320 * s, 200 * s);
    const bool ok = fwrite(rgb.data(), 1, rgb.size(), f) == rgb.size();
    if (fclose(f) || !ok) throw std::runtime_error("cannot write " + path);
  }

private:
  did::Guest guest_;
  int scale_;
  std::optional<did::Exact> exact_;
  std::optional<did::Smooth> smooth_;
};

// Lets the game's own renderer draw its models at random places and compares.
// Leaves the machine unusable.
class Fuzz {
public:
  Fuzz(amiga::Machine& m, Comparison& result, unsigned seed)
      : m_(m), guest_(m.ram, m.ram_size), result_(result), random_(seed) {}

  unsigned drawn = 0, skipped = 0, models = 0;

  void run(int count) {
    find_models();
    models = unsigned(models_.size());
    if (!models) throw std::runtime_error("no models found");
    // The interrupts must not run while the scene is only half there.
    m_.cpu.set_sr(0x2700);
    m_.cpu.stopped = false;
    const std::vector<uint8_t> ram(m_.ram, m_.ram + m_.ram_size);
    for (int i = 0; i < count; ++i) {
      std::copy(ram.begin(), ram.end(), m_.ram);
      scene(i);
    }
  }

private:
  static constexpr uint32_t NODE = 0x400, INVENTED = 0x580, STACK = 0x7F0, RETURN = 0x7E0;

  amiga::Machine& m_;
  did::Guest guest_;
  Comparison& result_;
  std::set<uint32_t> models_;
  std::mt19937 random_;

  int pick(int low, int high) { return low + int(random_() % uint32_t(high - low + 1)); }

  void find_models() {
    auto collect = [&](auto& self, uint32_t node) -> void {
      if (!node) return;
      models_.insert(m_.read32(node + 44));
      self(self, m_.read32(node + 80));
      self(self, m_.read32(node + 84));
    };
    for (uint32_t a = m_.read32(0x28082); int32_t(m_.read32(a)) > 0; a += 4)
      collect(collect, m_.read32(m_.read32(a)));
    models_.insert(m_.read32(0x12AC2 + 44));  // the player's plane
    // Those that nothing uses at the moment follow the others.
    for (uint32_t model : std::set<uint32_t>(models_)) {
      if (model > m_.read32(0x12AC2 + 44) - 64 && model < m_.read32(0x12AC2 + 44) + 64) continue;
      while (const uint32_t length = m_.read16(model - 2)) {
        models_.insert(model);
        model += length + 2;
      }
    }
  }

  bool call(uint32_t pc) {
    auto& cpu = m_.cpu;
    cpu.a[7] = STACK;
    cpu.push32(RETURN);
    cpu.pc = pc;
    for (int i = 0; i < 2000000; ++i) {
      if (cpu.pc == RETURN) return true;
      if (cpu.pc == m_.read32(0x14)) return false;  // division by zero
      cpu.step();
    }
    return false;
  }

  // A model with one mesh and random commands, as the real ones do not use
  // every style and have no circles.
  uint32_t invent() {
    const int size = 1 << pick(4, 10);
    uint32_t a = INVENTED;
    auto put = [&](int v) { m_.write16(a, uint16_t(v)); a += 2; };
    const bool points = pick(0, 7) == 0;
    put(points ? pick(0, 2 * size) : 32767);
    put(pick(0, 15) * 4);
    put(points ? 0 : 32767);
    put(pick(0, 15) * 4);
    for (int i = 0; i < 4; ++i) {
      put(size * 2);
      put(int(INVENTED) + 24 - int(a) - 2);
    }
    constexpr int VERTICES = 8;
    put(VERTICES);
    for (int i = 0; i < 3 * VERTICES; ++i) put(pick(-size, size));
    auto vertex = [&] { put(6 * pick(1, VERTICES)); };
    for (int i = pick(1, 8); i > 0; --i) {
      switch (pick(0, 3)) {
        case 0: put(0x1C); put(8 * pick(0, 15)); vertex(); vertex(); break;
        case 1: put(0x20); put(4 * pick(0, 33)); put(3); for (int v = 0; v < 3; ++v) vertex(); break;
        default:
          put(0x24);
          put(4 * pick(0, 33));
          vertex();
          m_.write32(a, uint32_t(pick(1, 60) * size * 4));
          a += 4;
      }
    }
    put(0);
    return INVENTED;
  }

  void scene(int number) {
    auto& cpu = m_.cpu;
    static constexpr int VIEWS[3][4] = {{319, 109, 160, 55}, {319, 199, 160, 100}, {319, 44, 160, 22}};
    const auto& view = VIEWS[number % 3];
    for (uint32_t i = 0; i < 4; ++i) m_.write16(0x9EB6 + 2 * i, uint16_t(view[i]));
    m_.write16(0x119B0, uint16_t(view[1] + 1));

    // The camera, usually level enough to have a horizon.
    int16_t angle[3] = {int16_t(pick(0, 1023) * 4), int16_t(pick(0, 1023) * 4), int16_t(pick(0, 1023) * 4)};
    if (number & 1) angle[0] = int16_t(pick(-40, 40) * 4 & 0xFFC);
    m_.write16(0x119D0, uint16_t(angle[0]));
    m_.write16(0x119D2, uint16_t(angle[1]));
    m_.write16(0x119CE, uint16_t(angle[2]));
    const uint32_t camera[3] = {uint32_t(random_()), uint32_t(-pick(1, 0x2800)) << 16, uint32_t(random_())};
    for (uint32_t i = 0; i < 3; ++i) {
      m_.write32(0x8E04 + 4 * i, camera[i]);
      cpu.d[i] = uint16_t(angle[i]);
    }
    bool ok = call(0x88FA) && call(0x101A2) && call(0x2497C);

    m_.write32(0xA6CE, 0);
    m_.write32(0xA6D2, 0);
    uint32_t names = 0;  // the first
    for (uint32_t i = 0, n = uint32_t(pick(1, 4)); i < n && ok; ++i) {
      const uint32_t node = NODE + i * 0x60;
      const uint32_t model = i || number % 4 ? *std::next(models_.begin(), pick(0, int(models_.size()) - 1)) : invent();
      if (!i) names = model;
      m_.write32(node + 44, model);
      static constexpr uint32_t ROUTINES[3] = {0x89D6, 0x8A46, 0x8AB6};
      m_.write32(node + 48, ROUTINES[pick(0, 5) % 5 % 3]);
      m_.write16(node + 56, uint16_t(random_()));
      // In front of the camera, at a distance where the model has polygons.
      const int far = std::clamp<int>(int16_t(m_.read16(model + 4 * uint32_t(pick(1, 5)))), 32, 20000);
      const int z = pick(-far / 8, far), side = std::abs(z) + 200;
      const int v[3] = {pick(-side, side) * 5 / 8, pick(-side, side) * view[1] / 512, z};
      for (uint32_t c = 0; c < 3; ++c) {
        int64_t sum = 0;
        for (uint32_t r = 0; r < 3; ++r) sum += int64_t(int16_t(m_.read16(0x8E10 + 6 * r + 2 * c))) * v[r];
        m_.write32(node + 14 + 4 * c, camera[c] + uint32_t(sum * 2));
        m_.write16(node + 38 + 2 * c, uint16_t(pick(0, 1023) * 4));
      }
      cpu.a[1] = node;
      ok = call(0x8B42);
      cpu.a[1] = node;
      cpu.a[5] = 0xA6D6;
      ok = ok && call(0x8992);
    }

    did::Scene scene(guest_);
    did::Exact native(guest_, scene.viewport());
    if (ok) {
      native.sky();
      native.ground_dots();
      Counter counter{native, result_.primitives};
      scene.draw_tree(counter);
      ok = call(TREE);
    }
    if (!ok) { ++skipped; return; }
    ++drawn;
    char name[64];
    snprintf(name, sizeof name, "random scene %d with model %06x", number, names);
    result_.check(m_, native, name);
  }
};

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> states;
  std::string disk, dump, picture;
  int frames = 500, fuzz = 0, scale = 4;
  unsigned seed = 1;
  bool usage = false;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    const bool value = i + 1 < argc;
    if (arg == "--frames" && value) frames = std::atoi(argv[++i]);
    else if (arg == "--fuzz" && value) fuzz = std::atoi(argv[++i]);
    else if (arg == "--seed" && value) seed = unsigned(std::atoi(argv[++i]));
    else if (arg == "--picture" && value) picture = argv[++i];
    else if (arg == "--scale" && value) scale = std::atoi(argv[++i]);
    else if (arg == "--dump" && value) dump = argv[++i];
    else if (arg[0] == '-') usage = true;
    else if (disk.empty()) disk = arg;
    else states.push_back(arg);
  }
  if (usage || states.empty() || scale < 1 || scale > 16 || (!picture.empty() && states.size() != 1)) {
    fprintf(stderr, "Usage: %s [--frames N | --fuzz SCENES [--seed N]] [--dump PREFIX] DISK IN_GAME.state...\n"
                    "       %s --picture OUT.ppm [--scale 1-16] DISK IN_GAME.state\n", argv[0], argv[0]);
    return 2;
  }
  DiskStore store;
  std::vector<std::vector<uint8_t>> disks;
  if (!store.open({disk}, "", false, disks)) return 1;
  int result = 0;
  for (const std::string& state : states) {
    auto machine = std::make_unique<amiga::Machine>(amiga::Machine::Config{});
    if (!machine->boot(disks)) return 1;
    const std::string error = read_state(state, *machine, store.checksum());
    if (!error.empty() || machine->read32(TREE) != 0x203AFF68) {
      fprintf(stderr, "%s: %s\n", state.c_str(), error.empty() ? "not in flight" : error.c_str());
      return 1;
    }
    Comparison comparison;
    comparison.dump = dump;
    unsigned scenes = 0;
    try {
      if (!picture.empty()) {
        Picture p(*machine, scale);
        for (int i = 0; i < frames && !p.finished && !machine->halted(); ++i) machine->run_frame();
        if (p.finished) {
          for (int i = 0; i < 2; ++i) machine->run_frame();
          p.write(*machine, picture);
          return 0;
        }
        throw std::runtime_error("no scene was drawn");
      }
      if (fuzz) {
        Fuzz f(*machine, comparison, seed);
        f.run(fuzz);
        scenes = f.drawn;
        printf("%s: %u random scenes from %u models, %u skipped", state.c_str(), scenes, f.models, f.skipped);
      } else {
        Compare compare(*machine, comparison);
        for (int i = 0; i < frames && !machine->halted(); ++i) machine->run_frame();
        scenes = compare.scenes;
        printf("%s: %u scenes and %u insets", state.c_str(), scenes, compare.insets);
      }
    } catch (const std::runtime_error& e) {
      fprintf(stderr, "%s: %s\n", state.c_str(), e.what());
      return 1;
    }
    printf(", %u differ, %llu of %llu pixels\n", comparison.differing,
           static_cast<unsigned long long>(comparison.wrong), static_cast<unsigned long long>(comparison.pixels));
    for (auto& [name, n] : comparison.primitives) printf("  %s: %u\n", name.c_str(), n);
    if (comparison.differing || !scenes || machine->halted()) result = 1;
  }
  return result;
}
