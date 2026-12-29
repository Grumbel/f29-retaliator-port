// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Runs the real mode part of the SingleStepTests 80286 suite
// (https://github.com/SingleStepTests/80286) against the interpreter.
// Usage: x86_sst <v1_real_mode/XX.MOO.gz>...
// Tests of what the interpreter leaves out are skipped: segment limits
// (exception 13), memory above 1 MB and the area of the BIOS.
#include "x86/cpu.hpp"

#include <zlib.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {

struct RamBus : x86::Bus {
  std::vector<uint8_t> memory = std::vector<uint8_t>(x86::MEMORY);
  uint8_t in8(uint16_t) override { return 0xFF; }
  void out8(uint16_t, uint8_t) override {}
  uint8_t video_read(uint32_t at) override { return memory[0xA0000 + at]; }
  void video_write(uint32_t at, uint8_t v) override { memory[0xA0000 + at] = v; }
  void service(uint8_t) override {}
};

struct State {
  uint16_t r[14] = {};  // ax bx cx dx cs ss ds es sp bp si di ip flags
  std::vector<std::pair<uint32_t, uint8_t>> ram;
};

struct Reader {
  const uint8_t *p, *end;
  uint32_t get(int n) {
    uint32_t v = 0;
    for (int i = 0; i < n && p < end; ++i) v |= uint32_t(*p++) << (8 * i);
    return v;
  }
  // The next chunk: its name and contents.
  bool chunk(std::string& name, Reader& in) {
    if (end - p < 8) return false;
    name.assign(reinterpret_cast<const char*>(p), 4);
    p += 4;
    const uint32_t size = get(4);
    if (size > size_t(end - p)) return false;
    in = {p, p + size};
    p += size;
    return true;
  }
};

void read_state(Reader in, State& s) {
  std::string name;
  for (Reader c{}; in.chunk(name, c);) {
    if (name == "REGS") {
      const uint32_t mask = c.get(2);
      for (int i = 0; i < 14; ++i) if (mask >> i & 1) s.r[i] = uint16_t(c.get(2));
    } else if (name == "RAM ") {
      for (uint32_t n = c.get(4); n; --n) { const uint32_t a = c.get(4); s.ram.emplace_back(a, uint8_t(c.get(1))); }
    }
  }
}

// Flags that Intel leaves undefined after this instruction.
uint16_t undefined(uint8_t opcode, uint8_t modrm, bool one) {
  using namespace x86;
  const int op = modrm >> 3 & 7;
  constexpr uint16_t ALL = FLAG_C | FLAG_P | FLAG_A | FLAG_Z | FLAG_S | FLAG_O;
  switch (opcode) {
    case 0x27: case 0x2F: return FLAG_O;
    case 0x37: case 0x3F: return FLAG_O | FLAG_S | FLAG_Z | FLAG_P;
    case 0xD4: case 0xD5: return FLAG_O | FLAG_A | FLAG_C;
    case 0x69: case 0x6B: return FLAG_S | FLAG_Z | FLAG_A | FLAG_P;
    case 0xF6: case 0xF7: return op < 2 ? uint16_t(FLAG_A) : op >= 6 ? ALL : op >= 4 ? uint16_t(FLAG_S | FLAG_Z | FLAG_A | FLAG_P) : uint16_t(0);
    case 0xC0: case 0xC1: case 0xD0: case 0xD1: case 0xD2: case 0xD3:
      return uint16_t((op >= 4 ? FLAG_A : 0) | (one ? 0 : FLAG_O));
    case 0x84: case 0x85: case 0xA8: case 0xA9: return FLAG_A;
    case 0x80: case 0x81: case 0x82: case 0x83: return op == 1 || op == 4 || op == 6 ? FLAG_A : 0;
    default: return opcode < 0x40 && (opcode & 7) < 6 && ((opcode >> 3) == 1 || (opcode >> 3) == 4 || (opcode >> 3) == 6) ? FLAG_A : 0;
  }
}

}  // namespace

