// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// An AT with a VGA, an AdLib card, a PS/2 mouse and a joystick, as far as the
// DOS version of the game needs it. DOS and the BIOS are not emulated but
// answered by the port: services.cpp.
#pragma once

#include "computer.hpp"
#include "pc/effects.hpp"
#include "pc/opl.hpp"
#include "pc/pit.hpp"
#include "pc/uart.hpp"
#include "pc/vga.hpp"
#include "x86/cpu.hpp"

#include <array>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pc {

// By name, in capitals and without a directory.
using Files = std::map<std::string, std::vector<uint8_t>>;

class Machine;

// Watches the running program.
class Observer {
public:
  virtual ~Observer() = default;
  // The CPU is about to execute an instruction marked with Machine::hook().
  virtual void execute(Machine& machine, uint32_t address) = 0;
  // Between Machine::watch_video(true) and (false), `bits` of the eight pixels
  // at `at` are drawn.
  virtual void video_write(uint32_t /*at*/, uint8_t /*bits*/) {}
};

class Machine final : public Computer, public x86::Bus {
public:
  struct Config {
    int cpu_speed = 1;
    int com_port = 0;  // 0 = disabled, 1..4 = COM1..COM4
    bool verbose = false;
  };
  static constexpr int LINES = 449;                      // per frame, 400 of them visible
  static constexpr double FRAMES_PER_SECOND = 70.086;
  static constexpr int INSTRUCTIONS_PER_LINE = 256;      // 8 million per second, like a fast 386
  static constexpr const char* SAVED_FILE = "RETAL.LOG";

  explicit Machine(const Config& config);

  // Loads the program and gives it the files, of which it may write SAVED_FILE.
  bool boot(Files files, const std::string& program);

  Platform platform() const override { return Platform::Pc; }
  void run_frame() override;
  bool halted() const override { return halted_; }
  bool crashed() const override { return crashed_; }
  double frames_per_second() const override { return FRAMES_PER_SECOND; }
  double picture_height() const override { return 3; }
  std::vector<uint8_t> save_state() override;
  bool load_state(std::vector<uint8_t> data) override;
  int cpu_speed() const override { return config_.cpu_speed; }
  void set_cpu_speed(int speed) override;
  void key(uint8_t code, bool down) override;
  void mouse_move(int dx, int dy) override;
  void mouse_button(int button, bool down) override;
  void joystick(bool up, bool down, bool left, bool right, bool fire, bool fire2 = false) override;
  uint64_t saved_writes() const override { return saved_writes_; }
  std::vector<uint8_t> saved_data() const override;
  const uint8_t* memory() const override { return ram_.data(); }
  size_t memory_size() const override { return ram_.size(); }

  // Segment of the program's code and data.
  uint16_t program_segment() const { return program_; }
  void set_observer(Observer* observer) { observer_ = observer; }
  void hook(uint32_t address);
  void watch_video(bool on) { watch_video_ = on; }
  // New sounds instead of the speaker's. Not in savestates.
  void set_new_effects(bool on);
  // Of the AdLib card and the speaker, 0 to 1. The new effects have their own.
  void set_volumes(float music, float speaker) { music_volume_ = music; speaker_volume_ = speaker; }
  void set_serial_link(std::unique_ptr<SerialLink> link) { uart_.set_link(std::move(link)); }
  Effects& effects() { return effects_; }
  const Vga& vga() const { return vga_; }
  // Where the picture in framebuffer() is in the video memory.
  uint16_t picture_start() const { return picture_start_; }
  // Its colours. The game may have changed the palette since it was drawn.
  const std::array<uint32_t, 16>& picture_palette() const { return picture_palette_; }

  x86::Cpu cpu;

private:
  struct Pic {
    uint8_t irr = 0, isr = 0, imr = 0;
    bool read_isr = false;
    int pending() const;  // or -1
  };
  struct OpenFile { std::string name; uint32_t at = 0; bool open = false, write = false; };

  void log(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
  void serialize(State& s);

  // x86::Bus
  uint8_t in8(uint16_t port) override;
  void out8(uint16_t port, uint8_t v) override;
  uint8_t video_read(uint32_t at) override { return vga_.read(at); }
  void video_write(uint32_t at, uint8_t v) override;
  void service(uint8_t n) override;
  void hooked(uint32_t address) override;

  void wait_for_bus(uint16_t port);

  // Time
  int64_t instructions_per_line() const { return int64_t(INSTRUCTIONS_PER_LINE) * config_.cpu_speed; }
  double microseconds(int64_t cycles) const;
  void sync_timer();
  void run_line();

  // Interrupts
  void raise(int irq);
  void sync_uart_irq();
  void update_irq();
  void acknowledge();
  void pic_out(Pic& pic, bool data, uint8_t v);

  // Keyboard and mouse
  void keyboard_line();
  void repeat_key();
  void mouse_line();

  // Services
  void make_bios();
  void video_service();
  void system_service();
  void dos_service();
  void find_file();
  std::string read_string(uint16_t segment, uint16_t offset, char end = 0);
  void result(uint16_t ax, bool error);
  void call_mouse_handler();

  void finish_frame();
  void draw();

  Config config_;
  std::vector<uint8_t> ram_ = std::vector<uint8_t>(x86::MEMORY);
  std::vector<uint8_t> hooks_;
  Observer* observer_ = nullptr;
  bool watch_video_ = false;
  uint16_t picture_start_ = 0;
  std::array<uint32_t, 16> picture_palette_{};
  bool halted_ = false, crashed_ = false;
  uint16_t program_ = 0;

  Vga vga_;
  Pit pit_;
  Opl opl_;
  Uart uart_;
  Effects effects_;
  float music_volume_ = 1, speaker_volume_ = 1;
  std::array<Pic, 2> pic_;

  int line_ = 0;
  int64_t line_start_ = 0;  // cpu.cycles
  int64_t timer_at_ = 0;    // cpu.cycles of the last whole tick given to the timer ...
  int64_t timer_rest_ = 0;  // ... and the part of a tick left over
  int64_t joystick_at_ = 0;

  std::deque<uint8_t> keys_;
  uint8_t key_data_ = 0;
  bool key_full_ = false, key_argument_ = false;
  int key_delay_ = 0;  // lines
  uint8_t repeat_key_ = 0;  // or 0
  int repeat_in_ = 0;       // frames
  int mouse_dx_ = 0, mouse_dy_ = 0;
  uint8_t mouse_buttons_ = 0, mouse_sent_ = 0;
  bool mouse_on_ = false, mouse_busy_ = false;
  int mouse_delay_ = 0;
  uint16_t mouse_segment_ = 0, mouse_offset_ = 0;
  std::array<int8_t, 2> stick_{};
  uint8_t stick_buttons_ = 0;

  Files files_;
  std::array<OpenFile, 20> open_;
  uint16_t dta_segment_ = 0, dta_offset_ = 0;
  uint64_t saved_writes_ = 0;

  std::vector<int16_t> audio_;
};

}  // namespace pc
