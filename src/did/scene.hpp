// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Walks what F-29 Retaliator ([cr SKR]) is about to draw: the tree of visible
// objects, sorted by the game, and the program of each model. The backend does
// the drawing. Addresses and formats are explained in docs/rendering.md.
#pragma once

#include "did/guest.hpp"

#include <array>
#include <unordered_set>
#include <vector>

namespace did {

struct Viewport {
  int max_x, max_y;        // inclusive
  int center_x, center_y;
};

struct Mesh {
  uint32_t vertices;             // address of the first one
  int count;
  std::array<int16_t, 9> matrix; // 1.15, without the rows a shadow does not have
  Vec origin;
  bool near;                     // may reach behind the camera
};

// Camera space position of a vertex, wrapping like the 68000's registers.
inline Vec transform(const Guest& g, const Mesh& m, int vertex) {
  const uint32_t a = m.vertices + uint32_t(6 * vertex);
  const int32_t x = g.s16(a), y = g.s16(a + 2), z = g.s16(a + 4);
  auto row = [&](int r, int32_t t) {
    return int32_t(uint32_t(m.matrix[size_t(r)] * x) + uint32_t(m.matrix[size_t(r + 1)] * y) +
                   uint32_t(m.matrix[size_t(r + 2)] * z) + uint32_t(t));
  };
  return {row(0, m.origin.x), row(3, m.origin.y), row(6, m.origin.z)};
}

// Follows the program of a model with `count` vertices.
template <class Backend>
void run_program(const Guest& g, Backend& out, uint32_t pc, uint16_t flags, int count, int& budget, int depth = 0) {
  auto word = [&] { pc += 2; return g.s16(pc - 2); };
  auto vertex = [&] {
    const int v = word();
    if (v < 6 || v % 6 || v / 6 > count) throw std::runtime_error("bad vertex reference");
    return v / 6 - 1;
  };
  std::vector<int> v;
  if (depth > 100) throw std::runtime_error("model program calls itself");
  while (--budget > 0) {
    switch (word()) {
      case 0x00: return;
      case 0x04: { const int d = word(); pc += uint32_t(d); break; }
      case 0x08: { const int d = word(); run_program(g, out, pc + uint32_t(d), flags, count, budget, depth + 1); break; }
      case 0x0C: { const int bit = word(), d = word(); if (!(flags >> (bit & 31) & 1)) pc += uint32_t(d); break; }
      case 0x10: { const int bit = word(), d = word(); if (flags >> (bit & 31) & 1) pc += uint32_t(d); break; }
      case 0x14: {
        int abc[3];
        for (int& i : abc) i = vertex();
        const int d = word();
        if (out.turned_away(abc)) pc += uint32_t(d);
        break;
      }
      case 0x18: vertex(); break;  // tests a point, but goes on in any case
      case 0x1C: { const int c = word() / 8, a = vertex(), b = vertex(); out.line(c, a, b); break; }
      case 0x20: {
        const int style = word() / 4, n = word();
        if (n < 3 || n > 48 || style < 0 || style >= FILLS) throw std::runtime_error("bad polygon");
        v.resize(size_t(n));
        for (int& i : v) i = vertex();
        out.polygon(style, v.data(), n);
        break;
      }
      case 0x24: {
        const int style = word() / 4, c = vertex();
        if (style < 0 || style >= FILLS) throw std::runtime_error("bad circle");
        const int32_t scale = g.s32(pc);
        pc += 4;
        out.circle(style, c, scale);
        break;
      }
      default: throw std::runtime_error("unknown model command");
    }
  }
  throw std::runtime_error("model program does not end");
}

constexpr int PROGRAM_LIMIT = 20000;  // commands

// Visits every polygon a model can show with these flags, whichever way it is
// seen: `polygon(style, vertices, n)`. A program tests which side the camera is
// on and draws only what can be visible from there, so following it once leaves
// out faces. The same polygon is usually part of several branches.
template <class F>
void every_polygon(const Guest& g, uint32_t program, uint16_t flags, int count, F&& polygon) {
  std::unordered_set<uint32_t> seen;
  std::vector<uint32_t> branches{program};
  std::vector<int> v;
  while (!branches.empty()) {
    uint32_t pc = branches.back();
    branches.pop_back();
    auto word = [&] { pc += 2; return g.s16(pc - 2); };
    auto vertex = [&] {
      const int i = word();
      if (i < 6 || i % 6 || i / 6 > count) throw std::runtime_error("bad vertex reference");
      return i / 6 - 1;
    };
    for (bool more = true; more && seen.insert(pc).second;) {
      if (seen.size() > size_t(PROGRAM_LIMIT)) throw std::runtime_error("model program does not end");
      switch (word()) {
        case 0x00: more = false; break;
        case 0x04: { const int d = word(); pc += uint32_t(d); break; }
        case 0x08: { const int d = word(); branches.push_back(pc + uint32_t(d)); break; }
        case 0x0C: { const int bit = word(), d = word(); if (!(flags >> (bit & 31) & 1)) pc += uint32_t(d); break; }
        case 0x10: { const int bit = word(), d = word(); if (flags >> (bit & 31) & 1) pc += uint32_t(d); break; }
        case 0x14: { pc += 6; const int d = word(); branches.push_back(pc + uint32_t(d)); break; }
        case 0x18: pc += 2; break;
        case 0x1C: pc += 6; break;
        case 0x20: {
          const int style = word() / 4, n = word();
          if (n < 3 || n > 48 || style < 0 || style >= FILLS) throw std::runtime_error("bad polygon");
          v.resize(size_t(n));
          for (int& i : v) i = vertex();
          polygon(style, v.data(), n);
          break;
        }
        case 0x24: pc += 8; break;
        default: throw std::runtime_error("unknown model command");
      }
    }
  }
}

struct Sprite {
  int words, height, hot_x, hot_y;
  uint32_t image, mask;  // 4 bitplanes of 40 x 200 bytes; one
};

inline Sprite explosion(const Guest& g, uint32_t node) {
  const uint32_t s = uint32_t(0x24DFA + g.s16(node + 88));
  const uint32_t image = g.u32(0x10FF0) + g.u32(s + 8);
  return {g.s16(s), g.s16(s + 2), g.s16(s + 4), g.s16(s + 6), image, image + 0x7D00};
}

class Scene {
public:
  explicit Scene(const Guest& guest) : g(guest) {}

