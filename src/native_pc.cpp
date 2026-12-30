// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Where the DOS version draws its 3D scenes. It has the same engine as the Amiga
// version, with the same objects and models in other places and in another
// format. They are written to an image of the Amiga's memory (AmigaImage), so
// that all that reads scenes there works with both. See docs/rendering.md.
#include "native_view.hpp"
#include "pc/effects.hpp"
#include "pc/machine.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

// Offsets in the segment of the program.
constexpr uint16_t AFTER_TREE = 0xF034;   // the scene has been drawn, nothing else yet
constexpr uint16_t HUD_START = 0xAACD;    // the HUD's frame has been drawn, its symbols follow
constexpr uint16_t PAGE_FLIP = 0x635A;
constexpr uint16_t DRAWN_PAGE = 0x0C34;   // a segment, 0xA000 and up

// Nodes of objects, in the stack segment.
constexpr uint16_t PLANE = 0xC00, PLANE_SHADOW = 0xC51;

// The game's colours in the order of the Amiga version's palette. Colour 2 of
// that is drawn like 7; 5 is not used.
constexpr std::array<uint8_t, 16> COLOUR = {0x0, 0xD, 0x5, 0xB, 0x8, 0x3, 0xE, 0x9, 0x4, 0xA, 0x6, 0x1, 0x2, 0x7, 0xC, 0xF};
constexpr std::array<uint8_t, 16> AMIGA_COLOUR = [] {
  std::array<uint8_t, 16> c{};
  for (uint8_t i = 0; i < 16; ++i) c[COLOUR[i]] = i;
  return c;
}();

int style(int s) {
  if (s >= 34) throw std::runtime_error("bad fill style");
  return s == 2 ? 7 : s == 24 ? did::PC_FILL : s;
}

class AmigaImage {
public:
  explicit AmigaImage(const pc::Machine& machine) : m_(machine), image_(SIZE) {}

  did::Guest guest() const { return did::Guest(image_.data(), SIZE); }
  void clear() {
    models_.clear();
    next_model_ = MODELS;
  }

