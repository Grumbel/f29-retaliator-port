// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Build against either port. Compare a native transform with the guest's
// scratch buffer before the next object overwrites it. See docs/rendering.md.
#include "amiga/machine.hpp"
#include "disk_store.hpp"
#include "slots.hpp"

#include <cstdio>
#include <memory>
#include <stdexcept>

namespace {

constexpr bool ROBO = DiskStore::DISKS == 3;

class Trace final : public amiga::Observer {
public:
  explicit Trace(amiga::Machine& m) {
    m.add_observer(this);
    if (ROBO) {
      for (auto pc : {0x7aed8, 0x7aef6, 0x7a866, 0x7a78a, 0x7a8e2, 0x7a8f6, 0x7a842, 0x7a856,
                      0x7b086, 0x7b5a0, 0x7c878, 0x7c850}) m.hook(this, pc);
    } else {
      for (auto pc : {0xa764, 0xa77c, 0x8cc0, 0x8d22, 0x8d74, 0x8dc4, 0x8d20, 0x8d72, 0x8dc2,
                      0x8e02, 0x996a, 0x9a72, 0xa6cc}) m.hook(this, pc);
    }
  }

  void execute(amiga::Machine& m, uint32_t pc) override {
    auto& a = m.cpu.a;
    switch (pc) {
      case 0xa764: case 0x7aed8:
        printf("tree %llu\n", static_cast<unsigned long long>(m.frame_count()));
        break;
      case 0xa77c: case 0x7aef6:
        printf("object %06x %06x %06x\n", a[1], m.read32(a[1] + (ROBO ? 22 : 44)), a[0]);
        break;
      case 0x996a: case 0x9a72: case 0x7b086: case 0x7b5a0:
        printf("op %06x %06x %04x\n", pc, a[0], m.read16(a[0]));
        break;
      case 0xa6cc: case 0x7c878: case 0x7c850:
        spans(m, ROBO ? a[7] : a[1]);
        break;
      case 0x8cc0: case 0x8d22: case 0x8d74: case 0x8dc4: case 0x7a866: case 0x7a78a:
        begin(m, pc);
        break;
      default:
        // A savestate may start in the middle of a transform.
        if (count_) check(m);
    }
  }

  unsigned vertices = 0, batches = 0, fills = 0;

private:
  uint32_t entry_ = 0, input_ = 0, count_ = 0;
  int16_t matrix_[3][3]{};
  uint32_t translation_[3]{};

  void begin(amiga::Machine& m, uint32_t pc) {
    entry_ = pc;
    input_ = m.cpu.a[0];
    count_ = uint16_t(m.cpu.d[0]);
    if (input_ >= m.ram_size || count_ > (m.ram_size - input_) / 6)
      throw std::runtime_error("invalid vertex buffer");
    const uint32_t matrix = ROBO ? m.cpu.a[2] : 0x8e22;
    const bool shadow = pc == 0x8d22 || pc == 0x8dc4;
    for (int i = 0; i < 3; ++i) {
      translation_[i] = ROBO ? m.cpu.a[4+i] : m.read32(0x8e34 + 4*i);
      for (int j = 0; j < 3; ++j)
        matrix_[i][j] = shadow && (i == 1 || j == 1) ? 0 : int16_t(m.read16(matrix + 6*i + 2*j));
    }
  }

  void check(amiga::Machine& m) {
    const bool near = entry_ == 0x8d74 || entry_ == 0x8dc4;
    uint32_t out = ROBO ? 0x7d956 : near ? 0x8e4c : 0x8e46;
    const uint32_t center = ROBO ? 0x7905c : 0x9eba;
    for (uint32_t v = 0; v < count_; ++v) {
      // Accumulate modulo 2^32, like ADD.L on the 68000.
      uint32_t p[3];
      for (int i = 0; i < 3; ++i) {
        p[i] = translation_[i];
        for (int j = 0; j < 3; ++j)
          p[i] += matrix_[i][j] * int16_t(m.read16(input_ + 6*v + 2*j));
      }
      auto expect = [&](uint16_t value) {
        if (value != m.read16(out)) {
          fprintf(stderr, "pc=%06x source=%06x vertex=%u address=%06x expected=%04x actual=%04x\n",
                  entry_, input_, v, out, value, m.read16(out));
          throw std::runtime_error("transform mismatch");
        }
        out += 2;
      };
      if (near || ROBO) {
        for (uint32_t c : p) {
          expect(c >> 16);
          expect(c);
        }
      }
      if (near) continue;
      const int z = int16_t(p[2] >> 16);
      if (ROBO && z < 16) {
        expect(0xffff);
        expect(0);
        expect(0);
        continue;
      }
      if (ROBO) expect(0);
      if (!z) throw std::runtime_error("zero projection depth");
      for (int i = 0; i < 2; ++i) {
        const int n = int32_t(p[i]) >> 8;
        const int q = n / z;
        // DIVS leaves the dividend intact on quotient overflow.
        expect(m.read16(center + 2*i) + (q < -32768 || q > 32767 ? n : q));
      }
      if (!ROBO) expect(z);
    }
    printf("vertices %06x %06x %u %u %u", entry_, input_, count_, m.read16(center), m.read16(center + 2));
    for (auto& row : matrix_) for (int16_t coefficient : row) printf(" %d", coefficient);
    for (uint32_t t : translation_) printf(" %d", int32_t(t));
    printf("\n");
    vertices += count_;
    ++batches;
    count_ = 0;
  }

  void spans(amiga::Machine& m, uint32_t address) {
    printf("fill %06x %u", m.cpu.a[4], m.read16(address) / (ROBO ? 2 : 4));
    for (unsigned row = 0; row <= 200; ++row) {
      address += 2;
      const int left = int16_t(m.read16(address));
      address += 2;
      const int right = int16_t(m.read16(address));
      if (ROBO ? right < left : left < 0) {
        printf("\n");
        ++fills;
        return;
      }
      printf(" %d,%d", left, right);
    }
    throw std::runtime_error("unterminated span list");
  }
};

}  // namespace

int main(int argc, char** argv) {
  user_dirs_init("f29rx");
  if (argc != 3) {
    fprintf(stderr, "Usage: %s DISKS IN_GAME.state > trace.txt\n", argv[0]);
    return 2;
  }
  DiskStore store;
  media::Game game;
  std::string error;
  if (!store.open({argv[1]}, DiskStore::Which::Amiga, false, game, error)) { fprintf(stderr, "%s\n", error.c_str()); return 1; }
  auto machine = std::make_unique<amiga::Machine>(amiga::Machine::Config{});
  if (!machine->boot({std::move(game.disk)})) return 1;
  error = read_state(argv[2], *machine, store.checksum());
  if (!error.empty()) {
    fprintf(stderr, "%s\n", error.c_str());
    return 1;
  }
  if (machine->read32(ROBO ? 0x7aed8 : 0xa764) != (ROBO ? 0x203ae1aa : 0x203aff68)) {
    fprintf(stderr, "Expected an in-game state with the supported renderer loaded\n");
    return 1;
  }
  Trace trace(*machine);
  try {
    for (int frame = 0; frame < 50 && !machine->halted(); ++frame) machine->run_frame();
  } catch (const std::runtime_error& e) {
    fprintf(stderr, "%s\n", e.what());
    return 1;
  }
  fprintf(stderr, "Checked %u vertices in %u batches, traced %u polygon fills\n",
          trace.vertices, trace.batches, trace.fills);
  return machine->halted() || trace.vertices == 0;
}
