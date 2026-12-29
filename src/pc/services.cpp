// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Loads the program, and answers its calls of the BIOS and of DOS. The interrupt
// table points to code at F000h that calls service() with the instruction F1.
#include "pc/machine.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace pc {

using namespace x86;

namespace {
constexpr uint16_t BIOS = 0xF000, STUBS = 0x1000, TIMER = 0x2000, KEYBOARD = 0x2010, MOUSE = 0x2020, EOI1 = 0x2040, EOI2 = 0x2050;
constexpr uint16_t PSP = 0x0800;          // where DOS puts the program
constexpr uint16_t MEMORY_END = 0xA000;
constexpr uint16_t FILE_TIME = 0x6000, FILE_DATE = (1990 - 1980) << 9 | 9 << 5 | 1;
constexpr uint8_t RETURN_FROM_MOUSE = 0x75;  // a service of its own
}  // namespace

void Machine::make_bios() {
  auto code = [this](uint16_t at, std::initializer_list<uint8_t> bytes) {
    std::copy(bytes.begin(), bytes.end(), ram_.begin() + (BIOS << 4) + at);
  };
  auto vector = [this](unsigned n, uint16_t at) {
    const uint8_t entry[4] = {uint8_t(at), uint8_t(at >> 8), uint8_t(BIOS & 0xFF), uint8_t(BIOS >> 8)};
    std::copy(entry, entry + 4, ram_.begin() + n * 4);
  };
  for (unsigned n = 0; n < 256; ++n) {
    code(uint16_t(STUBS + n * 4), {0xF1, uint8_t(n), 0xCF});  // iret
    vector(n, uint16_t(STUBS + n * 4));
  }
  // The timer counts and the keyboard is read; then the end of the interrupt.
  code(TIMER, {0xF1, 0x08, 0x50, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF});
  code(KEYBOARD, {0x50, 0xE4, 0x60, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF});
  code(EOI1, {0x50, 0xB0, 0x20, 0xE6, 0x20, 0x58, 0xCF});
  code(EOI2, {0x50, 0xB0, 0x20, 0xE6, 0xA0, 0xE6, 0x20, 0x58, 0xCF});
  for (unsigned n = 0x0A; n < 0x10; ++n) vector(n, EOI1);
  for (unsigned n = 0x70; n < 0x78; ++n) vector(n, EOI2);
  vector(8, TIMER);
  vector(9, KEYBOARD);
  // The handler of the program gets four words, which stay on the stack.
  code(MOUSE, {0x60, 0x1E, 0x06, 0xF1, 0x74, 0x83, 0xC4, 0x08, 0xF1, RETURN_FROM_MOUSE,
               0xB0, 0x20, 0xE6, 0xA0, 0xE6, 0x20, 0x07, 0x1F, 0x61, 0xCF});
  vector(0x74, MOUSE);
  ram_[0xFFFFE] = 0xFC;  // an AT
  // BIOS data: equipment (a floppy drive, a mouse, colour) and memory.
  ram_[0x410] = 0x25;
  ram_[0x413] = 0x80;
  ram_[0x414] = 0x02;
  ram_[0x449] = 3;
}

bool Machine::boot(Files files, const std::string& program) {
  files_ = std::move(files);
  const auto it = files_.find(program);
  if (it == files_.end()) return false;
  const std::vector<uint8_t>& exe = it->second;
  auto word = [&exe](size_t at) { return uint16_t(exe[at] | exe[at + 1] << 8); };
  if (exe.size() < 32 || exe[0] != 'M' || exe[1] != 'Z') return false;
  const size_t header = size_t(word(8)) * 16, last = word(2);
  const size_t end = std::min(exe.size(), size_t(word(4)) * 512 - (last ? 512 - last : 0));
  const uint32_t base = uint32_t(PSP + 16) << 4;
  if (header > end || base + end - header > uint32_t(MEMORY_END) << 4) return false;

  make_bios();
  program_ = PSP + 16;
  std::copy(exe.begin() + long(header), exe.begin() + long(end), ram_.begin() + base);
  for (size_t i = 0, at = word(24); i < word(6); ++i, at += 4) {
    if (at + 4 > header) return false;
    const uint16_t offset = word(at), segment = uint16_t(word(at + 2) + program_);
    cpu.write16(segment, offset, uint16_t(cpu.read16(segment, offset) + program_));
  }
  cpu.write16(PSP, 0, 0x20CD);
  cpu.write16(PSP, 2, MEMORY_END);
  cpu.write16(PSP, 0x80, 0x0D00);  // no arguments
  cpu.seg = {PSP, uint16_t(program_ + word(22)), uint16_t(program_ + word(14)), PSP};
  cpu.r = {};
  cpu.r[SP] = word(16);
  cpu.ip = word(20);
  cpu.set_flags(FLAG_I);
  dta_segment_ = PSP;
  dta_offset_ = 0x80;
  pic_[0].imr = 0xB8;
  pic_[1].imr = 0xEF;
  pit_.out(0x43, 0x36);
  pit_.out(0x40, 0);
  pit_.out(0x40, 0);
  return true;
}