  // Everything about the scene that has been drawn last.
  void update() {
    code_ = uint32_t(m_.program_segment()) << 4;
    stack_ = uint32_t(m_.cpu.seg[x86::SS]) << 4;
    model_segment_ = uint32_t(code(0xFC1A)) << 4;
    sprite_segment_ = uint32_t(code(0xFC22)) << 4;
    sprites_read_ = false;
    nodes_.clear();
    // The depth is halved before it is compared, unless less detail is wanted.
    const bool halved = code(0xBBA9) == 0xF8D1;
    if (halved != halved_) clear();
    halved_ = halved;
    // Another theatre has other models at the same place.
    for (const auto& [at, model] : models_)
      if (!same(model)) { clear(); break; }

    put16(0x9EB6, code(0x05C7));
    put16(0x9EB8, uint16_t(code(0x054A) - 1));
    put16(0x9EBA, code(0xC154));
    put16(0x9EBC, code(0xC14A));

    // The camera is written into the instructions that use it.
    constexpr uint16_t POSITION[] = {0x3259, 0x3255, 0x326C, 0x3267, 0x3261, 0x325D};
    for (uint32_t i = 0; i < 6; ++i) put16(0x8E04 + 2 * i, code(POSITION[i]));
    constexpr uint16_t MATRIX[] = {0x3283, 0x3271, 0x327A, 0x32A6, 0x3294, 0x329D, 0x32C9, 0x32B7, 0x32C0};
    for (uint32_t i = 0; i < 9; ++i) put16(0x8E10 + 2 * i, code(MATRIX[i]));

    // A list of clouds ($3473); the wind moves all of them.
    clouds_.clear();
    for (uint16_t n = code(0x3474); n && clouds_.insert(n).second;) n = stack(n);

    node(PLANE);
    node(PLANE_SHADOW);
    put32(0xA6CE, list(code(0x3338)));
    put32(0xA6D2, list(code(0x3315), false));

    // The roots of the scenery, and how far the game looks for it.
    uint32_t to = SCENERY;
    for (uint16_t from = 0x30D8; const uint16_t root = code(from); from += 2) {
      if (to >= SCENERY + 4 * 64) throw std::runtime_error("the list of the scenery has no end");
      put32(to, to + 0x200);
      put32(to + 0x200, tree(code(root)));
      to += 4;
    }
    put32(to, 0xFFFFFFFF);
    put32(0x28082, SCENERY);
    put16(0x88F8, uint16_t(std::clamp(0x2800 - int(int16_t(code(0x3984))), 0, 0x3FFF)));

    // Views 0 to 3 are those from the cockpit: ahead, behind, left, right.
    const int view = byte(0xA720);
    constexpr uint16_t DIRECTION[] = {0, 2, 3, 1};
    put16(0x11ABE, uint16_t(view < 4 ? 0 : did::DOS_VIEWS + view));
    put16(0x11A16, byte(0xEDC5) ? 0 : 1);  // F-29 or F-22
    put16(0x11AC4, view < 4 ? DIRECTION[view] : 0);

    // What is drawn of the plane's angles, in steps of 1/1024 turn.
    put16(0x119E4, uint16_t(2 * code(0xA81B)));
    put16(0x119E6, uint16_t(2 * code(0xA81E)));
    put16(0x119E2, uint16_t(2 * code(0xA824)));
    for (uint32_t i = 0; i < 3; ++i) put16(node_address(PLANE) + 38 + 2 * i, uint16_t(2 * stack(PLANE + 0x24u + 2 * i)));

    const int most = std::max<int>(1, code(0x347B));
    // The stick's turning is up to about 20 in each 1/256 of the length of a step.
    put16(0x13410, uint16_t(std::clamp(int16_t(code(0x4E82)) * 256 / most, -20, 20)));
    put16(0x1340E, uint16_t(std::clamp(int16_t(code(0x51B3)) * -128 / most, -10, 10)));
    put16(0x13112, code(0xB43A));
    put16(0x11AE8, byte(0xFB3A) & 2);
    put16(0x13126, byte(0xFF7E) & 2);
    put16(0x13122, byte(0xFF7D) & 2);
  }

private:
  static constexpr uint32_t SCENERY = 0x30000, SPRITES = 0x31000, NODES = 0x40000, MODELS = 0x80000, SIZE = 0x200000;
  static constexpr uint32_t SPRITE_TABLE = 0x24DFA;
  static constexpr int EXPLOSIONS = 8, EXPLOSION_FRAMES = 6;

  struct Model {
    uint32_t at = 0;              // in the image
    uint32_t first = 0;           // what has been read
    std::vector<uint8_t> source;
  };

  const pc::Machine& m_;
  std::vector<uint8_t> image_;
  uint32_t code_ = 0, stack_ = 0, model_segment_ = 0, sprite_segment_ = 0;
  uint32_t next_model_ = MODELS;
  std::map<uint32_t, Model> models_;
  std::unordered_set<uint16_t> nodes_;  // written by this update()
  std::unordered_set<uint16_t> clouds_;
  bool sprites_read_ = false, halved_ = true;

  uint8_t ram(uint32_t a) const { return m_.memory()[a & (x86::MEMORY - 1)]; }
  uint16_t ram16(uint32_t a) const { return uint16_t(ram(a) | ram(a + 1) << 8); }
  uint8_t byte(uint16_t offset) const { return ram(code_ + offset); }
  uint16_t code(uint16_t offset) const { return ram16(code_ + offset); }
  uint16_t stack(uint32_t offset) const { return ram16(stack_ + (offset & 0xFFFF)); }

  uint32_t stack32(uint32_t offset) const { return uint32_t(stack(offset + 2)) << 16 | stack(offset); }

  void put16(uint32_t a, uint16_t v) {
    if (a + 2 > SIZE) throw std::runtime_error("the scene is too large");
    image_[a] = uint8_t(v >> 8);
    image_[a + 1] = uint8_t(v);
  }
  void put32(uint32_t a, uint32_t v) {
    put16(a, uint16_t(v >> 16));
    put16(a + 2, uint16_t(v));
  }

  // ---- objects

