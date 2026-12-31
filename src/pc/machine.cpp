// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Scheduling, interrupts, ports and savestates.
#include "pc/machine.hpp"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace pc {

namespace {
constexpr int AUDIO_RATE = 48000;
constexpr int VISIBLE = 400, RETRACE = 412, RETRACE_END = 414;
constexpr double LINES_PER_SECOND = Machine::LINES * Machine::FRAMES_PER_SECOND;
constexpr int64_t LINE_RATE = int64_t(LINES_PER_SECOND);
constexpr int REPEAT_DELAY = 18, REPEAT_EVERY = 3;  // frames: the fastest setting of an AT keyboard, nearly
constexpr uint32_t VERSION = 2;  // of savestates; increase when serialize() changes
}  // namespace

Machine::Machine(const Config& config) : config_(config), pit_(AUDIO_RATE), opl_(AUDIO_RATE), effects_(AUDIO_RATE) {
  config_.cpu_speed = std::clamp(config.cpu_speed, 1, MAX_CPU_SPEED);
  uart_.configure(config.com_port);
  cpu.bus = this;
  cpu.memory = ram_.data();
}

void Machine::log(const char* fmt, ...) {
  if (!config_.verbose) return;
  va_list ap;
  va_start(ap, fmt);
  fprintf(stderr, "[%6llu %3d] ", static_cast<unsigned long long>(frame_count_), line_);
  vfprintf(stderr, fmt, ap);
  va_end(ap);
}

void Machine::hook(uint32_t address) {
  if (hooks_.empty()) {
    hooks_.resize(x86::MEMORY);
    cpu.hooks = hooks_.data();
  }
  hooks_[address & (x86::MEMORY - 1)] = 1;
}

void Machine::set_new_effects(bool on) {
  if (on) hook(Effects::routine(program_));
  effects_.set_on(on);
}

void Machine::hooked(uint32_t address) {
  if (address == Effects::routine(program_) && effects_.on() && Effects::found(ram_.data(), program_)) {
    sync_timer();
    const int effect = cpu.r[x86::AX] & 0xFF;
    if (effect && effect < Effects::COUNT) log("sound effect %d, %s\n", effect, Effects::name(effect));
    effects_.start(effect, pit_.audio.size());
  }
  if (observer_) observer_->execute(*this, address);
}

void Machine::video_write(uint32_t at, uint8_t v) {
  if (watch_video_ && observer_) observer_->video_write(at, vga_.written_bits(v));
  vga_.write(at, v);
}

// ---- time ------------------------------------------------------------------

double Machine::microseconds(int64_t cycles) const {
  return double(cycles) * 1e6 / (double(instructions_per_line()) * LINES_PER_SECOND);
}

// Lets the timer catch up with the CPU.
void Machine::sync_timer() {
  const int64_t second = instructions_per_line() * LINE_RATE;
  const int64_t n = (cpu.cycles - timer_at_) * Pit::FREQUENCY + timer_rest_;
  timer_at_ = cpu.cycles;
  timer_rest_ = n % second;
  pit_.advance(n / second);
  if (pit_.take_irq()) raise(0);
}

void Machine::run_line() {
  const int64_t end = line_start_ + instructions_per_line();
  keyboard_line();
  mouse_line();
  if (uart_.enabled()) {
    uart_.advance(1e6 / LINES_PER_SECOND);
    sync_uart_irq();
  }
  while (cpu.cycles < end && !halted_) {
    if (cpu.irq && cpu.interrupts_on()) acknowledge();
    // Up to the next interrupt of the timer.
    const int64_t second = instructions_per_line() * LINE_RATE;
    const int64_t due = cpu.cycles + (pit_.until_irq() * second - timer_rest_ + Pit::FREQUENCY - 1) / Pit::FREQUENCY;
    const int64_t until = std::min(end, std::max(due, cpu.cycles + 1));
    cpu.run(until);
    if (cpu.halted && !(cpu.irq && cpu.interrupts_on())) cpu.cycles = std::max(cpu.cycles, until);
    sync_timer();
  }
  line_start_ = end;
}