// AX, and the carry flag that the program gets back after the interrupt.
void Machine::result(uint16_t ax, bool error) {
  cpu.r[AX] = ax;
  const uint16_t at = uint16_t(cpu.r[SP] + 4), flags = cpu.read16(cpu.seg[SS], at);
  cpu.write16(cpu.seg[SS], at, uint16_t(error ? flags | FLAG_C : flags & ~FLAG_C));
}

void Machine::service(uint8_t n) {
  switch (n) {
    case 0x08: {  // counts the ticks since midnight
      const uint16_t low = uint16_t(cpu.read16(0x40, 0x6C) + 1);
      cpu.write16(0x40, 0x6C, low);
      if (!low) cpu.write16(0x40, 0x6E, uint16_t(cpu.read16(0x40, 0x6E) + 1));
      break;
    }
    case 0x10: video_service(); break;
    case 0x11: cpu.r[AX] = cpu.read16(0x40, 0x10); break;
    case 0x12: cpu.r[AX] = cpu.read16(0x40, 0x13); break;
    case 0x15: system_service(); break;
    case 0x20: halted_ = true; break;
    case 0x21: dos_service(); break;
    case 0x74: call_mouse_handler(); break;
    case RETURN_FROM_MOUSE: mouse_busy_ = false; break;
    case 0x00: case 0x06:
      fprintf(stderr, "pc: %s near %04x:%04x\n", n ? "invalid instruction" : "division by zero",
              cpu.read16(cpu.seg[SS], uint16_t(cpu.r[SP] + 2)), cpu.read16(cpu.seg[SS], cpu.r[SP]));
      halted_ = crashed_ = true;
      break;
    default: log("interrupt %02x, ax=%04x, is not supported\n", n, cpu.r[AX]); break;
  }
  if (halted_) cpu.stop();
}

void Machine::video_service() {
  const uint8_t al = uint8_t(cpu.r[AX]);
  switch (cpu.r[AX] >> 8) {
    case 0x00: {
      const uint8_t mode = al & 0x7F;
      log("video mode %02x\n", mode);
      ram_[0x449] = mode;
      vga_.set_mode(mode, !(al & 0x80));
      if (mode <= 7) std::fill(ram_.begin() + 0xB8000, ram_.begin() + 0xC0000, 0);
      break;
    }
    case 0x0F: cpu.r[AX] = uint16_t(40 << 8 | ram_[0x449]); cpu.set8(7, 0); break;
    case 0x12:
      if (cpu.get8(BX) == 0x10) { cpu.r[BX] = 0x0003; cpu.r[CX] = 0x0009; }  // a colour EGA with 256 KB
      break;
    case 0x1A:
      if (al == 0) { cpu.set8(AX, 0x1A); cpu.r[BX] = 0x0008; }  // a VGA with a colour monitor
      break;
    default: log("int 10, ax=%04x, is not supported\n", cpu.r[AX]); break;
  }
}

// Of the BIOS of an AT only what the PS/2 mouse needs.
void Machine::system_service() {
  const uint8_t al = uint8_t(cpu.r[AX]);
  if (cpu.r[AX] >> 8 != 0xC2) {
    log("int 15, ax=%04x, is not supported\n", cpu.r[AX]);
    return result(0x8600, true);
  }
  switch (al) {
    case 0: mouse_on_ = cpu.get8(7) != 0; break;
    case 1: mouse_on_ = false; cpu.r[BX] = 0x00AA; break;
    case 2: case 3: case 5: break;  // rate, resolution, start
    case 4: cpu.set8(7, 0); break;
    case 6: break;
    case 7: mouse_segment_ = cpu.seg[ES]; mouse_offset_ = cpu.r[BX]; break;
    default: return result(0x0186, true);
  }
  result(uint16_t(al), false);
}

void Machine::call_mouse_handler() {
  auto take = [](int& v) { const int d = std::clamp(v, -255, 255); v -= d; return d; };
  const int dx = take(mouse_dx_), dy = take(mouse_dy_);
  mouse_sent_ = mouse_buttons_;
  cpu.push(uint16_t(8 | mouse_buttons_ | (dx < 0 ? 0x10 : 0) | (dy < 0 ? 0x20 : 0)));
  cpu.push(uint8_t(dx));
  cpu.push(uint8_t(dy));
  cpu.push(0);
  if (!mouse_segment_ && !mouse_offset_) return;
  cpu.push(BIOS);
  cpu.push(cpu.ip);
  cpu.seg[CS] = mouse_segment_;
  cpu.ip = mouse_offset_;
}

// ---- DOS ---------------------------------------------------------------------

std::string Machine::read_string(uint16_t segment, uint16_t offset, char end) {
  std::string s;
  for (char c; s.size() < 256 && (c = char(cpu.read8(segment, offset++))) != end;) s += c;
  return s;
}