  static uint32_t node_address(uint16_t n) {
    if (n == PLANE) return 0x12AC2;
    if (n == PLANE_SHADOW) return 0x12B1A;
    return n ? NODES + 4u * n : 0;  // they are at least 0x33 bytes long, and 88 on the Amiga
  }

  // The object itself. False if that has been done.
  bool node(uint16_t n) {
    if (!nodes_.insert(n).second) return false;
    const uint32_t to = node_address(n);
    put32(to + 4, 0);
    put32(to + 8, 0);
    put32(to + 80, 0);
    put32(to + 84, 0);
    for (uint32_t i = 0; i < 6; ++i) {
      put16(to + 14 + 2 * i, stack(n + 0x0Cu + 2 * (i ^ 1)));
      put16(to + 26 + 2 * i, stack(n + 0x18u + 2 * (i ^ 1)));
    }
    if (clouds_.count(n)) {
      put32(to + 14, stack32(n + 0x0Cu) - (uint32_t(code(0x34DC)) << 16 | code(0x34D8)));
      put32(to + 22, stack32(n + 0x14u) - (uint32_t(code(0x34E4)) << 16 | code(0x34E0)));
    }
    const uint16_t flags = stack(n + 0x32u) & 0xFF;
    put16(to + 56, flags);
    const uint16_t routine = stack(n + 0x2Cu);
    switch (routine) {
      case 0xBB8B: put32(to + 48, 0x89D6); break;
      case 0xBB3E: put32(to + 48, 0x8A46); break;
      case 0xBB46: put32(to + 48, 0x8AB6); break;
      case 0xBA77:
        put32(to + 48, 0x24CBE);
        put16(to + 88, explosion(n, flags));
        return true;
      default: throw std::runtime_error("unknown draw routine");
    }
    if (routine != 0xBB8B)
      for (uint32_t i = 0; i < 9; ++i) put16(to + 58 + 2 * i, stack(n + 0x35u + 2 * i));
    put32(to + 44, model(stack(n + 0x2Au)));
    return true;
  }

  // Objects linked by `next`, each with the farther ones; returns the address.
  // The game does not clear the latter in the list of hidden objects: they are
  // left from an earlier scene and may point to anything.
  uint32_t list(uint16_t first, bool with_farther = true) {
    std::vector<uint16_t> open{first};
    while (!open.empty()) {
      const uint16_t n = open.back();
      open.pop_back();
      if (!n) continue;
      node(n);
      if (!linked_.insert(n).second) continue;
      const uint16_t next = stack(n + 8u), farther = with_farther ? stack(n + 0x0Au) : uint16_t(0);
      put32(node_address(n) + 4, node_address(next));
      put32(node_address(n) + 8, node_address(farther));
      open.push_back(next);
      open.push_back(farther);
    }
    linked_.clear();
    return node_address(first);
  }
  std::unordered_set<uint16_t> linked_;

  // A k-d tree of the scenery.
  uint32_t tree(uint16_t root) {
    std::vector<uint16_t> open{root};
    std::unordered_set<uint16_t> seen;
    while (!open.empty()) {
      const uint16_t n = open.back();
      open.pop_back();
      if (!n || !seen.insert(n).second) continue;
      node(n);
      const uint16_t a = stack(n + 4u), b = stack(n + 6u);
      put32(node_address(n) + 80, node_address(a));
      put32(node_address(n) + 84, node_address(b));
      open.push_back(a);
      open.push_back(b);
    }
    return node_address(root);
  }

  // ---- models

  bool same(const Model& m) const {
    for (size_t i = 0; i < m.source.size(); ++i)
      if (ram(model_segment_ + m.first + uint32_t(i)) != m.source[i]) return false;
    return true;
  }

  // Reads the bytes of a model and remembers which.
  struct Reader {
    const AmigaImage& image;
    uint32_t at, first = 0xFFFF, last = 0;
    uint8_t byte() {
      first = std::min(first, at);
      last = std::max(last, at);
      return image.ram(image.model_segment_ + (at++ & 0xFFFF));
    }
    int word() { const int low = byte(); return int16_t(low | byte() << 8); }
  };