int main(int argc, char** argv) {
  RamBus bus;
  int bad_files = 0;
  for (int f = 1; f < argc; ++f) {
    std::vector<uint8_t> data;
    gzFile in = gzopen(argv[f], "rb");
    if (!in) { std::fprintf(stderr, "cannot read %s\n", argv[f]); return 2; }
    uint8_t block[65536];
    for (int n; (n = gzread(in, block, sizeof block)) > 0;) data.insert(data.end(), block, block + n);
    gzclose(in);

    Reader file{data.data(), data.data() + data.size()};
    int passed = 0, failed = 0, skipped = 0;
    std::string name, first;
    for (Reader c{}; file.chunk(name, c);) {
      if (name != "TEST") continue;
      c.get(4);
      State before, after;
      std::string title;
      std::vector<uint8_t> bytes;
      int exception = -1;
      uint32_t pushed_flags = ~0u;
      for (Reader d{}; c.chunk(name, d);) {
        if (name == "NAME") { const uint32_t n = d.get(4); title.assign(reinterpret_cast<const char*>(d.p), std::min<size_t>(n, size_t(d.end - d.p))); }
        else if (name == "BYTS") { for (uint32_t n = d.get(4); n; --n) bytes.push_back(uint8_t(d.get(1))); }
        else if (name == "INIT") { read_state(d, before); after = before; after.ram.clear(); }
        else if (name == "FINA") read_state(d, after);
        else if (name == "EXCP") { exception = int(d.get(1)); pushed_flags = d.get(4); }
      }
      auto high = [](const std::pair<uint32_t, uint8_t>& m) { return m.first >= 0xF0000; };
      if (exception == 13 || exception == 12 || exception == 9 || std::any_of(before.ram.begin(), before.ram.end(), high) ||
          std::any_of(after.ram.begin(), after.ram.end(), high)) { ++skipped; continue; }

      x86::Cpu cpu;
      cpu.bus = &bus;
      cpu.memory = bus.memory.data();
      const uint16_t* r = before.r;
      cpu.r = {r[0], r[2], r[3], r[1], r[8], r[9], r[10], r[11]};
      cpu.seg = {r[7], r[4], r[5], r[6]};
      cpu.ip = r[12];
      cpu.set_flags(r[13]);
      for (const auto& [a, v] : before.ram) bus.memory[a] = v;
      cpu.run(5000);

      size_t at = 0;
      while (at + 1 < bytes.size() && ((bytes[at] & 0xE7) == 0x26 || bytes[at] == 0xF0 || (bytes[at] & 0xFE) == 0xF2)) ++at;
      const uint8_t opcode = bytes[at], modrm = at + 1 < bytes.size() ? bytes[at + 1] : 0;
      uint16_t ignore = exception >= 0 ? 0 : undefined(opcode, modrm, (opcode & 0xFE) == 0xD0);
      const uint16_t ignore_pushed = exception >= 0 ? undefined(opcode, modrm, false) : 0;
      const uint16_t now[14] = {cpu.r[0], cpu.r[3], cpu.r[1], cpu.r[2], cpu.seg[1], cpu.seg[2], cpu.seg[3], cpu.seg[0],
                                cpu.r[4], cpu.r[5], cpu.r[6], cpu.r[7], cpu.ip, cpu.flags()};
      std::string wrong;
      static const char* const NAMES[] = {"ax", "bx", "cx", "dx", "cs", "ss", "ds", "es", "sp", "bp", "si", "di", "ip", "flags"};
      char text[96];
      if (exception >= 0) ignore = uint16_t(ignore | ignore_pushed);
      for (int i = 0; i < 14; ++i)
        if ((now[i] ^ after.r[i]) & ~(i == 13 ? ignore : 0)) {
          std::snprintf(text, sizeof text, " %s=%04x not %04x", NAMES[i], now[i], after.r[i]);
          wrong += text;
        }
      for (const auto& [a, v] : after.ram) {
        uint8_t mask = 0xFF;
        if (a == pushed_flags) mask = uint8_t(~ignore_pushed);
        if (a == pushed_flags + 1) mask = uint8_t(~(ignore_pushed >> 8));
        if ((bus.memory[a] ^ v) & mask) {
          std::snprintf(text, sizeof text, " [%05x]=%02x not %02x", a, bus.memory[a], v);
          wrong += text;
        }
      }
      for (const auto& m : before.ram) bus.memory[m.first] = 0;
      for (const auto& m : after.ram) bus.memory[m.first] = 0;
      if (wrong.empty()) ++passed;
      else if (!failed++) first = title + ":" + wrong;
    }
    const std::string path = argv[f];
    std::printf("%s %s: %d passed, %d failed, %d skipped%s%s\n", failed ? "FAIL" : "ok", path.substr(path.rfind('/') + 1).c_str(),
                passed, failed, skipped, failed ? "; first: " : "", first.c_str());
    bad_files += failed != 0;
  }
  return bad_files != 0;
}
