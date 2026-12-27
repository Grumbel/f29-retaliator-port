// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "did/frame.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace did {

namespace {

// Farther than anything moves in one step of the game.
constexpr double JUMP = 1000;

Matrix read_matrix(const Guest& g, uint32_t a) {
  Matrix m;
  for (uint32_t i = 0; i < 9; ++i) m[i] = g.s16(a + 2 * i) / 32768.0;
  return m;
}

Vec3 read_position(const Guest& g, uint32_t a) {
  return {g.s32(a) / 65536.0, g.s32(a + 4) / 65536.0, g.s32(a + 8) / 65536.0};
}

double distance_between(const Vec3& a, const Vec3& b) {
  return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
}

// Turns from a to b around one axis. False if they are too different to have
// been a movement.
bool turn(const Matrix& a, const Matrix& b, double t, Matrix& out) {
  // d = transposed a, times b: the rotation, applied from the right.
  Matrix d{};
  for (size_t r = 0; r < 3; ++r)
    for (size_t c = 0; c < 3; ++c)
      for (size_t i = 0; i < 3; ++i) d[3*r + c] += a[3*i + r] * b[3*i + c];
  const double x = (d[7] - d[5]) / 2, y = (d[2] - d[6]) / 2, z = (d[3] - d[1]) / 2;
  const double sine = std::sqrt(x*x + y*y + z*z), cosine = (d[0] + d[4] + d[8] - 1) / 2;
  if (cosine < 0.6) return false;
  if (sine < 1e-5) { out = b; return true; }
  const double angle = std::atan2(sine, cosine) * t, s = std::sin(angle), c = std::cos(angle);
  const double n[3] = {x / sine, y / sine, z / sine};
  const Matrix k = {0, -n[2], n[1], n[2], 0, -n[0], -n[1], n[0], 0};
  Matrix rotation{};
  for (size_t r = 0; r < 3; ++r)
    for (size_t q = 0; q < 3; ++q)
      rotation[3*r + q] = (r == q ? c : 0) + s * k[3*r + q] + (1 - c) * n[r] * n[q];
  out = {};
  for (size_t r = 0; r < 3; ++r)
    for (size_t q = 0; q < 3; ++q)
      for (size_t i = 0; i < 3; ++i) out[3*r + q] += a[3*r + i] * rotation[3*i + q];
  return true;
}

class Recorder {
public:
  explicit Recorder(const Guest& guest) : g(guest) {}
  Frame frame;

  void add(uint32_t node) {
    if (!seen_.insert(node).second) return;
    if (seen_.size() > 5000) throw std::runtime_error("too many objects");
    Object o{};
    switch (g.u32(node + 48)) {
      case 0x89D6: o.kind = Object::Kind::Static; break;
      case 0x8A46: o.kind = Object::Kind::Rotated; break;
      case 0x8AB6: o.kind = Object::Kind::Shadow; break;
      case 0x24CBE: o.kind = Object::Kind::Explosion; break;
      default: throw std::runtime_error("unknown draw routine");
    }
    o.node = node;
    o.position = read_position(g, node + 14);
    if (o.kind == Object::Kind::Explosion) {
      o.sprite = explosion(g, node);
    } else {
      o.model = g.u32(node + 44);
      o.flags = g.u16(node + 56);
      if (o.kind != Object::Kind::Static) o.rotation = read_matrix(g, node + 58);
    }
    frame.objects.push_back(o);
  }

  // Everything the game has looked at: what it draws...
  void tree(uint32_t node, int depth = 0) {
    if (depth > 1000) throw std::runtime_error("the object tree has a loop");
    for (; node; node = g.u32(node + 4)) {
      if (seen_.count(node)) throw std::runtime_error("the object tree has a loop");
      const uint32_t child = g.u32(node + 8);
      add(node);
      if (child) tree(child, depth + 1);
    }
  }
  // ... and what is not in the view.
  void hidden(uint32_t node) {
    for (; node && !seen_.count(node); node = g.u32(node + 4)) add(node);
  }

  // The scenery, k-d trees split by X and Z in turn.
  void scenery(double range) {
    uint32_t list = g.u32(0x28082);
    for (int i = 0; i < 100; ++i, list += 4) {
      const uint32_t root = g.u32(list);
      if (int32_t(root) < 0) return;
      branch(g.u32(root), range, 0);
    }
  }

private:
  const Guest& g;
  std::unordered_set<uint32_t> seen_;

  void branch(uint32_t node, double range, int depth) {
    if (!node) return;
    if (depth > 1000) throw std::runtime_error("the scenery has a loop");
    const Vec3 at = read_position(g, node + 14);
    // In one mode the game shows only the most important objects.
    const bool wanted = !g.u16(0x13110) || g.s16(node + 0x4E) >= 1000;
    if (wanted && std::abs(at[0] - frame.camera[0]) <= range && std::abs(at[2] - frame.camera[2]) <= range) add(node);
    branch(g.u32(node + 80), range, depth + 1);
    branch(g.u32(node + 84), range, depth + 1);
  }
};

}  // namespace