  uint32_t model(uint16_t from) {
    if (const auto it = models_.find(from); it != models_.end()) return it->second.at;
    const uint32_t start = next_model_;
    Reader in{*this, from};
    auto threshold = [&](bool last) {
      const int t = in.word();
      return uint16_t(halved_ && !last ? std::clamp(2 * t, -32768, 32767) : t);
    };
    uint32_t to = start;
    for (int i = 0; i < 2; ++i) {
      put16(to, threshold(false));
      put16(to + 2, uint16_t(AMIGA_COLOUR[in.byte() & 15] * 4));
      to += 4;
    }
    std::array<uint32_t, 4> meshes;
    for (size_t i = 0; i < 4; ++i) {
      put16(to + 4 * uint32_t(i), threshold(i == 3));
      const int distance = in.word();
      meshes[i] = (in.at - 4 + uint32_t(distance)) & 0xFFFF;  // counts from the threshold
    }
    next_model_ = start + 24;
    std::map<uint32_t, uint32_t> known;
    for (size_t i = 0; i < 4; ++i) {
      const auto [it, added] = known.emplace(meshes[i], next_model_);
      if (added) {
        in.at = meshes[i];
        mesh(in);
      }
      const uint32_t field = start + 8 + 4 * uint32_t(i) + 2;
      put16(field, displacement(field + 2, it->second));
    }
    Model m;
    m.at = start;
    m.first = in.first;
    for (uint32_t a = in.first; a <= in.last; ++a) m.source.push_back(ram(model_segment_ + a));
    models_.emplace(from, std::move(m));
    return start;
  }

  static uint16_t displacement(uint32_t from, uint32_t to) {
    const int64_t d = int64_t(to) - int64_t(from);
    if (d < -32768 || d > 32767) throw std::runtime_error("the model is too large");
    return uint16_t(d);
  }

  void mesh(Reader& in) {
    uint32_t to = next_model_;
    const int last = in.byte();
    if (last == 0xFF) {  // a point
      put16(to, 0);
      put16(to + 2, uint16_t(AMIGA_COLOUR[in.byte() & 15] * 4));
      next_model_ = to + 4;
      return;
    }
    put16(to, uint16_t(last + 1));
    to += 2;
    for (int i = 0; i < 3 * (last + 1); ++i, to += 2) put16(to, uint16_t(in.word()));
    next_model_ = program(in, to, last + 1);
  }

  // A command as words of the Amiga's; `target` is where it may go on, in the
  // original, and its distance the last word.
  struct Command {
    std::vector<int> words;
    int32_t target = -1;
    uint32_t end = 0;
    bool stops = false;
  };

  Command command(Reader& in, int count) const {
    Command c;
    auto vertex = [&] {
      const int v = in.word();
      if (v < 0 || v % 6 || v / 6 >= count) throw std::runtime_error("bad vertex reference");
      c.words.push_back(v + 6);
    };
    auto branch = [&] {
      const int d = in.word();
      c.target = int32_t((in.at - 2 + uint32_t(d)) & 0xFFFF);  // counts from the distance
      c.words.push_back(0);
    };
    auto polygon = [&](int n) {
      c.words = {0x20, style(in.byte()) * 4, n};
      for (int i = 0; i < n; ++i) vertex();
    };
    switch (const int op = in.byte()) {
      case 0x00: case 0x18: c.words = {0}; c.stops = true; break;
      case 0x04: c.words = {op}; branch(); c.stops = true; break;
      case 0x08: c.words = {op}; branch(); break;
      case 0x0C: case 0x10: {
        const unsigned mask = in.byte();
        if (!mask || (mask & (mask - 1))) throw std::runtime_error("bad flag in a model");
        c.words = {op, std::countr_zero(mask)};
        branch();
        break;
      }
      case 0x14: c.words = {op}; for (int i = 0; i < 3; ++i) vertex(); branch(); break;
      case 0x1C: c.words = {op, AMIGA_COLOUR[in.byte() & 15] * 8}; vertex(); vertex(); break;
      case 0x20: {
        c.words = {0x24, style(in.byte()) * 4};
        vertex();
        const int scale = in.word();
        c.words.push_back(0);
        c.words.push_back(scale);
        break;
      }
      case 0x24: polygon(3); break;
      case 0x28: polygon(4); break;
      case 0x2C: {
        const int n = in.byte();
        if (n < 3 || n > 48) throw std::runtime_error("bad polygon");
        polygon(n);
        break;
      }
      default: throw std::runtime_error("unknown model command");
    }
    c.end = in.at & 0xFFFF;
    return c;
  }