namespace {
std::string file_name(const std::string& path) {
  std::string name = path.substr(path.find_last_of("\\/:") + 1);
  for (char& c : name) c = char(std::toupper(static_cast<unsigned char>(c)));
  return name;
}
}  // namespace

void Machine::find_file() {
  const std::string name = file_name(read_string(cpu.seg[DS], cpu.r[DX]));
  const auto it = files_.find(name);
  // The program was installed in a directory of this name.
  const bool directory = it == files_.end() && name == "RETAL" && (cpu.r[CX] & 0x10);
  if (it == files_.end() && !directory) return result(2, true);
  const uint32_t size = directory ? 0 : uint32_t(it->second.size());
  auto put = [this](unsigned at, uint16_t v) { cpu.write16(dta_segment_, uint16_t(dta_offset_ + at), v); };
  cpu.write8(dta_segment_, uint16_t(dta_offset_ + 0x15), directory ? 0x10 : 0x20);
  put(0x16, FILE_TIME);
  put(0x18, FILE_DATE);
  put(0x1A, uint16_t(size));
  put(0x1C, uint16_t(size >> 16));
  for (size_t i = 0; i <= name.size(); ++i)
    cpu.write8(dta_segment_, uint16_t(dta_offset_ + 0x1E + i), i < name.size() ? uint8_t(name[i]) : 0);
  result(0, false);
}

void Machine::dos_service() {
  const uint8_t function = uint8_t(cpu.r[AX] >> 8);
  const uint16_t handle = cpu.r[BX], count = cpu.r[CX];
  OpenFile* f = handle < open_.size() && open_[handle].open ? &open_[handle] : nullptr;
  switch (function) {
    case 0x1A: dta_segment_ = cpu.seg[DS]; dta_offset_ = cpu.r[DX]; return;
    case 0x25:
      cpu.write16(0, uint16_t(cpu.get8(AX) * 4), cpu.r[DX]);
      cpu.write16(0, uint16_t(cpu.get8(AX) * 4 + 2), cpu.seg[DS]);
      return;
    case 0x30: cpu.r[AX] = 0x0005; cpu.r[BX] = cpu.r[CX] = 0; return;  // DOS 5.0
    case 0x35:
      cpu.r[BX] = cpu.read16(0, uint16_t(cpu.get8(AX) * 4));
      cpu.seg[ES] = cpu.read16(0, uint16_t(cpu.get8(AX) * 4 + 2));
      return;
    case 0x3C:
    case 0x3D: {
      const std::string name = file_name(read_string(cpu.seg[DS], cpu.r[DX]));
      const bool write = function == 0x3C || (cpu.r[AX] & 3);
      log("%s %s\n", function == 0x3C ? "creates" : "opens", name.c_str());
      if (write && name != SAVED_FILE) return result(5, true);
      if (function == 0x3D && !files_.count(name)) return result(2, true);
      for (size_t i = 5; i < open_.size(); ++i) {
        if (open_[i].open) continue;
        if (function == 0x3C) files_[name].clear();
        open_[i] = {name, 0, true, write};
        return result(uint16_t(i), false);
      }
      return result(4, true);
    }
    case 0x3E:
      if (!f) return result(6, true);
      if (f->write) ++saved_writes_;
      *f = {};
      return result(0, false);
    case 0x3F: {
      if (!f) return result(6, true);
      const std::vector<uint8_t>& data = files_[f->name];
      const uint16_t n = uint16_t(std::min<size_t>(count, f->at < data.size() ? data.size() - f->at : 0));
      for (uint16_t i = 0; i < n; ++i) cpu.write8(cpu.seg[DS], uint16_t(cpu.r[DX] + i), data[f->at + i]);
      f->at += n;
      return result(n, false);
    }
    case 0x40: {
      if (!f || !f->write) return result(6, true);
      std::vector<uint8_t>& data = files_[f->name];
      if (f->at > 1 << 20) return result(5, true);
      data.resize(count ? std::max<size_t>(data.size(), f->at + count) : f->at);
      for (uint16_t i = 0; i < count; ++i) data[f->at + i] = cpu.read8(cpu.seg[DS], uint16_t(cpu.r[DX] + i));
      f->at += count;
      return result(count, false);
    }
    case 0x42: {
      if (!f) return result(6, true);
      const uint32_t from = cpu.get8(AX) == 0 ? 0 : cpu.get8(AX) == 1 ? f->at : uint32_t(files_[f->name].size());
      f->at = from + (uint32_t(count) << 16 | cpu.r[DX]);
      cpu.r[DX] = uint16_t(f->at >> 16);
      return result(uint16_t(f->at), false);
    }
    case 0x4A: return result(cpu.r[AX], false);
    case 0x4C:
      log("the program ends with code %d\n", cpu.get8(AX));
      halted_ = true;
      return;
    case 0x4E: return find_file();
    case 0x09: log("prints: %s\n", read_string(cpu.seg[DS], cpu.r[DX], '$').c_str()); return;
    default:
      log("int 21, ax=%04x, is not supported\n", cpu.r[AX]);
      return result(1, true);
  }
}

}  // namespace pc
