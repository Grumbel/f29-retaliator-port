// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Window, sound, input, the port's menu, scripted runs, and optional OpenXR VR,
// with SDL3.
#pragma once

#include "amiga/machine.hpp"
#include "computer.hpp"
#include "disk_store.hpp"
#include "files.hpp"
#include "gl_view.hpp"
#include "input.hpp"
#include "menu.hpp"
#include "native_view.hpp"
#include "pc/machine.hpp"
#include "pilot_card.hpp"
#include "script.hpp"
#include "settings.hpp"
#include "slots.hpp"
#include "vr.hpp"

#include <SDL3/SDL.h>

#include <memory>
#include <string>
#include <vector>

struct Options {
  int width = 0, height = 0;           // of the window, 0 = by scale
  amiga::Machine::Config machine;
  pc::Machine::Config pc;
  DiskStore::Which which = DiskStore::Which::Any;
  std::vector<std::string> disks;
  std::string script, wav;
  std::string com_listen, com_connect;
  bool show_paths = false, game_given = true;
  int scale = 3, cpu_speed = 0;
  bool fullscreen = false, original = false, headless = false, fast = false, save = true;
  bool vr = false, vr_3d_cockpit = true, vr_mono = false;
  long frames = -1;
};

class Frontend : public Host {
public:
  static constexpr int AUDIO_RATE = 48000;
  // Units of the picture. The height depends on the machine, see
  // Computer::picture_height(); this is the Amiga's.
  static constexpr int VIEW_W = 1024, VIEW_H = 600;

  Frontend(const Options& opt, Computer& machine, DiskStore& store);
  ~Frontend() override;

  bool init();
  int run();
  bool step();
  void finish();

  int audio_rate() const override { return AUDIO_RATE; }
  void frame(const uint32_t* pixels, const int16_t* audio, size_t n) override;

private:
  static constexpr int CPU_SCALE = 4;  // of native 3D scenes without OpenGL
  static constexpr int COUNTS_PER_PIXEL = 4;  // of the game's mouse pointer

  int window_w() const;
  int window_h() const;

  bool open_window();
  // Shown `later` frames after the last one of the machine. True if a picture
  // between two frames would be different.
  bool present(double later = 0);
  bool draw_gl(double later);
  void leave_vr();
  bool draw_vr(double later, bool& rendered);
  const Motion& update_motion(bool on, double later);  // for this picture
  // The logical picture. With the menu closed it is the emulated screen.
  // With the menu open the screen sits at the top and the card uses the rest.
  pilot_card::Frame picture_frame() const;
  // Pixels per unit of it, at most as many as are worth drawing.
  float picture_scale(const pilot_card::Frame& frame) const;
  // The card around the picture. False if it is the same as the last time.
  bool draw_help(const pilot_card::Frame& frame);
  bool upload(SDL_Texture*& texture, const ui::Canvas& canvas);
  pilot_card::Pad prompts() const;
  void draw_vr_menu(const vr::EyeView& eye);
  void upload_vr_menu();
  SDL_Texture* update_native();
  double play(const int16_t* audio, size_t n);
  void show_until_next(double length);

  void apply_settings();
  void load_sounds();
  MenuItem choice(const char* text, int& value, std::vector<std::pair<int, const char*>> options);
  MenuItem percent(const char* text, int& value);
  void settings_changed();
  void toggle_fullscreen();
  void toggle_menu();
  void open_menu();
  MenuPage main_page();
  MenuPage sound_page();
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
  // The 3D cockpit is on the monitor, so one can look around.
  bool cockpit_on() const { return cockpit_shown_ && !menu_.open(); }
  bool update_look();  // true while the head moves
  void move_mouse(float dx, float dy);
  void send_mouse();
  void pad_event(const SDL_Event& e);
  void pad_button(int b, bool down);
  void poll_pad();
  void release_all();

  void run_script();
  bool script_event(const ScriptEvent& e);

  const Options& opt_;
  Computer& m_;
  int view_h_ = VIEW_H;
  DiskStore& store_;
  Input input_;
  std::unique_ptr<NativeView> native_;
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
  vr::Session vr_;
  vr::Session::Options vr_opt_;
  vr::HeadView vr_head_;
  bool vr_on_ = false;
  bool vr_3d_cockpit_ = true;
  float vr_cockpit_distance_ = 0.7f;
  bool vr_recentre_held_ = false;
  SDL_Renderer* ren_ = nullptr;  // without OpenGL, else null
  SDL_Texture* tex_ = nullptr;
  SDL_Texture* native_tex_ = nullptr;
  SDL_Texture* menu_tex_ = nullptr;
  SDL_Texture* help_tex_ = nullptr;
  ui::Canvas help_;
  struct HelpKey {
    pilot_card::Frame frame;
    pilot_card::Pad pad;
    float scale = 0;  // 0: not drawn yet
    bool operator==(const HelpKey&) const = default;
  } help_key_, vr_help_key_;
  // Looking around in the 3D cockpit, degrees to the right and up. It goes back
  // to ahead when the button is let go.
  float look_[2] = {}, look_stick_[2] = {};
  Motion motion_;  // of the head in the 3D cockpit
  bool cockpit_shown_ = false, look_mouse_ = false, look_pad_ = false, look_fixed_ = false;
  Uint64 look_at_ = 0;  // ns, of the last update
  SDL_AudioStream* audio_ = nullptr;
  SDL_Gamepad* pad_ = nullptr;
  int pad_dir_ = 0;
  Uint64 pad_repeat_ = 0;
  Uint64 next_frame_ = 0;  // ns
  double frame_len_ = 0.0; // seconds, used in Emscripten main loop
  int skipped_ = 0;        // frames without a picture
  bool quit_ = false, grab_ = false;
  double mouse_[2] = {};  // counts not yet sent

  WavWriter wav_;
  std::vector<ScriptEvent> script_;
  size_t script_pos_ = 0;
};