void Machine::run_frame() {
  repeat_key();
  for (line_ = 0; line_ < LINES && !halted_; ++line_) {
    if (line_ == VISIBLE) draw();
    if (line_ == RETRACE) vga_.retrace();
    run_line();
  }
  line_ = 0;
  ++frame_count_;
  finish_frame();
}

void Machine::draw() {
  vga_.draw(fb_);
  picture_start_ = vga_.shown();
  picture_palette_ = vga_.palette();
}

void Machine::finish_frame() {
  const std::vector<int16_t>& speaker = pit_.audio;
  audio_.clear();
  opl_.mix(audio_, speaker.size());
  if (music_volume_ != 1)
    for (int16_t& v : audio_) v = int16_t(float(v) * music_volume_);
  if (effects_.on() && Effects::found(ram_.data(), program_)) effects_.mix(ram_.data(), program_, audio_, speaker.size());
  else for (size_t i = 0; i < speaker.size(); ++i)
    for (size_t c = 0; c < 2; ++c)
      audio_[2 * i + c] = int16_t(std::clamp(audio_[2 * i + c] + int(float(speaker[i]) * speaker_volume_), -32768, 32767));
  if (host_) host_->frame(fb_.data(), audio_.data(), audio_.size() / 2);
  pit_.audio.clear();
}

// ---- interrupts --------------------------------------------------------------

int Machine::Pic::pending() const {
  for (int i = 0; i < 8; ++i) {
    if (isr >> i & 1) return -1;
    if ((irr & ~imr) >> i & 1) return i;
  }
  return -1;
}

void Machine::raise(int irq) {
  Pic& p = pic_[irq >= 8];
  p.irr = uint8_t(p.irr | 1 << (irq & 7));
  update_irq();
}

void Machine::sync_uart_irq() {
  if (!uart_.enabled()) return;
  const uint8_t bit = uint8_t(1 << uart_.irq());
  if (uart_.irq_asserted()) pic_[0].irr |= bit;
  else pic_[0].irr &= uint8_t(~bit);
  update_irq();
}

void Machine::update_irq() {
  // The second controller is input 2 of the first.
  if (pic_[1].pending() >= 0) pic_[0].irr |= 4;
  else pic_[0].irr &= uint8_t(~4);
  cpu.irq = pic_[0].pending() >= 0;
}

void Machine::acknowledge() {
  auto take = [](Pic& p) {
    const int i = p.pending();
    p.irr = uint8_t(p.irr & ~(1 << i));
    p.isr = uint8_t(p.isr | 1 << i);
    return i;
  };
  int vector = 8 + take(pic_[0]);
  if (vector == 10) vector = 0x70 + take(pic_[1]);
  update_irq();
  cpu.interrupt(uint8_t(vector));
}

void Machine::pic_out(Pic& pic, bool data, uint8_t v) {
  if (data) pic.imr = v;
  else if ((v & 0x18) == 8) { if (v & 2) pic.read_isr = v & 1; }
  else if (v & 0x20) {  // end of interrupt: of the given one, or the most important
    if (v & 0x40) pic.isr = uint8_t(pic.isr & ~(1 << (v & 7)));
    else pic.isr &= uint8_t(pic.isr - 1);
  }
  update_irq();
}

// ---- ports -------------------------------------------------------------------

// Cards on the ISA bus make the CPU wait. The sound driver counts on that when it
// lets the timers of the AdLib run out.
void Machine::wait_for_bus(uint16_t port) {
  if (port >= 0x200 && port < 0x3B0) cpu.cycles += int64_t(double(instructions_per_line()) * LINES_PER_SECOND / 1e6);
}

