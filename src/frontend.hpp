// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Window, sound, input, the port's menu and scripted runs, with SDL3.
#pragma once

#include "amiga/machine.hpp"
#include "disk_store.hpp"
#include "files.hpp"
#include "gl_view.hpp"
#include "input.hpp"
#include "menu.hpp"
#include "native_view.hpp"
#include "pilot_card.hpp"
#include "script.hpp"
#include "settings.hpp"
#include "slots.hpp"

#include <SDL3/SDL.h>

#include <memory>
#include <string>
#include <vector>

struct Options {
  int width = 0, height = 0;           // of the window, 0 = by scale
  amiga::Machine::Config machine;
  std::vector<std::string> disks;
  std::string script, wav, save_dir;
  int scale = 3, cpu_speed = 0;
  bool fullscreen = false, headless = false, save = true;
  long frames = -1;
};

class Frontend : public amiga::Host {
public:
  static constexpr int AUDIO_RATE = 48000;
  // 320x200 of the 320x256 pixels that fill a 4:3 PAL screen.
  static constexpr int VIEW_W = 1024, VIEW_H = 600;

  Frontend(const Options& opt, amiga::Machine& machine, DiskStore& store);
  ~Frontend() override;

  bool init();
  int run();

  int audio_rate() const override { return AUDIO_RATE; }
  void frame(const uint32_t* pixels, const int16_t* audio, size_t n) override;

private:
  static constexpr int CPU_SCALE = 4;  // of native 3D scenes without OpenGL
  static constexpr int COUNTS_PER_PIXEL = 4;  // of the game's mouse pointer

  int window_w() const { return opt_.width ? opt_.width : VIEW_W * opt_.scale / 3; }
  int window_h() const { return opt_.height ? opt_.height : VIEW_H * opt_.scale / 3; }

  bool open_window();
  // Shown `later` frames after the last one of the machine. True if a picture
  // between two frames would be different.
  bool present(double later = 0);
  bool draw_gl(double later);
  // The logical picture. With the menu closed it is the emulated screen.
  // With the menu open the screen sits at the top and the card uses the rest.
  pilot_card::Frame picture_frame() const;
  void draw_help(const pilot_card::Frame& frame);
  bool upload_help(const pilot_card::Frame& frame);
  SDL_Texture* update_native();
  double play(const int16_t* audio, size_t n);
  void show_until_next(double length);

  void apply_settings();
  MenuItem choice(const char* text, int& value, std::vector<std::pair<int, const char*>> options);
  void toggle_fullscreen();
  void toggle_menu();
  void open_menu();
  void open_controls();
  void menu_command(Menu::Key key);
  void open_slots(bool saving);
  MenuPage make_slots(bool saving);
  void save_new();
  void save_existing(const std::filesystem::path& path);
  void load_saved(const std::filesystem::path& path);
  void delete_saved(const std::filesystem::path& path, bool saving, int index);
  std::string load_state(const std::filesystem::path& path);

  void set_grab(bool on);
  void poll_events();
  void key_event(const SDL_KeyboardEvent& e);
  void mouse_event(const SDL_MouseButtonEvent& e);
  void move_mouse(float dx, float dy);
  void send_mouse();
  void pad_event(const SDL_Event& e);
  void pad_button(int b, bool down);
  void poll_pad();
  void release_all();

  void run_script();
  bool script_event(const ScriptEvent& e);

  const Options& opt_;
  amiga::Machine& m_;
  DiskStore& store_;
  Input input_;
  NativeView native_;
  Settings settings_;
  std::filesystem::path settings_path_;
  struct SavedState {
    std::filesystem::path path;
    std::string label;
    bool picture = false;
    StateHeader header;
  };
  enum class Pending { None, Replace, Delete };

  Menu menu_;
  std::vector<SavedState> slots_;
  Pending pending_ = Pending::None;
  std::filesystem::path pending_path_;

  SDL_Window* win_ = nullptr;
  std::unique_ptr<GlView> gl_;
  SDL_Renderer* ren_ = nullptr;  // without OpenGL, else null
  SDL_Texture* tex_ = nullptr;
  SDL_Texture* native_tex_ = nullptr;
  SDL_Texture* menu_tex_ = nullptr;
  SDL_Texture* help_tex_ = nullptr;
  int help_w_ = 0, help_h_ = 0;
  std::vector<uint32_t> help_px_;
  SDL_AudioStream* audio_ = nullptr;
  SDL_Gamepad* pad_ = nullptr;
  int pad_dir_ = 0;
  Uint64 pad_repeat_ = 0;
  Uint64 next_frame_ = 0;  // ns
  int skipped_ = 0;        // frames without a picture
  bool quit_ = false, grab_ = false;
  double mouse_[2] = {};  // counts not yet sent

  WavWriter wav_;
  std::vector<ScriptEvent> script_;
  size_t script_pos_ = 0;
};
