// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "x86/cpu.hpp"

#include <type_traits>

namespace x86 {

// ---- flags ---------------------------------------------------------------

uint16_t Cpu::flags() const {
  return uint16_t(other_flags_ | 2 | flag_c() | flag_p() << 2 | flag_a() << 4 | flag_z() << 6 | flag_s() << 7 |
                  flag_o() << 11);
}

void Cpu::set_status(uint16_t f) {
  result_ = f & FLAG_Z ? 0 : 0x100;
  carries_ = make_carries(f & FLAG_C, f >> 11 & 1) | (f & FLAG_A ? 8 : 0) | (f >> 7 & 1) | (f & FLAG_P ? 0 : 0x100);
}

void Cpu::set_flags(uint16_t f) {
  set_status(f);
  other_flags_ = f & (FLAG_T | FLAG_I | FLAG_D);  // in real mode the top bits stay 0
}

bool Cpu::condition(unsigned code) const {
  bool v;
  switch (code >> 1 & 7) {
    case 0: v = flag_o(); break;
    case 1: v = flag_c(); break;
    case 2: v = flag_z(); break;
    case 3: v = flag_c() | flag_z(); break;
    case 4: v = flag_s(); break;
    case 5: v = flag_p(); break;
    case 6: v = flag_s() ^ flag_o(); break;
    default: v = flag_z() | (flag_s() ^ flag_o()); break;
  }
  return v != bool(code & 1);
}

// ---- arithmetic for bytes and words ----------------------------------------

template <class T> static uint32_t extend(T v) { return uint32_t(int32_t(std::make_signed_t<T>(v))); }

template <class T> T Cpu::logic(T v) {
  result_ = extend(v);
  carries_ = 0;
  return v;
}

template <class T> T Cpu::add(T a, T b, uint32_t carry) {
  const T r = T(a + b + carry);
  const uint32_t c = uint32_t((a & b) | ((a | b) & ~r));
  result_ = extend(r);
  carries_ = (c << (32 - 8 * sizeof(T)) & 0xC0000000) | (c & 8);
  return r;
}

template <class T> T Cpu::sub(T a, T b, uint32_t borrow) {
  const T r = T(a - b - borrow);
  const uint32_t c = uint32_t((~a & b) | (~(a ^ b) & r));
  result_ = extend(r);
  carries_ = (c << (32 - 8 * sizeof(T)) & 0xC0000000) | (c & 8);
  return r;
}

template <class T> T Cpu::step_by_one(T a, bool down) {  // INC and DEC keep CF
  const uint32_t carry = flag_c();
  const T r = down ? sub<T>(a, 1, 0) : add<T>(a, 1, 0);
  carries_ = (carries_ & 8) | make_carries(carry, flag_o());
  return r;
}

template <class T> T Cpu::alu(unsigned operation, T a, T b) {
  switch (operation) {
    case 0: return add<T>(a, b, 0);
    case 1: return logic<T>(a | b);
    case 2: return add<T>(a, b, flag_c());
    case 3: return sub<T>(a, b, flag_c());
    case 4: return logic<T>(a & b);
    case 5: return sub<T>(a, b, 0);
    case 6: return logic<T>(a ^ b);
    default: sub<T>(a, b, 0); return a;  // CMP
  }
}

template <class T> T Cpu::shift(unsigned operation, T a, unsigned count) {
  constexpr unsigned bits = 8 * sizeof(T);
  constexpr T top = T(1u << (bits - 1));
  count &= 31;
  if (!count) return a;
  T r, last;
  uint32_t carry;
  switch (operation) {
    case 0:  // ROL
      count %= bits;
      r = count ? T(a << count | a >> (bits - count)) : a;
      set_co(r & 1, (r & 1) ^ (r >> (bits - 1) & 1));
      return r;
    case 1:  // ROR
      count %= bits;
      r = count ? T(a >> count | a << (bits - count)) : a;
      set_co(r >> (bits - 1) & 1, T(r ^ T(r << 1)) >> (bits - 1) & 1);
      return r;
    case 2:    // RCL
    case 3: {  // RCR
      count %= bits + 1;
      if (!count) {
        if (operation == 2) set_co(flag_c(), flag_c() ^ (a >> (bits - 1) & 1));
        else set_co(flag_c(), T(a ^ T(a << 1)) >> (bits - 1) & 1);
        return a;
      }
      const uint64_t mask = (uint64_t(2) << bits) - 1;
      uint64_t all = uint64_t(flag_c()) << bits | a;
      const unsigned left = operation == 2 ? count : bits + 1 - count;
      all = (all << left | all >> (bits + 1 - left)) & mask;
      r = T(all);
      carry = uint32_t(all >> bits);
      set_co(carry, operation == 2 ? carry ^ (r >> (bits - 1) & 1) : T(r ^ T(r << 1)) >> (bits - 1) & 1);
      return r;
    }
    case 5:  // SHR
      last = count > bits ? T(0) : T(a >> (count - 1));
      r = T(last >> 1);
      carry = last & 1;
      break;
    case 7:  // SAR
      last = T(int32_t(std::make_signed_t<T>(a)) >> (count - 1));
      r = T(int32_t(std::make_signed_t<T>(a)) >> count);
      carry = last & 1;
      break;
    default:  // SHL
      last = count > bits ? T(0) : T(uint32_t(a) << (count - 1));
      r = T(last << 1);
      carry = !!(last & top);
      break;
  }
  result_ = extend(r);
  carries_ = make_carries(carry, !!((last ^ r) & top));
  return r;
}

void Cpu::adjust_decimal(unsigned opcode, unsigned base) {
  uint8_t al = uint8_t(r[AX]);
  const uint8_t ah = uint8_t(r[AX] >> 8);
  uint32_t carry = flag_c();
  const uint32_t adjust = (al & 15) > 9 || flag_a();
  switch (opcode) {
    case 0x27:    // DAA
    case 0x2F: {  // DAS
      uint8_t change = adjust ? 6 : 0;
      if (al > 0x99 || carry) { change |= 0x60; carry = 1; }
      else if (opcode == 0x2F && al < change) carry = 1;
      al = uint8_t(opcode == 0x27 ? al + change : al - change);
      set8(AX, al);
      result_ = extend(al);
      carries_ = make_carries(carry, 0) | adjust << 3;
      break;
    }
    case 0x37:    // AAA
    case 0x3F: {  // AAS
      unsigned ax = r[AX];
      if (adjust) ax = opcode == 0x37 ? ax + 0x106 : ax - 0x106;
      r[AX] = uint16_t(ax & 0xFF0F);
      set_status(uint16_t((flags() & ~(FLAG_C | FLAG_A)) | (adjust ? FLAG_C | FLAG_A : 0)));
      break;
    }
    case 0xD4:  // AAM, base is not 0
      r[AX] = uint16_t(al / base << 8 | al % base);
      logic<uint8_t>(uint8_t(al % base));
      break;
    case 0xD5:  // AAD
      al = uint8_t(al + ah * base);
      r[AX] = al;
      logic<uint8_t>(al);
      break;
  }
}

// ---- instructions ----------------------------------------------------------

void Cpu::interrupt(uint8_t vector) {
  push(flags());
  push(seg[CS]);
  push(ip);
  other_flags_ &= uint16_t(~(FLAG_I | FLAG_T));
  ip = read16(0, uint16_t(vector * 4));
  seg[CS] = read16(0, uint16_t(vector * 4 + 2));
  halted = false;
}

void Cpu::string(unsigned opcode, int repeat, uint16_t from) {
  const bool wide = opcode & 1;
  const uint16_t step = uint16_t(other_flags_ & FLAG_D ? (wide ? -2 : -1) : (wide ? 2 : 1));
  const uint16_t to = seg[ES];
  const unsigned kind = opcode & 0xFE;
  if (repeat && !r[CX]) return;
  auto load = [&](uint16_t s, uint16_t at) { return wide ? read16(s, at) : uint16_t(read8(s, at)); };
  auto store = [&](uint16_t at, uint16_t v) { if (wide) write16(to, at, v); else write8(to, at, uint8_t(v)); };
  auto advance = [&](Reg i) { r[i] = uint16_t(r[i] + step); };
  for (bool done = false; !done;) {
    switch (kind) {
      case 0xA4: store(r[DI], load(from, r[SI])); advance(SI); advance(DI); break;  // MOVS
      case 0xA6:    // CMPS
      case 0xAE: {  // SCAS
        const uint16_t a = kind == 0xA6 ? load(from, r[SI]) : r[AX], b = load(to, r[DI]);
        if (wide) sub<uint16_t>(a, b, 0);
        else sub<uint8_t>(uint8_t(a), uint8_t(b), 0);
        if (kind == 0xA6) advance(SI);
        advance(DI);
        done = repeat && bool(flag_z()) != (repeat == 0xF3);
        break;
      }
      case 0xAA: store(r[DI], r[AX]); advance(DI); break;  // STOS
      case 0xAC: {                                         // LODS
        const uint16_t v = load(from, r[SI]);
        if (wide) r[AX] = v;
        else set8(AX, uint8_t(v));
        advance(SI);
        break;
      }
      case 0x6C:  // INS
        write8(to, r[DI], bus->in8(r[DX]));
        if (wide) write8(to, uint16_t(r[DI] + 1), bus->in8(uint16_t(r[DX] + 1)));
        advance(DI);
        break;
      default: {  // OUTS
        const uint16_t v = load(from, r[SI]);
        bus->out8(r[DX], uint8_t(v));
        if (wide) bus->out8(uint16_t(r[DX] + 1), uint8_t(v >> 8));
        advance(SI);
        break;
      }
    }
    if (!repeat) return;
    ++cycles;
    if (!--r[CX]) done = true;
  }
}

inline void Cpu::step() {
  const uint16_t begin = ip;
  const uint16_t code = seg[CS];
  auto fetch8 = [&] { return memory[linear(code, ip++)]; };
  auto fetch16 = [&] { const uint8_t low = fetch8(); return uint16_t(low | fetch8() << 8); };
  auto fetch_signed = [&] { return uint16_t(int16_t(int8_t(fetch8()))); };
  auto fault = [&](uint8_t vector) { ip = begin; interrupt(vector); };

  int segment = -1, repeat = 0;
  unsigned modrm = 0;
  uint16_t address = 0, base = 0;

  auto data = [&] { return seg[segment < 0 ? unsigned(DS) : unsigned(segment)]; };
  auto decode = [&] {
    modrm = fetch8();
    if (modrm >= 0xC0) return;
    unsigned where = DS;
    switch (modrm & 7) {
      case 0: address = uint16_t(r[BX] + r[SI]); break;
      case 1: address = uint16_t(r[BX] + r[DI]); break;
      case 2: address = uint16_t(r[BP] + r[SI]); where = SS; break;
      case 3: address = uint16_t(r[BP] + r[DI]); where = SS; break;
      case 4: address = r[SI]; break;
      case 5: address = r[DI]; break;
      case 6:
        if (modrm < 0x40) address = fetch16();
        else { address = r[BP]; where = SS; }
        break;
      default: address = r[BX]; break;
    }
    if (modrm >= 0x80) address = uint16_t(address + fetch16());
    else if (modrm >= 0x40) address = uint16_t(address + fetch_signed());
    base = seg[segment < 0 ? where : unsigned(segment)];
  };
  auto reg = [&] { return modrm >> 3 & 7; };
  auto get_b = [&] { return modrm >= 0xC0 ? get8(modrm & 7) : read8(base, address); };
  auto get_w = [&] { return modrm >= 0xC0 ? r[modrm & 7] : read16(base, address); };
  auto put_b = [&](uint8_t v) { if (modrm >= 0xC0) set8(modrm & 7, v); else write8(base, address, v); };
  auto put_w = [&](uint16_t v) { if (modrm >= 0xC0) r[modrm & 7] = v; else write16(base, address, v); };
  auto jump_short = [&](bool taken) { const uint16_t d = fetch_signed(); if (taken) ip = uint16_t(ip + d); };
  auto in16 = [&](uint16_t port) { const uint8_t low = bus->in8(port); return uint16_t(low | bus->in8(uint16_t(port + 1)) << 8); };
  auto out16 = [&](uint16_t port, uint16_t v) { bus->out8(port, uint8_t(v)); bus->out8(uint16_t(port + 1), uint8_t(v >> 8)); };
  auto multiplied = [&](uint32_t low, bool overflow) { result_ = low; carries_ = overflow ? 0x80000000 : 0; };

  unsigned opcode;
  for (;;) {
    opcode = fetch8();
    if ((opcode & 0xE7) == 0x26) segment = int(opcode >> 3 & 3);
    else if ((opcode & 0xFE) == 0xF2) repeat = int(opcode);
    else if (opcode != 0xF0) break;
  }

#define EACH(n) case n: case n + 1: case n + 2: case n + 3: case n + 4: case n + 5: case n + 6: case n + 7
#define ALU(n, operation) \
    case n + 0: { decode(); const uint8_t v = alu<uint8_t>(operation, get_b(), get8(reg())); if (operation != 7) put_b(v); break; } \
    case n + 1: { decode(); const uint16_t v = alu<uint16_t>(operation, get_w(), r[reg()]); if (operation != 7) put_w(v); break; } \
    case n + 2: decode(); set8(reg(), alu<uint8_t>(operation, get8(reg()), get_b())); break; \
    case n + 3: decode(); r[reg()] = alu<uint16_t>(operation, r[reg()], get_w()); break; \
    case n + 4: set8(AX, alu<uint8_t>(operation, uint8_t(r[AX]), fetch8())); break; \
    case n + 5: r[AX] = alu<uint16_t>(operation, r[AX], fetch16()); break;

  switch (opcode) {
    ALU(0x00, 0) ALU(0x08, 1) ALU(0x10, 2) ALU(0x18, 3) ALU(0x20, 4) ALU(0x28, 5) ALU(0x30, 6) ALU(0x38, 7)

    case 0x27: case 0x2F: case 0x37: case 0x3F: adjust_decimal(opcode, 10); break;

    EACH(0x40): r[opcode & 7] = step_by_one<uint16_t>(r[opcode & 7], false); break;
    EACH(0x48): r[opcode & 7] = step_by_one<uint16_t>(r[opcode & 7], true); break;
    EACH(0x50): push(r[opcode & 7]); break;
    EACH(0x58): { const uint16_t v = pop(); r[opcode & 7] = v; break; }

    // Segment registers
    case 0x06: case 0x0E: case 0x16: case 0x1E: push(seg[opcode >> 3]); break;
    case 0x07: case 0x17: case 0x1F: seg[opcode >> 3] = pop(); shadow_ = opcode == 0x17; break;
    case 0x8C: decode(); if (reg() > 3) return fault(6); put_w(seg[reg()]); break;
    case 0x8E:
      decode();
      if (reg() > 3 || reg() == CS) return fault(6);
      seg[reg()] = get_w();
      shadow_ = reg() == SS;
      break;
    case 0xC4: case 0xC5: {
      decode();
      if (modrm >= 0xC0) return fault(6);
      const uint16_t v = read16(base, uint16_t(address + 2));
      r[reg()] = read16(base, address);
      seg[opcode == 0xC4 ? ES : DS] = v;
      break;
    }

    // Stack
    case 0x60: {
      const uint16_t old = r[SP];
      for (unsigned i = 0; i < 8; ++i) push(i == SP ? old : r[i]);
      break;
    }
    case 0x61:
      for (unsigned i = 8; i-- > 0;) { const uint16_t v = pop(); if (i != SP) r[i] = v; }
      break;
    case 0x68: push(fetch16()); break;
    case 0x6A: push(fetch_signed()); break;
    case 0x8F: { decode(); if (reg()) return fault(6); const uint16_t v = pop(); put_w(v); break; }
    case 0x9C: push(flags()); break;
    case 0x9D: set_flags(pop()); break;
    case 0xC8: {
      const uint16_t size = fetch16();
      const unsigned level = fetch8() & 31;
      push(r[BP]);
      const uint16_t frame = r[SP];
      for (unsigned i = 1; i < level; ++i) { r[BP] = uint16_t(r[BP] - 2); push(read16(seg[SS], r[BP])); }
      if (level) push(frame);
      r[BP] = frame;
      r[SP] = uint16_t(r[SP] - size);
      break;
    }
    case 0xC9: { r[SP] = r[BP]; const uint16_t v = pop(); r[BP] = v; break; }
    case 0x62: {
      decode();
      if (modrm >= 0xC0) return fault(6);
      const int16_t v = int16_t(r[reg()]);
      if (v < int16_t(read16(base, address)) || v > int16_t(read16(base, uint16_t(address + 2)))) return fault(5);
      break;
    }

    // Multiplication and division
    case 0x69: case 0x6B: {
      decode();
      const int32_t a = int16_t(get_w());
      const int32_t v = a * int16_t(opcode == 0x69 ? fetch16() : fetch_signed());
      r[reg()] = uint16_t(v);
      multiplied(extend(uint16_t(v)), v != int16_t(v));
      break;
    }
    case 0xF6: {
      decode();
      const uint8_t a = get_b();
      switch (reg()) {
        case 0: case 1: logic<uint8_t>(a & fetch8()); break;
        case 2: put_b(uint8_t(~a)); break;
        case 3: put_b(sub<uint8_t>(0, a, 0)); break;
        case 4: { const unsigned v = (r[AX] & 0xFFu) * a; r[AX] = uint16_t(v); multiplied(extend(uint8_t(v)), v > 0xFF); break; }
        case 5: { const int v = int8_t(r[AX]) * int8_t(a); r[AX] = uint16_t(v); multiplied(extend(uint8_t(v)), v != int8_t(v)); break; }
        case 6:
          if (!a || r[AX] / a > 0xFF) return fault(0);
          r[AX] = uint16_t(r[AX] % a << 8 | r[AX] / a);
          break;
        case 7: {
          const int n = int16_t(r[AX]), d = int8_t(a);
          if (!d || n / d != int8_t(n / d)) return fault(0);
          r[AX] = uint16_t(unsigned(n % d) << 8 | uint8_t(n / d));
          break;
        }
      }
      break;
    }
    case 0xF7: {
      decode();
      const uint16_t a = get_w();
      switch (reg()) {
        case 0: case 1: logic<uint16_t>(a & fetch16()); break;
        case 2: put_w(uint16_t(~a)); break;
        case 3: put_w(sub<uint16_t>(0, a, 0)); break;
        case 4: { const uint32_t v = uint32_t(r[AX]) * a; r[AX] = uint16_t(v); r[DX] = uint16_t(v >> 16); multiplied(extend(uint16_t(v)), v >> 16); break; }
        case 5: { const int32_t v = int16_t(r[AX]) * int16_t(a); r[AX] = uint16_t(v); r[DX] = uint16_t(uint32_t(v) >> 16); multiplied(extend(uint16_t(v)), v != int16_t(v)); break; }
        case 6: {
          const uint32_t n = uint32_t(r[DX]) << 16 | r[AX];
          if (r[DX] >= a) return fault(0);  // also if a is 0
          r[AX] = uint16_t(n / a);
          r[DX] = uint16_t(n % a);
          break;
        }
        case 7: {
          const int64_t n = int32_t(uint32_t(r[DX]) << 16 | r[AX]), d = int16_t(a);
          if (!d || n / d != int16_t(n / d)) return fault(0);
          r[AX] = uint16_t(n / d);
          r[DX] = uint16_t(n % d);
          break;
        }
      }
      break;
    }

    // Ports
    case 0xE4: set8(AX, bus->in8(fetch8())); break;
    case 0xE5: r[AX] = in16(fetch8()); break;
    case 0xE6: bus->out8(fetch8(), uint8_t(r[AX])); break;
    case 0xE7: out16(fetch8(), r[AX]); break;
    case 0xEC: set8(AX, bus->in8(r[DX])); break;
    case 0xED: r[AX] = in16(r[DX]); break;
    case 0xEE: bus->out8(r[DX], uint8_t(r[AX])); break;
    case 0xEF: out16(r[DX], r[AX]); break;

    case 0x6C: case 0x6D: case 0x6E: case 0x6F: case 0xA4: case 0xA5: case 0xA6: case 0xA7:
    case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF:
      string(opcode, repeat, data());
      break;

    // Jumps
    EACH(0x70): EACH(0x78): jump_short(condition(opcode & 15)); break;
    case 0xE0: case 0xE1: --r[CX]; jump_short(r[CX] && flag_z() == (opcode & 1)); break;
    case 0xE2: --r[CX]; jump_short(r[CX]); break;
    case 0xE3: jump_short(!r[CX]); break;
    case 0xEB: jump_short(true); break;
    case 0xE9: { const uint16_t d = fetch16(); ip = uint16_t(ip + d); break; }
    case 0xE8: { const uint16_t d = fetch16(); push(ip); ip = uint16_t(ip + d); break; }
    case 0xC2: { const uint16_t n = fetch16(); ip = pop(); r[SP] = uint16_t(r[SP] + n); break; }
    case 0xC3: ip = pop(); break;
    case 0x9A: case 0xEA: {
      const uint16_t to = fetch16(), segment_to = fetch16();
      if (opcode == 0x9A) { push(seg[CS]); push(ip); }
      ip = to;
      seg[CS] = segment_to;
      break;
    }
    case 0xCA: { const uint16_t n = fetch16(); ip = pop(); seg[CS] = pop(); r[SP] = uint16_t(r[SP] + n); break; }
    case 0xCB: ip = pop(); seg[CS] = pop(); break;
    case 0xCF: ip = pop(); seg[CS] = pop(); set_flags(pop()); break;
    case 0xCC: interrupt(3); break;
    case 0xCD: interrupt(fetch8()); break;
    case 0xCE: if (flag_o()) interrupt(4); break;
    case 0xF1:
      if (code != 0xF000) return fault(6);
      bus->service(fetch8());
      break;

    case 0xFE: {
      decode();
      if (reg() > 1) return fault(6);
      put_b(step_by_one<uint8_t>(get_b(), reg()));
      break;
    }
    case 0xFF: {
      decode();
      if (reg() == 7 || ((reg() == 3 || reg() == 5) && modrm >= 0xC0)) return fault(6);
      const uint16_t v = get_w();
      switch (reg()) {
        case 0: put_w(step_by_one<uint16_t>(v, false)); break;
        case 1: put_w(step_by_one<uint16_t>(v, true)); break;
        case 2: push(ip); ip = v; break;
        case 3: case 5: {
          const uint16_t to = read16(base, uint16_t(address + 2));
          if (reg() == 3) { push(seg[CS]); push(ip); }
          ip = v;
          seg[CS] = to;
          break;
        }
        case 4: ip = v; break;
        case 6: push(v); break;
      }
      break;
    }

    // Moves
    case 0x80: case 0x82: { decode(); const uint8_t a = get_b(), v = alu<uint8_t>(reg(), a, fetch8()); if (reg() != 7) put_b(v); break; }
    case 0x81: { decode(); const uint16_t a = get_w(), v = alu<uint16_t>(reg(), a, fetch16()); if (reg() != 7) put_w(v); break; }
    case 0x83: { decode(); const uint16_t a = get_w(), v = alu<uint16_t>(reg(), a, fetch_signed()); if (reg() != 7) put_w(v); break; }
    case 0x84: decode(); logic<uint8_t>(get_b() & get8(reg())); break;
    case 0x85: decode(); logic<uint16_t>(get_w() & r[reg()]); break;
    case 0x86: { decode(); const uint8_t v = get_b(); put_b(get8(reg())); set8(reg(), v); break; }
    case 0x87: { decode(); const uint16_t v = get_w(); put_w(r[reg()]); r[reg()] = v; break; }
    case 0x88: decode(); put_b(get8(reg())); break;
    case 0x89: decode(); put_w(r[reg()]); break;
    case 0x8A: decode(); set8(reg(), get_b()); break;
    case 0x8B: decode(); r[reg()] = get_w(); break;
    case 0x8D: decode(); if (modrm >= 0xC0) return fault(6); r[reg()] = address; break;
    EACH(0x90): { const uint16_t v = r[opcode & 7]; r[opcode & 7] = r[AX]; r[AX] = v; break; }
    case 0x98: r[AX] = uint16_t(int16_t(int8_t(r[AX]))); break;
    case 0x99: r[DX] = uint16_t(int16_t(r[AX]) >> 15); break;
    case 0x9B: break;
    case 0x9E: set_status(uint16_t((flags() & FLAG_O) | (r[AX] >> 8 & 0xD5))); break;
    case 0x9F: set8(4, uint8_t(flags())); break;
    case 0xA0: address = fetch16(); set8(AX, read8(data(), address)); break;
    case 0xA1: address = fetch16(); r[AX] = read16(data(), address); break;
    case 0xA2: address = fetch16(); write8(data(), address, uint8_t(r[AX])); break;
    case 0xA3: address = fetch16(); write16(data(), address, r[AX]); break;
    case 0xA8: logic<uint8_t>(uint8_t(r[AX]) & fetch8()); break;
    case 0xA9: logic<uint16_t>(r[AX] & fetch16()); break;
    EACH(0xB0): set8(opcode & 7, fetch8()); break;
    EACH(0xB8): r[opcode & 7] = fetch16(); break;
    case 0xC6: decode(); if (reg()) return fault(6); put_b(fetch8()); break;
    case 0xC7: decode(); if (reg()) return fault(6); put_w(fetch16()); break;
    case 0xD6: set8(AX, flag_c() ? 0xFF : 0); break;
    case 0xD7: set8(AX, read8(data(), uint16_t(r[BX] + (r[AX] & 0xFF)))); break;

    // Shifts
    case 0xC0: { decode(); const uint8_t a = get_b(); put_b(shift<uint8_t>(reg(), a, fetch8())); break; }
    case 0xC1: { decode(); const uint16_t a = get_w(); put_w(shift<uint16_t>(reg(), a, fetch8())); break; }
    case 0xD0: decode(); put_b(shift<uint8_t>(reg(), get_b(), 1)); break;
    case 0xD1: decode(); put_w(shift<uint16_t>(reg(), get_w(), 1)); break;
    case 0xD2: decode(); put_b(shift<uint8_t>(reg(), get_b(), get8(CX))); break;
    case 0xD3: decode(); put_w(shift<uint16_t>(reg(), get_w(), get8(CX))); break;

    EACH(0xD8): decode(); break;  // no coprocessor

    case 0xD4: { const uint8_t n = fetch8(); if (!n) return fault(0); adjust_decimal(opcode, n); break; }
    case 0xD5: adjust_decimal(opcode, fetch8()); break;
    case 0xF4: halted = true; break;
    case 0xF5: set_co(!flag_c(), flag_o()); break;
    case 0xF8: set_co(0, flag_o()); break;
    case 0xF9: set_co(1, flag_o()); break;
    case 0xFA: other_flags_ &= uint16_t(~FLAG_I); break;
    case 0xFB: shadow_ = !(other_flags_ & FLAG_I); other_flags_ |= FLAG_I; break;
    case 0xFC: other_flags_ &= uint16_t(~FLAG_D); break;
    case 0xFD: other_flags_ |= FLAG_D; break;

    default: return fault(6);
  }
#undef ALU
#undef EACH
}

void Cpu::run(int64_t until) {
  stop_ = false;
  while (cycles < until && !halted && !stop_ && !(irq && interrupts_on())) {
    if (hooks) [[unlikely]] {
      const uint32_t at = linear(seg[CS], ip);
      if (hooks[at]) {
        bus->hooked(at);
        if (stop_) return;
      }
    }
    do {
      shadow_ = false;
      step();
      ++cycles;
    } while (shadow_);
  }
}

}  // namespace x86