uint8_t Machine::in8(uint16_t port) {
  wait_for_bus(port);
  if (uart_.handles(port)) {
    const uint8_t v = uart_.in(port);
    sync_uart_irq();
    return v;
  }
  if (port >= 0x3C0 && port <= 0x3D5) return vga_.in(port);
  switch (port) {
    case 0x20: case 0xA0: { const Pic& p = pic_[port == 0xA0]; return p.read_isr ? p.isr : p.irr; }
    case 0x21: return pic_[0].imr;
    case 0xA1: return pic_[1].imr;
    case 0x40: case 0x41: case 0x42: case 0x43: case 0x61: sync_timer(); return pit_.in(port);
    case 0x60:
      key_full_ = false;
      key_delay_ = 30;  // about a millisecond until the next
      pic_[0].irr &= uint8_t(~2);
      update_irq();
      return key_data_;
    case 0x64: {
      // A command is answered at once.
      if (!key_full_ && !keys_.empty() && keys_.front() == 0xFA) { key_data_ = 0xFA; key_full_ = true; keys_.pop_front(); }
      return uint8_t(0x14 | (key_full_ ? 1 : 0));
    }
    case 0x201: {
      const double us = microseconds(cpu.cycles - joystick_at_);
      uint8_t v = uint8_t(0xFC & ~(stick_buttons_ << 4));  // the axes of a second joystick never answer
      for (size_t i = 0; i < 2; ++i) if (us < 24 + 11 * (50 + 50 * stick_[i])) v = uint8_t(v | 1 << i);
      return v;
    }
    case 0x388: case 0x389: return opl_.in(port, microseconds(cpu.cycles));
    case 0x3DA: {
      vga_.status_read();
      const int64_t into = cpu.cycles - line_start_;
      const bool blank = line_ >= VISIBLE || into * 5 > instructions_per_line() * 4;
      return uint8_t((blank ? 1 : 0) | (line_ >= RETRACE && line_ < RETRACE_END ? 8 : 0));
    }
  }
  log("read of port %03x at %04x:%04x\n", port, cpu.seg[x86::CS], cpu.ip);
  return 0xFF;
}

void Machine::out8(uint16_t port, uint8_t v) {
  wait_for_bus(port);
  if (uart_.handles(port)) {
    uart_.out(port, v);
    sync_uart_irq();
    return;
  }
  if (port >= 0x3C0 && port <= 0x3D5) { vga_.out(port, v); return; }
  switch (port) {
    case 0x20: case 0x21: pic_out(pic_[0], port & 1, v); return;
    case 0xA0: case 0xA1: pic_out(pic_[1], port & 1, v); return;
    case 0x40: case 0x41: case 0x42: case 0x43: case 0x61:
      sync_timer();
      pit_.out(port, v);
      cpu.stop();  // the next interrupt may come earlier
      return;
    case 0x60:  // a command for the keyboard, like the one for its lamps
      if (key_argument_) key_argument_ = false;
      else key_argument_ = v == 0xED || v == 0xF3;
      keys_.push_front(0xFA);
      return;
    case 0x201: joystick_at_ = cpu.cycles; return;
    case 0x388: case 0x389: opl_.out(port, v, microseconds(cpu.cycles)); return;
    case 0x3F2: return;  // the floppy drive's motor
  }
  log("write of %02x to port %03x at %04x:%04x\n", v, port, cpu.seg[x86::CS], cpu.ip);
}

// ---- keyboard, mouse and joystick ----------------------------------------------

void Machine::key(uint8_t code, bool down) {
  if (!code || code >= 0x80) return;
  keys_.push_back(uint8_t(code | (down ? 0 : 0x80)));
  if (!down) {
    if (code == repeat_key_) repeat_key_ = 0;
    return;
  }
  // The keyboard repeats the last key. Other than on a real one, steering does not
  // end the repetition of the throttle or of fire: the game looks at the cursor
  // keys themselves.
  const bool steers = code == 0x48 || code == 0x4B || code == 0x4D || code == 0x50;
  if (steers && repeat_key_) return;
  repeat_key_ = code;
  repeat_in_ = REPEAT_DELAY;
}

void Machine::repeat_key() {
  if (!repeat_key_ || --repeat_in_ > 0) return;
  repeat_in_ = REPEAT_EVERY;
  if (keys_.empty()) keys_.push_back(repeat_key_);
}

void Machine::keyboard_line() {
  if (key_delay_ > 0) { --key_delay_; return; }
  if (key_full_ || keys_.empty()) return;
  key_data_ = keys_.front();
  keys_.pop_front();
  key_full_ = true;
  raise(1);
}

