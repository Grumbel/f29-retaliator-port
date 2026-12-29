// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// An 80286 in real mode, without wait states or a prefetch queue. This is the
// interpreter of Papyrus Legends, which runs 32-bit protected mode, reduced to
// 16 bits: segments are paragraphs, offsets wrap and interrupts use the table at 0.
#pragma once

#include <array>
#include <cstdint>
#include <cstring>

namespace x86 {

enum Reg { AX, CX, DX, BX, SP, BP, SI, DI };
enum Seg { ES, CS, SS, DS };
enum Flag : uint16_t {
  FLAG_C = 1, FLAG_P = 4, FLAG_A = 0x10, FLAG_Z = 0x40, FLAG_S = 0x80,
  FLAG_T = 0x100, FLAG_I = 0x200, FLAG_D = 0x400, FLAG_O = 0x800,
};

constexpr uint32_t MEMORY = 1 << 20;

class Bus {
public:
  virtual ~Bus() = default;
  virtual uint8_t in8(uint16_t port) = 0;
  virtual void out8(uint16_t port, uint8_t v) = 0;
  // The window of the graphics card, 0 to 0xFFFF.
  virtual uint8_t video_read(uint32_t at) = 0;
  virtual void video_write(uint32_t at, uint8_t v) = 0;
  // The instruction F1 n, which only the BIOS of the port contains.
  virtual void service(uint8_t n) = 0;
  // An instruction marked in Cpu::hooks is about to be executed.
  virtual void hooked(uint32_t /*address*/) {}
  // A write to [watch_start, watch_start + watch_size) before it happens.
  virtual void watched(uint32_t /*address*/, uint8_t /*value*/) {}
};

class Cpu {
public:
  std::array<uint16_t, 8> r{};
  std::array<uint16_t, 4> seg{};
  uint16_t ip = 0;
  bool halted = false;    // until the next interrupt
  bool irq = false;       // an interrupt waits until they are on; run() returns then
  int64_t cycles = 0;     // instructions, and repetitions of string instructions

  Bus* bus = nullptr;
  uint8_t* memory = nullptr;  // MEMORY bytes
  uint8_t* hooks = nullptr;   // null, or MEMORY bytes; not 0 where bus->hooked() is called
  uint32_t watch_start = 0, watch_size = 0;

  uint16_t flags() const;
  void set_flags(uint16_t v);
  bool interrupts_on() const { return other_flags_ & FLAG_I; }

  // Executes until `cycles` reaches `until`, a HLT, stop(), or a waiting
  // interrupt can be taken.
  void run(int64_t until);
  void stop() { stop_ = true; }
  // Pushes the flags and CS:IP and goes to the handler.
  void interrupt(uint8_t vector);

  uint8_t get8(unsigned i) const { return uint8_t(r[i & 3] >> (i & 4) * 2); }
  void set8(unsigned i, uint8_t v) {
    const unsigned shift = (i & 4) * 2;
    r[i & 3] = uint16_t((r[i & 3] & ~(0xFFu << shift)) | unsigned(v) << shift);
  }

  static uint32_t linear(uint16_t segment, uint16_t offset) { return ((uint32_t(segment) << 4) + offset) & (MEMORY - 1); }
  uint8_t read8(uint16_t segment, uint16_t offset) {
    const uint32_t a = linear(segment, offset);
    if (a - 0xA0000 < 0x10000) [[unlikely]] return bus->video_read(a & 0xFFFF);
    return memory[a];
  }
  void write8(uint16_t segment, uint16_t offset, uint8_t v) {
    const uint32_t a = linear(segment, offset);
    if (a - 0xA0000 < 0x10000) [[unlikely]] { bus->video_write(a & 0xFFFF, v); return; }
    if (a - watch_start < watch_size) [[unlikely]] bus->watched(a, v);
    if (a < 0xF0000) memory[a] = v;  // above is the BIOS
  }
  uint16_t read16(uint16_t segment, uint16_t offset) {
    const uint32_t a = linear(segment, offset);
    if (offset != 0xFFFF && a < 0x9FFFF) [[likely]] return uint16_t(memory[a] | memory[a + 1] << 8);
    const uint8_t low = read8(segment, offset);
    return uint16_t(low | read8(segment, uint16_t(offset + 1)) << 8);
  }
  void write16(uint16_t segment, uint16_t offset, uint16_t v) {
    const uint32_t a = linear(segment, offset);
    if (offset != 0xFFFF && a < 0x9FFFF && !watch_size) [[likely]] {
      memory[a] = uint8_t(v);
      memory[a + 1] = uint8_t(v >> 8);
      return;
    }
    write8(segment, offset, uint8_t(v));
    write8(segment, uint16_t(offset + 1), uint8_t(v >> 8));
  }
  void push(uint16_t v) { r[SP] = uint16_t(r[SP] - 2); write16(seg[SS], r[SP], v); }
  uint16_t pop() { const uint16_t v = read16(seg[SS], r[SP]); r[SP] = uint16_t(r[SP] + 2); return v; }

private:
  void step();
  void string(unsigned opcode, int repeat, uint16_t from);
  void adjust_decimal(unsigned opcode, unsigned base);
  bool condition(unsigned code) const;
  void set_status(uint16_t flags);

  template <class T> T logic(T v);
  template <class T> T add(T a, T b, uint32_t carry);
  template <class T> T sub(T a, T b, uint32_t borrow);
  template <class T> T step_by_one(T a, bool down);
  template <class T> T alu(unsigned operation, T a, T b);
  template <class T> T shift(unsigned operation, T a, unsigned count);

  uint32_t flag_c() const { return carries_ >> 31; }
  uint32_t flag_o() const { return (carries_ ^ carries_ << 1) >> 31; }
  uint32_t flag_z() const { return result_ == 0; }
  uint32_t flag_s() const { return result_ >> 31 ^ (carries_ & 1); }
  uint32_t flag_a() const { return carries_ >> 3 & 1; }
  uint32_t flag_p() const { return !__builtin_parity((result_ ^ carries_ >> 8) & 0xFF); }
  static uint32_t make_carries(uint32_t carry, uint32_t overflow) { return carry << 31 | (carry ^ overflow) << 30; }
  void set_co(uint32_t carry, uint32_t overflow) { carries_ = (carries_ & 0x3FFFFFFF) | make_carries(carry, overflow); }

  // Flags are kept as the last result, sign-extended, and carries. Bit 31 of the
  // carries is CF and bit 30 is CF ^ OF. Bit 3 is AF. Bit 0 inverts SF and bits
  // 8 to 15 change the byte whose parity is PF.
  uint32_t result_ = 1, carries_ = 0;
  uint16_t other_flags_ = 0;  // the rest, in place
  bool stop_ = false;
  bool shadow_ = false;       // no interrupt after loading SS
};

}  // namespace x86