Frame record(const Guest& g, double distance) {
  Recorder r(g);
  Frame& f = r.frame;
  f.viewport = Scene(g).viewport();
  f.view = g.u16(0x11ABE);
  f.camera = read_position(g, 0x8E04);
  f.matrix = read_matrix(g, 0x8E10);
  r.tree(g.u32(0xA6CE));
  r.hidden(g.u32(0xA6D2));
  if (distance > 1) r.scenery(g.s16(0x88F8) * distance);
  return std::move(r.frame);
}

Frame interpolate(const Frame& a, const Frame& b, double t) {
  const bool same = a.view == b.view && a.viewport.max_y == b.viewport.max_y && a.viewport.center_y == b.viewport.center_y;
  Frame f = b;
  if (t >= 1 || !same || distance_between(a.camera, b.camera) > JUMP || !turn(a.matrix, b.matrix, t, f.matrix)) return b;
  auto between = [t](const Vec3& p, const Vec3& q) {
    Vec3 v;
    for (size_t i = 0; i < 3; ++i) v[i] = p[i] + (q[i] - p[i]) * t;
    return v;
  };
  f.camera = between(a.camera, b.camera);
  std::unordered_map<uint32_t, const Object*> before;
  for (const Object& o : a.objects) before[o.node] = &o;
  for (Object& o : f.objects) {
    const auto it = before.find(o.node);
    // Nodes are used again for other objects.
    if (it == before.end() || it->second->kind != o.kind || it->second->model != o.model ||
        distance_between(it->second->position, o.position) > JUMP) continue;
    o.position = between(it->second->position, o.position);
    if (o.kind == Object::Kind::Rotated || o.kind == Object::Kind::Shadow) {
      Matrix m;
      if (turn(it->second->rotation, o.rotation, t, m)) o.rotation = m;
    }
  }
  return f;
}

void draw(const Guest& g, const Frame& f, double distance, Painter& out) {
  // The camera's units are twice as long as those of the world.
  Matrix camera = f.matrix;
  for (double& c : camera) c /= 2;
  auto apply = [](const Matrix& m, const Vec3& v) {
    return Position{m[0]*v[0] + m[1]*v[1] + m[2]*v[2], m[3]*v[0] + m[4]*v[1] + m[5]*v[2], m[6]*v[0] + m[7]*v[1] + m[8]*v[2]};
  };

  // Which way is down.
  out.sky({camera[1], camera[4], camera[7]});
  if (f.camera[1] < 0 && f.camera[1] >= -0x2500) {
    for (int i = 0; i < 13; ++i)
      for (int j = 0; j < 13; ++j) {
        const double x = (std::floor(f.camera[0] / 512) + j - 6) * 512, z = (std::floor(f.camera[2] / 512) + i - 6) * 512;
        out.dot(apply(camera, {x - f.camera[0], -f.camera[1], z - f.camera[2]}));
      }
  }

  struct Item { const Object* object; Position at; double key; };
  std::vector<Item> items;
  for (const Object& o : f.objects) {
    const Position p = apply(camera, {o.position[0] - f.camera[0], o.position[1] - f.camera[1], o.position[2] - f.camera[2]});
    const double radius = o.kind == Object::Kind::Explosion ? 100 : g.s16(o.model + 20);
    const double x = std::abs(p.x), y = std::abs(p.y), z = std::abs(p.z);
    if ((p.z < 0 && z > radius) || x - radius > z || y - radius > z) continue;
    items.push_back({&o, p, std::max({x, y, z}) + radius});
  }
  std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.key > b.key; });

  for (const Item& item : items) {
    const Object& o = *item.object;
    if (o.kind == Object::Kind::Explosion) { out.sprite(g, o.sprite, item.at); continue; }

    // The first two of six levels are points.
    auto threshold = [&](uint32_t i) { return g.s16(o.model + 4 * i); };
    const double z = item.at.z / distance;
    if (z > threshold(1)) { out.point(g.u16(o.model + (z > threshold(0) ? 2u : 6u)) / 4, item.at, z <= threshold(0)); continue; }
    uint32_t level = 2;
    while (level < 5 && z <= threshold(level)) ++level;
    const uint32_t field = o.model + 4 * level + 2;
    const uint32_t mesh = field + 2 + uint32_t(int32_t(g.s16(field)));
    const int count = g.u16(mesh);
    if (!count) { out.point(g.u16(mesh + 2) / 4, item.at, true); continue; }

    Matrix m = camera;
    if (o.kind != Object::Kind::Static)
      for (size_t r = 0; r < 3; ++r)
        for (size_t c = 0; c < 3; ++c) {
          // A shadow has no height.
          const double height = o.kind == Object::Kind::Shadow ? 0 : o.rotation[3*c + 1];
          m[3*r + c] = camera[3*r] * o.rotation[3*c] + camera[3*r + 1] * height + camera[3*r + 2] * o.rotation[3*c + 2];
        }
    out.begin();
    for (int i = 0; i < count; ++i) {
      const uint32_t v = mesh + 2 + uint32_t(6 * i);
      const Position p = apply(m, {double(g.s16(v)), double(g.s16(v + 2)), double(g.s16(v + 4))});
      out.vertex({p.x + item.at.x, p.y + item.at.y, p.z + item.at.z});
    }
    int budget = PROGRAM_LIMIT;
    run_program(g, out, mesh + 2 + uint32_t(6 * count), o.flags, count, budget);
  }
}

}  // namespace did