  // Returns the end of what has been written.
  uint32_t program(Reader& in, uint32_t to, int count) {
    const uint32_t start = in.at & 0xFFFF;
    std::map<uint32_t, Command> commands;
    std::vector<uint32_t> open{start};
    while (!open.empty()) {
      const uint32_t at = open.back();
      open.pop_back();
      if (commands.count(at)) continue;
      if (commands.size() > 5000) throw std::runtime_error("model program does not end");
      in.at = at;
      const Command& c = commands[at] = command(in, count);
      if (!c.stops) open.push_back(c.end);
      if (c.target >= 0) open.push_back(uint32_t(c.target));
    }
    // The first command comes first; the others stay in their order.
    std::vector<uint32_t> order;
    for (auto it = commands.lower_bound(start); it != commands.end(); ++it) order.push_back(it->first);
    for (auto it = commands.begin(); it->first != start; ++it) order.push_back(it->first);
    std::unordered_map<uint32_t, uint32_t> address;
    uint32_t end = to;
    for (size_t i = 0; i < order.size(); ++i) {
      const Command& c = commands[order[i]];
      address[order[i]] = end;
      end += 2 * uint32_t(c.words.size());
      if (!c.stops && (i + 1 == order.size() || order[i + 1] != c.end)) throw std::runtime_error("model commands overlap");
    }
    for (uint32_t at : order) {
      const Command& c = commands[at];
      for (int w : c.words) { put16(to, uint16_t(w)); to += 2; }
      if (c.target >= 0) put16(to - 2, displacement(to, address[uint32_t(c.target)]));
    }
    return end;
  }

  // ---- explosions (the routine at $BA77)

  // Offset of the picture's description from SPRITE_TABLE.
  uint16_t explosion(uint16_t n, uint16_t flags) {
    read_sprites();
    unsigned z = unsigned(std::max<int>(0x20, int16_t(stack(n + 0x22u))));
    const int age = int16_t(uint16_t(code(0xF895) - stack(n + 0x33u)));
    const uint16_t none = uint16_t(EXPLOSIONS * EXPLOSION_FRAMES * 12);
    if (age >= 0) return none;
    if (flags & 1) {
      z <<= 1;
      if (flags & 2) z <<= 2;
    }
    if (z >= 0x2000) return none;
    int size = 0;
    if (z >= 0x900) { size += 4; z >>= 2; }
    if (z >= 0x480) { size += 2; z >>= 1; }
    if (z >= 0x300) size += 1;
    const int frame = age + 50 < 0 ? 0 : (age + 50) / 10 + 1;
    return uint16_t((size * EXPLOSION_FRAMES + frame) * 12);
  }