  Viewport viewport() const { return {g.s16(0x9EB6), g.s16(0x9EB8), g.s16(0x9EBA), g.s16(0x9EBC)}; }
  std::array<int16_t, 9> camera_matrix() const { return matrix(0x8E10); }

  // Backend: void begin(const Mesh&)
  //          bool turned_away(const int* vertices)      -> the program branches
  //          void polygon(int style, const int* vertices, int n)
  //          void line(int colour, int a, int b)
  //          void circle(int style, int center, int32_t scale)
  //          void point(int colour, Vec at, bool large)
  //          void sprite(const Sprite&, Vec at)
  template <class Backend>
  void draw_tree(Backend& out) const {
    if (uint32_t root = g.u32(0xA6CE)) draw_nodes(out, root, 0);
  }

private:
  const Guest& g;

  std::array<int16_t, 9> matrix(uint32_t a) const {
    std::array<int16_t, 9> m;
    for (uint32_t i = 0; i < 9; ++i) m[i] = g.s16(a + 2 * i);
    return m;
  }

  template <class Backend>
  void draw_nodes(Backend& out, uint32_t node, int depth) const {
    if (depth > 1000) throw std::runtime_error("the object tree has a loop");
    for (int n = 0; node; node = g.u32(node + 4)) {
      if (++n > 5000) throw std::runtime_error("the object list has a loop");
      if (uint32_t farther = g.u32(node + 8)) draw_nodes(out, farther, depth + 1);
      draw(out, node);
    }
  }

  template <class Backend>
  void draw(Backend& out, uint32_t node) const {
    const Vec at{g.s32(node + 26), g.s32(node + 30), g.s32(node + 34)};
    const uint32_t routine = g.u32(node + 48);
    if (routine == 0x24CBE) {
      return out.sprite(explosion(g, node), at);
    }
    const bool shadow = routine == 0x8AB6;
    if (routine != 0x89D6 && routine != 0x8A46 && !shadow) throw std::runtime_error("unknown draw routine");

    // The first two of six levels are points.
    const uint32_t model = g.u32(node + 44);
    const int z = int16_t(at.z >> 16);
    auto threshold = [&](uint32_t i) { return g.s16(model + 4 * i); };
    for (uint32_t i = 0; i < 2; ++i)
      if (z > threshold(i)) return out.point(g.u16(model + 4 * i + 2) / 4, at, i == 1);
    uint32_t level = 2;
    while (level < 6 && z <= threshold(level)) ++level;
    const bool near = level == 6;
    if (near && z < -threshold(5)) return;
    const uint32_t field = model + 4 * (near ? 5 : level) + 2;
    const uint32_t mesh = field + 2 + uint32_t(int32_t(g.s16(field)));

    const int count = g.u16(mesh);
    if (!count) return out.point(g.u16(mesh + 2) / 4, at, true);

    Mesh m{mesh + 2, count, camera_matrix(), at, near};
    if (routine != 0x89D6) {
      const auto a = m.matrix, b = matrix(node + 58);
      for (size_t r = 0; r < 3; ++r)
        for (size_t c = 0; c < 3; ++c)
          m.matrix[3*r + c] = int16_t(2 * (uint32_t(a[3*r] * b[3*c]) + uint32_t(a[3*r + 1] * b[3*c + 1]) +
                                           uint32_t(a[3*r + 2] * b[3*c + 2])) >> 16);
    }
    if (shadow) for (size_t i : {1, 3, 4, 5, 7}) m.matrix[i] = 0;
    out.begin(m);
    int budget = PROGRAM_LIMIT;
    run_program(g, out, mesh + 2 + uint32_t(6 * count), g.u16(node + 56), count, budget);
  }
};

}  // namespace did