void Machine::mouse_move(int dx, int dy) { mouse_dx_ += dx; mouse_dy_ -= dy; }

void Machine::mouse_button(int button, bool down) {
  const uint8_t bit = uint8_t(1 << (button & 1));
  mouse_buttons_ = uint8_t(down ? mouse_buttons_ | bit : mouse_buttons_ & ~bit);
}

void Machine::mouse_line() {
  if (mouse_delay_ > 0) { --mouse_delay_; return; }
  if (!mouse_on_) { mouse_dx_ = mouse_dy_ = 0; return; }
  if (mouse_busy_ || (!mouse_dx_ && !mouse_dy_ && mouse_buttons_ == mouse_sent_)) return;
  mouse_busy_ = true;
  mouse_delay_ = int(LINES_PER_SECOND / 100);  // 100 reports per second
  raise(12);
}

void Machine::joystick(bool up, bool down, bool left, bool right, bool fire, bool fire2) {
  stick_ = {int8_t(right - left), int8_t(down - up)};
  stick_buttons_ = uint8_t((fire ? 1 : 0) | (fire2 ? 2 : 0));
}

// ---- savestates ----------------------------------------------------------------

std::vector<uint8_t> Machine::saved_data() const {
  const auto it = files_.find(SAVED_FILE);
  return it == files_.end() ? std::vector<uint8_t>() : it->second;
}

void Machine::serialize(State& s) {
  uint32_t version = VERSION;
  int speed = config_.cpu_speed;
  s(version, speed);
  if (version != VERSION || speed < 1 || speed > MAX_CPU_SPEED) { s.fail(); return; }
  if (s.reading()) config_.cpu_speed = speed;

  uint16_t flags = cpu.flags();
  s(cpu.r, cpu.seg, cpu.ip, cpu.halted, cpu.cycles, flags);
  if (s.reading()) cpu.set_flags(flags);
  s.bytes(ram_.data(), ram_.size());
  s(program_);

  vga_.serialize(s);
  pit_.serialize(s);
  opl_.serialize(s);
  uart_.serialize(s);
  for (Pic& p : pic_) s(p.irr, p.isr, p.imr, p.read_isr);
  s(line_start_, timer_at_, timer_rest_, joystick_at_);
  s(keys_, key_data_, key_full_, key_argument_, key_delay_, repeat_key_, repeat_in_);
  s(mouse_dx_, mouse_dy_, mouse_sent_, mouse_on_, mouse_busy_, mouse_delay_, mouse_segment_, mouse_offset_);
  for (OpenFile& f : open_) {
    std::vector<uint8_t> name(f.name.begin(), f.name.end());
    s(name, f.at, f.open, f.write);
    f.name.assign(name.begin(), name.end());
    if (f.open && !files_.count(f.name)) s.fail();
  }
  s(dta_segment_, dta_offset_);
  if (s.reading()) update_irq();
}

std::vector<uint8_t> Machine::save_state() {
  State s;
  serialize(s);
  return s.take();
}

bool Machine::load_state(std::vector<uint8_t> data) {
  std::vector<uint8_t> before = save_state();
  const int speed = config_.cpu_speed;
  State s(std::move(data));
  serialize(s);
  const bool ok = s.complete();
  if (!ok) {
    State undo(std::move(before));
    serialize(undo);
  }
  set_cpu_speed(speed);
  pit_.audio.clear();
  effects_.forget();
  if (ok) draw();
  return ok;
}

// The clock counts instructions, so that what is measured in it is rescaled.
void Machine::set_cpu_speed(int speed) {
  speed = std::clamp(speed, 1, MAX_CPU_SPEED);
  const int old = config_.cpu_speed;
  if (speed == old) return;
  sync_timer();
  auto scale = [&](int64_t& t) { t = t / old * speed + t % old * speed / old; };
  scale(cpu.cycles);
  scale(line_start_);
  scale(joystick_at_);
  timer_at_ = cpu.cycles;
  timer_rest_ = timer_rest_ / old * speed;
  config_.cpu_speed = speed;
}

}  // namespace pc