  // Puts all of them on one sheet of 320x200 pixels.
  void read_sprites() {
    if (sprites_read_) return;
    sprites_read_ = true;
    std::fill_n(image_.begin() + SPRITES, 40000, uint8_t(0));
    std::fill_n(image_.begin() + SPRITE_TABLE, EXPLOSIONS * EXPLOSION_FRAMES * 12 + 12, uint8_t(0));
    put32(0x10FF0, SPRITES);
    uint32_t top = 0;
    for (uint32_t size = 0; size < EXPLOSIONS; ++size) {
      const uint16_t entry = uint16_t(0xBB0E + 6 * size);
      const uint32_t first = code(entry), step = code(uint16_t(entry + 2));
      const uint32_t half_width = byte(uint16_t(entry + 4)), half_height = byte(uint16_t(entry + 5));
      const uint32_t bytes = half_width / 4, height = 2 * half_height, words = (bytes + 1) / 2;
      if (words > 3 || top + height > 200) throw std::runtime_error("unknown explosion");
      for (uint32_t frame = 0; frame < EXPLOSION_FRAMES; ++frame) {
        uint32_t from = first + frame * step;
        from = sprite_segment_ + from + from / 4;  // the offsets do not count the masks
        const uint32_t at = top * 40 + frame * 6;
        const uint32_t to = SPRITE_TABLE + (size * EXPLOSION_FRAMES + frame) * 12;
        put16(to, uint16_t(words));
        put16(to + 2, uint16_t(height));
        put16(to + 4, uint16_t(half_width));
        put16(to + 6, uint16_t(half_height));
        put32(to + 8, at);
        for (uint32_t y = 0; y < height; ++y)
          for (uint32_t x = 0; x < bytes; ++x, from += 5) {
            const uint32_t pixel = SPRITES + at + y * 40 + x;
            const uint8_t mask = ram(from);
            image_[pixel + 32000] = mask;
            for (uint32_t bit = 0; bit < 8; ++bit) {
              if (!(mask >> bit & 1)) continue;
              unsigned colour = 0;
              for (uint32_t plane = 0; plane < 4; ++plane) colour |= (ram(from + 1 + plane) >> bit & 1u) << plane;
              colour = AMIGA_COLOUR[colour];
              for (uint32_t plane = 0; plane < 4; ++plane)
                image_[pixel + 8000 * plane] |= uint8_t((colour >> plane & 1) << bit);
            }
          }
      }
      top += height;
    }
  }
};

class PcView final : public NativeView, public pc::Observer {
public:
  explicit PcView(pc::Machine& machine) : NativeView(machine), m_(machine), image_(machine) {
    m_.set_observer(this);
    hook();
  }
  ~PcView() override {
    stop_hud_watch();
    m_.set_observer(nullptr);
  }

  void forget() override {
    stop_hud_watch();
    NativeView::forget();
    image_.clear();
    hook();
  }
  did::Guest guest() const override { return image_.guest(); }

  void execute(pc::Machine& m, uint32_t address) override {
    if (!on()) return;
    const uint32_t program = uint32_t(m.program_segment()) << 4;
    const auto code = [&](uint32_t offset) { return uint16_t(m.memory()[program + offset] | m.memory()[program + offset + 1] << 8); };
    const uint32_t page = uint32_t(code(DRAWN_PAGE)) << 4;
    // The introduction and other programs are loaded to the same addresses.
    if (address == program + AFTER_TREE) {
      stop_hud_watch();
      if (code(AFTER_TREE - 3) != 0x35E8 || code(AFTER_TREE) != 0x1F0E || page < 0xA0000 || page >= 0xB0000) return;
      try {
        image_.update();
      } catch (const std::runtime_error&) {
        return;  // the original picture is shown
      }
      const auto& planes = m.vga().planes();
      const int height = std::min<int>(FB_H, code(0x054A));
      std::vector<uint8_t> pixels(size_t(320 * height));
      for (size_t i = 0; i < pixels.size(); ++i) {
        const uint32_t at = (page - 0xA0000 + uint32_t(i / 8)) & 0xFFFF;
        unsigned c = 0;
        for (size_t p = 0; p < 4; ++p) c |= (planes[p][at] >> (7 - i % 8) & 1u) << p;
        pixels[i] = AMIGA_COLOUR[c];
      }
      record(page, std::move(pixels));
    } else if (address == program + HUD_START && code(HUD_START) == 0x268A) {
      if (!begin_hud(page)) return;
      hud_page_ = page;
      m.watch_video(true);
    } else if (address == pc::Effects::routine(m.program_segment()) && pc::Effects::found(m.memory(), m.program_segment())) {
      const int effect = m.cpu.r[x86::AX] & 0xFF;
      // Explosions, far to near in steps of 64 units; the plane's own shells hit
      // the ground some steps ahead.
      if (effect >= 6 && effect <= 13) jolts_.add(.8f * std::pow(.45f, float(13 - effect)));
      else if (effect == 19) jolts_.cannon = true;
      else if (effect == 21) jolts_.add(.35f);  // a missile leaves
      else if (effect == 26) jolts_.add(.6f);   // touchdown
      else if (effect == 28 || effect == 29) jolts_.add(1);
    } else if (address == program + PAGE_FLIP && code(PAGE_FLIP) == 0x80EF) {
      stop_hud_watch();
      // The new start address, about to be written to the CRTC.
      show(0xA0000 + (m.cpu.r[x86::AX] & 0xFF00u));
    }
  }

  Flight flight() const override {
    const uint8_t* program = m_.memory() + (uint32_t(m_.program_segment()) << 4);
    const auto word = [&](uint32_t at) { return uint16_t(program[at] | program[at + 1] << 8); };
    Flight f;
    f.g = float(int8_t(program[0xAB64])) / 10;
    f.speed = float(word(0xAE68)) / 8;
    f.burner = program[0xFB3A] & 2;
    f.ground = program[0xFB3A] & 0x10;
    f.stall = program[0xAF81] & 8;
    f.damaged = program[0xFB3B] & 0xA0;
    return f;
  }

  void video_write(uint32_t at, uint8_t bits) override {
    if (!hud_page_ || !bits) return;
    const uint32_t offset = (at | 0xA0000) - hud_page_;
    if (offset >= 8000) return;
    for (int b = 0; b < 8; ++b)
      if (bits >> (7 - b) & 1) hud_pixel(int(offset % 40) * 8 + b, int(offset / 40));
  }

private:
  uint16_t code(uint32_t offset) const {
    const uint8_t* at = m_.memory() + (uint32_t(m_.program_segment()) << 4) + offset;
    return uint16_t(at[0] | at[1] << 8);
  }
  did::Angles exact_angles() const override {
    return {code(0x5084) / 16.0, code(0x5119) / 16.0, code(0x4FCC) / 16.0};
  }
  // A banked plane turns by this in each picture, see $50a2. All else depends on time.
  double turn_of_step() const override {
    const double turn = 3.14159265358979323846 / 32768;
    int roll = int16_t(code(0x4FCC));
    if (roll >= 0x4000) roll = 0x8000 - roll;
    else if (roll < -0x4000) roll = -0x8000 - roll;
    return roll * std::cos(code(0x5084) * turn) / 64 / 16;
  }
  // A step is a number of ticks of the game's clock, in 1/256. Every fifth interrupt
  // of the timer is a tick; [2c83] is what the timer counts down from.
  double step_length() const override {
    const double tick = 5.0 * code(0x2C83) / pc::Pit::FREQUENCY;
    return code(0x347B) / 256.0 * tick * pc::Machine::FRAMES_PER_SECOND;
  }

  // The dots ($A17C) are an option, can be seen from higher, and are lighter then.
  void adjust(did::Frame& frame) const override {
    const uint32_t program = uint32_t(m_.program_segment()) << 4;
    const double y = frame.camera[1];
    const bool dots = (m_.memory()[program + 0xE9F0] & 1) && y < 0 && y >= -0x1B58;
    frame.dots = dots ? AMIGA_COLOUR[y >= -0x7D0 ? 2 : 7] : -1;
  }
  uint32_t shown_screen() const override { return 0xA0000u + m_.picture_start(); }
  std::array<uint32_t, 16> palette(size_t) const override {
    const std::array<uint32_t, 16>& own = m_.picture_palette();
    std::array<uint32_t, 16> c;
    for (size_t i = 0; i < 16; ++i) c[i] = own[COLOUR[i]];
    return c;
  }

  void hook() {
    for (uint32_t at : {AFTER_TREE, HUD_START, PAGE_FLIP}) m_.hook((uint32_t(m_.program_segment()) << 4) + at);
    m_.hook(pc::Effects::routine(m_.program_segment()));
  }
  void stop_hud_watch() {
    if (!hud_page_) return;
    m_.watch_video(false);
    hud_page_ = 0;
    end_hud();
  }

  pc::Machine& m_;
  AmigaImage image_;
  uint32_t hud_page_ = 0;
};

}  // namespace

std::unique_ptr<NativeView> make_pc_view(Computer& machine) {
  return std::make_unique<PcView>(dynamic_cast<pc::Machine&>(machine));
}
