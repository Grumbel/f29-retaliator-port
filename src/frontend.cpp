// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "frontend.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace fs = std::filesystem;

namespace {

constexpr const char* TITLE = "F-29 Retaliator";

bool sdl_error(const char* what) {
  fprintf(stderr, "f29-retaliator: %s: %s\n", what, SDL_GetError());
  return false;
}

std::string time_label(std::time_t t) {
  if (t <= 0) return {};
  std::tm tm{};
  if (!localtime_r(&t, &tm)) return {};
  char text[32];
  return std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", &tm) ? text : "";
}

std::time_t file_time(const fs::path& path) {
  std::error_code ec;
  const auto written = fs::last_write_time(path, ec);
  if (ec) return 0;
  return std::chrono::system_clock::to_time_t(std::chrono::clock_cast<std::chrono::system_clock>(written));
}

bool menu_key(SDL_Scancode sc, Menu::Key& key) {
  switch (sc) {
    case SDL_SCANCODE_UP: case SDL_SCANCODE_KP_8: key = Menu::Key::Up; return true;
    case SDL_SCANCODE_DOWN: case SDL_SCANCODE_KP_2: key = Menu::Key::Down; return true;
    case SDL_SCANCODE_LEFT: case SDL_SCANCODE_KP_4: key = Menu::Key::Left; return true;
    case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_KP_6: key = Menu::Key::Right; return true;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: key = Menu::Key::Select; return true;
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: key = Menu::Key::Back; return true;
    case SDL_SCANCODE_DELETE: key = Menu::Key::Delete; return true;
    default: return false;
  }
}

}  // namespace

Frontend::Frontend(const Options& opt, amiga::Machine& machine, DiskStore& store)
    : opt_(opt), m_(machine), store_(store), input_(machine), native_(machine) {}

Frontend::~Frontend() {
  if (audio_) SDL_DestroyAudioStream(audio_);
  if (pad_) SDL_CloseGamepad(pad_);
  if (menu_tex_) SDL_DestroyTexture(menu_tex_);
  if (native_tex_) SDL_DestroyTexture(native_tex_);
  if (tex_) SDL_DestroyTexture(tex_);
  gl_.reset();
  if (ren_) SDL_DestroyRenderer(ren_);
  if (win_) SDL_DestroyWindow(win_);
  SDL_Quit();
}

bool Frontend::init() {
  if (!opt_.script.empty() && !load_script(opt_.script, script_)) {
    fprintf(stderr, "f29-retaliator: cannot read %s\n", opt_.script.c_str());
    return false;
  }
  if (!opt_.wav.empty() && !wav_.open(opt_.wav, AUDIO_RATE)) {
    fprintf(stderr, "f29-retaliator: cannot write %s\n", opt_.wav.c_str());
    return false;
  }
  if (!opt_.headless) {
    const fs::path dir = user_dir("XDG_CONFIG_HOME", ".config");
    if (!dir.empty()) settings_.load(settings_path_ = dir / "settings.conf");
  }
  if (opt_.cpu_speed) settings_.cpu_speed = opt_.cpu_speed;
  apply_settings();
  if (opt_.headless) return true;

  SDL_SetAppMetadata(TITLE, "0.1.0", "f29-retaliator");
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) return sdl_error("SDL_Init");
  if (!open_window()) return false;
  const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, AUDIO_RATE};
  audio_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
  if (audio_) SDL_ResumeAudioStreamDevice(audio_);
  else fprintf(stderr, "f29-retaliator: no sound: %s\n", SDL_GetError());
  next_frame_ = SDL_GetTicksNS();
  return true;
}

bool Frontend::open_window() {
  const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (opt_.fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
  GlView::set_attributes();
  win_ = SDL_CreateWindow(TITLE, window_w(), window_h(), flags | SDL_WINDOW_OPENGL);
  if (win_ && (gl_ = GlView::create(win_))) return true;
  fprintf(stderr, "f29-retaliator: no OpenGL 3.3, drawing without it\n");
  if (win_) SDL_DestroyWindow(win_);
  win_ = SDL_CreateWindow(TITLE, window_w(), window_h(), flags);
  if (!win_) return sdl_error("SDL_CreateWindow");
  ren_ = SDL_CreateRenderer(win_, nullptr);
  if (!ren_) return sdl_error("SDL_CreateRenderer");
  SDL_SetRenderLogicalPresentation(ren_, VIEW_W, VIEW_H, SDL_LOGICAL_PRESENTATION_LETTERBOX);
  tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, amiga::FB_W, amiga::FB_H);
  menu_tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, Menu::W, Menu::H);
  if (!tex_ || !menu_tex_) return sdl_error("SDL_CreateTexture");
  SDL_SetTextureBlendMode(menu_tex_, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
  return true;
}

int Frontend::run() {
  m_.set_host(this);
  while (!quit_ && !m_.halted()) {
    input_.update();
    run_script();
    if (!opt_.headless) poll_events();
    if (quit_) break;
    if (menu_.open() && !opt_.headless) {  // the game waits
      present();
      SDL_Delay(10);
      next_frame_ = SDL_GetTicksNS();
      continue;
    }
    send_mouse();
    m_.run_frame();
    store_.update(m_.floppy);
    if (opt_.frames >= 0 && m_.frame_count() >= uint64_t(opt_.frames)) break;
  }
  store_.update(m_.floppy, true);
  return m_.halted() ? 1 : 0;
}

void Frontend::frame(const uint32_t*, const int16_t* audio, size_t n) {
  wav_.add(audio, n);
  if (opt_.headless) return;
  show_until_next(play(audio, n));
}

// The picture with native 3D scenes, or null if there is none.
SDL_Texture* Frontend::update_native() {
  const std::vector<uint32_t>* pixels = native_.update() ? native_.picture(CPU_SCALE) : nullptr;
  if (!pixels) return nullptr;
  if (!native_tex_) {
    native_tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, 320 * CPU_SCALE, amiga::FB_H * CPU_SCALE);
    if (!native_tex_) return nullptr;
    SDL_SetTextureScaleMode(native_tex_, SDL_SCALEMODE_LINEAR);
  }
  SDL_UpdateTexture(native_tex_, nullptr, pixels->data(), 320 * CPU_SCALE * 4);
  return native_tex_;
}

bool Frontend::draw_gl(double later) {
  gl_->begin(VIEW_W, VIEW_H);
  const bool linear = settings_.filter;
  const bool native = native_.update(later);
  if (native) {
    gl_->scene(native_);
    gl_->image(native_.overlay().data(), 320, amiga::FB_H, linear, true);
  } else {
    gl_->image(m_.framebuffer().data(), amiga::FB_W, amiga::FB_H, linear, false);
  }
  if (menu_.open()) gl_->image(menu_.draw().data(), Menu::W, Menu::H, true, true, {112.0f / VIEW_W, 0, 800.0f / VIEW_W, 1});
  return native && native_.smooth();
}

bool Frontend::present(double later) {
  if (gl_) {
    const bool moving = draw_gl(later);
    gl_->end();
    return moving;
  }
  SDL_UpdateTexture(tex_, nullptr, m_.framebuffer().data(), amiga::FB_W * 4);
  SDL_SetTextureScaleMode(tex_, settings_.filter ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
  SDL_SetRenderDrawColor(ren_, 0, 0, 0, 255);
  SDL_RenderClear(ren_);
  SDL_Texture* native = update_native();
  SDL_RenderTexture(ren_, native ? native : tex_, nullptr, nullptr);
  if (menu_.open()) {
    SDL_UpdateTexture(menu_tex_, nullptr, menu_.draw().data(), Menu::W * 4);
    const SDL_FRect at{(VIEW_W - 800) / 2.0f, 0, 800, 600};
    SDL_RenderTexture(ren_, menu_tex_, nullptr, &at);
  }
  SDL_RenderPresent(ren_);
  return false;
}

// Returns how long the frame lasts, in seconds: as in the emulated machine, but
// nudged so that the sound queue stays near 50 ms.
double Frontend::play(const int16_t* audio, size_t n) {
  const double length = 1 / m_.frames_per_second();
  if (!audio_) return length;
  const double queued = SDL_GetAudioStreamQueued(audio_) / 4.0 / AUDIO_RATE;
  if (queued < 0.2) SDL_PutAudioStreamData(audio_, audio, int(n * 4));
  return length * (1 + std::clamp((queued - 0.05) * 0.2, -0.01, 0.01));
}

// Shows the last frame until the next is due by the host clock, and pictures in
// between as fast as the display takes them.
void Frontend::show_until_next(double length) {
  const Uint64 start = next_frame_;
  next_frame_ += Uint64(length * 1e9);
  Uint64 now = SDL_GetTicksNS();
  if (now > next_frame_ + 100'000'000) next_frame_ = now;  // too slow: do not catch up
  // A display slower than the machine must not hold it up.
  if (now >= next_frame_ && ++skipped_ < 5) return;
  skipped_ = 0;

  // Usually presenting waits for the display. If not, this is fast enough.
  const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win_));
  const Uint64 shortest = Uint64(0.5e9 / (mode && mode->refresh_rate > 0 ? mode->refresh_rate : 60));
  for (bool more = true; more;) {
    const Uint64 begin = now;
    more = present(now > start ? std::min(1.0, double(now - start) / (length * 1e9)) : 0);
    now = SDL_GetTicksNS();
    const Uint64 until = more ? std::min(next_frame_, begin + shortest) : next_frame_;
    if (now < until) SDL_DelayPrecise(until - now);
    now = SDL_GetTicksNS();
    more = more && now < next_frame_;
  }
}

// ---- menu ----------------------------------------------------------------

void Frontend::apply_settings() {
  m_.set_cpu_speed(settings_.cpu_speed);
  native_.configure({settings_.native != 0, settings_.smooth != 0, settings_.distance});
}

MenuItem Frontend::choice(const char* text, int& value, std::vector<std::pair<int, const char*>> options) {
  auto index = [options, &value] {
    int best = 0;
    for (int i = 0; i < int(options.size()); ++i)
      if (options[size_t(i)].first <= value) best = i;
    return best;
  };
  MenuItem item;
  item.text = text;
  item.value = [options, index] { return std::string(options[size_t(index())].second); };
  item.change = [this, options, index, &value](int step) {
    const int n = int(options.size());
    value = options[size_t((index() + step + n) % n)].first;
    apply_settings();
    if (!settings_path_.empty() && !settings_.save(settings_path_)) menu_.message = "Cannot write " + settings_path_.string();
  };
  return item;
}

void Frontend::toggle_fullscreen() {
  SDL_SetWindowFullscreen(win_, !(SDL_GetWindowFlags(win_) & SDL_WINDOW_FULLSCREEN));
}

void Frontend::toggle_menu() {
  if (menu_.open()) menu_.close();
  else open_menu();
}

void Frontend::open_menu() {
  if (!opt_.headless) {
    release_all();
    if (audio_) SDL_ClearAudioStream(audio_);
  }
  MenuPage page{"F-29 RETALIATOR", {}};
  page.items.push_back({.text = "Continue", .select = [this] { menu_.close(); }});
  page.items.push_back({.text = "Save...", .select = [this] { open_slots(true); }});
  page.items.push_back({.text = "Load...", .select = [this] { open_slots(false); }});
  page.items.push_back({.text = "Controls", .select = [this] { open_controls(); }});
  page.items.push_back(choice("Processor", settings_.cpu_speed, {{1, "Amiga 500"}, {2, "2x, faster game"}, {4, "4x, faster game"}}));
  page.items.push_back(choice("3D scenes", settings_.native, {{0, "original"}, {1, "high resolution"}}));
  if (settings_.native) {
    page.items.push_back(choice("  Motion", settings_.smooth, {{0, "original steps"}, {1, "smooth"}}));
    page.items.push_back(choice("  View distance", settings_.distance, {{1, "original"}, {2, "2x"}, {4, "4x"}, {8, "8x"}}));
  }
  page.items.push_back(choice("Pixels", settings_.filter, {{0, "sharp"}, {1, "smoothed"}}));
  if (win_) page.items.push_back({.text = "Full screen on / off", .select = [this] { toggle_fullscreen(); }});
  page.items.push_back({.text = "Quit", .select = [this] { quit_ = true; }});
  menu_.push(std::move(page));
}

void Frontend::open_controls() {
  MenuPage page{"CONTROLS", {}};
  auto line = [&page](const char* text, const char* value) {
    page.items.push_back({.text = text, .value = [value] { return std::string(value); }});
  };
  line("Fly", "left stick, arrows");
  line("Fire", "A, RT, Space, right Ctrl");
  line("Throttle", "LB, RB, keys - and =");
  line("Afterburner", "Y, 8");
  line("Next weapon", "B, Return");
  line("Lock target", "X, T");
  line("Brakes, flaps, gear", "LT, L3, Back or B, F, G");
  line("Chaff, flare", "R3 (flare), keypad 0 and .");
  line("Views", "D-pad, F1 to F10, 4 to 7");
  line("Joystick, mouse, keyboard", "J, M, K");
  line("Eject, pause", "Escape twice, P");
  line("This menu", "Start, F12");
  page.items.push_back({.text = "Gamepad", .value = [this] {
    const char* name = pad_ ? SDL_GetGamepadName(pad_) : nullptr;
    return std::string(name ? name : pad_ ? "connected" : "none").substr(0, 40);
  }});
  menu_.push(std::move(page));
}

void Frontend::menu_command(Menu::Key key) {
  if (key != Menu::Key::Select && key != Menu::Key::Delete) pending_ = Pending::None;
  menu_.key(key);
}

void Frontend::open_slots(bool saving) {
  if (store_.states_dir().empty()) { menu_.message = "No place for savestates: no home directory"; return; }
  pending_ = Pending::None;
  MenuPage page = make_slots(saving);
  const bool empty = page.items.empty();
  menu_.push(std::move(page));
  if (empty) menu_.message = "There are no savestates";
}

MenuPage Frontend::make_slots(bool saving) {
  struct Found { SavedState state; std::time_t time; int number; };
  std::vector<Found> found;
  for (const fs::path& path : store_.state_files()) {
    std::ifstream in(path, std::ios::binary);
    StateHeader header;
    const StateHeaderKind kind = read_state_header(in, header);
    if (kind == StateHeaderKind::Bad) continue;
    Found row;
    row.number = state_file_number(path);
    row.state.path = path;
    if (kind == StateHeaderKind::Ok) {
      row.time = std::time_t(header.time);
      row.state.picture = true;
      row.state.header = header;
      row.state.label = time_label(row.time);
      if (row.state.label.empty()) row.state.label = "unknown time";
    } else {
      row.time = file_time(path);
      row.state.label = time_label(row.time);
      if (row.state.label.empty()) row.state.label = "from another version";
    }
    found.push_back(std::move(row));
  }
  std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
    if (a.time != b.time) return a.time > b.time;
    return a.number > b.number;
  });
  slots_.clear();
  for (Found& row : found) slots_.push_back(std::move(row.state));

  MenuPage page{saving ? "SAVE" : "LOAD", {}};
  page.hint = "Arrows, Return, Delete, Escape";
  if (saving) page.items.push_back({.text = "New save", .select = [this] { save_new(); }});
  for (int i = 0; i < int(slots_.size()); ++i) {
    MenuItem item;
    item.text = slots_[size_t(i)].label;
    if (slots_[size_t(i)].picture)
      item.picture = [this, i]() -> const uint32_t* { return slots_[size_t(i)].header.picture; };
    const fs::path path = slots_[size_t(i)].path;
    const int index = int(page.items.size());
    item.select = [this, path, saving] { saving ? save_existing(path) : load_saved(path); };
    item.remove = [this, path, saving, index] { delete_saved(path, saving, index); };
    page.items.push_back(std::move(item));
  }
  return page;
}

void Frontend::save_new() {
  const std::string error = write_state(store_.new_state_path(), m_, store_.checksum());
  if (!error.empty()) { menu_.message = error; return; }
  menu_.close();
}

void Frontend::save_existing(const fs::path& path) {
  if (pending_ != Pending::Replace || pending_path_ != path) {
    pending_ = Pending::Replace;
    pending_path_ = path;
    menu_.message = "Select again to replace";
    return;
  }
  pending_ = Pending::None;
  const std::string error = write_state(path, m_, store_.checksum());
  if (!error.empty()) { menu_.message = error; return; }
  menu_.close();
}

void Frontend::load_saved(const fs::path& path) {
  const std::string error = load_state(path);
  if (!error.empty()) { menu_.message = error; return; }
  menu_.close();
}

void Frontend::delete_saved(const fs::path& path, bool saving, int index) {
  if (pending_ != Pending::Delete || pending_path_ != path) {
    pending_ = Pending::Delete;
    pending_path_ = path;
    menu_.message = "Select again to delete";
    return;
  }
  pending_ = Pending::None;
  std::error_code ec;
  if (!fs::remove(path, ec) || ec) { menu_.message = "cannot delete " + path.string(); return; }
  MenuPage page = make_slots(saving);
  if (!page.items.empty()) page.at = std::min(index, int(page.items.size()) - 1);
  const bool empty = page.items.empty();
  menu_.replace(std::move(page));
  menu_.message = empty ? "There are no savestates" : "Deleted";
}

std::string Frontend::load_state(const fs::path& path) {
  const std::string error = read_state(path, m_, store_.checksum());
  if (error.empty()) {
    input_.forget();
    native_.forget();
    mouse_[0] = mouse_[1] = 0;
    if (audio_) SDL_ClearAudioStream(audio_);
  }
  return error;
}

// ---- input ---------------------------------------------------------------

void Frontend::set_grab(bool on) {
  if (!win_ || grab_ == on) return;
  grab_ = on;
  SDL_SetWindowRelativeMouseMode(win_, on);
  SDL_SetWindowTitle(win_, on ? (std::string(TITLE) + "  [F12: menu, releases the mouse]").c_str() : TITLE);
  mouse_[0] = mouse_[1] = 0;
  if (!on) { m_.mouse_button(0, false); m_.mouse_button(1, false); }
}

void Frontend::release_all() {
  input_.release_all();
  set_grab(false);
}

void Frontend::poll_events() {
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    switch (e.type) {
      case SDL_EVENT_QUIT: quit_ = true; break;
      case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: key_event(e.key); break;
      case SDL_EVENT_WINDOW_FOCUS_LOST: release_all(); break;
      case SDL_EVENT_MOUSE_MOTION: if (grab_) move_mouse(e.motion.xrel, e.motion.yrel); break;
      case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: mouse_event(e.button); break;
      default: pad_event(e); break;
    }
  }
  if (pad_) poll_pad();
}

void Frontend::key_event(const SDL_KeyboardEvent& e) {
  const SDL_Scancode sc = e.scancode;
  const bool alt = e.mod & SDL_KMOD_ALT;
  if (Menu::Key k; menu_.open() && e.down && !alt && menu_key(sc, k)) { menu_command(k); return; }
  if (e.repeat) return;
  if (e.down && (sc == SDL_SCANCODE_F11 || (sc == SDL_SCANCODE_RETURN && alt))) toggle_fullscreen();
  else if (sc == SDL_SCANCODE_F12) { if (e.down) toggle_menu(); }
  else if (!menu_.open()) input_.key(sc, e.down);
}

void Frontend::mouse_event(const SDL_MouseButtonEvent& e) {
  if (menu_.open()) return;
  if (!grab_) { if (e.down && e.button == SDL_BUTTON_LEFT) set_grab(true); return; }
  if (e.button == SDL_BUTTON_LEFT) m_.mouse_button(0, e.down);
  if (e.button == SDL_BUTTON_RIGHT) m_.mouse_button(1, e.down);
}

// Window coordinates to mouse counts, keeping the fraction.
void Frontend::move_mouse(float dx, float dy) {
  int w = 1, h = 1;
  SDL_GetWindowSize(win_, &w, &h);
  const double f = COUNTS_PER_PIXEL * 320.0 / std::max(1, std::min(w, h * VIEW_W / VIEW_H));
  mouse_[0] += dx * f;
  mouse_[1] += dy * f;
}

// Once per frame. The game takes the difference of two counters for a signed
// byte, so that a fast movement has to be spread over several frames.
void Frontend::send_mouse() {
  const int x = int(std::clamp(mouse_[0], -100.0, 100.0)), y = int(std::clamp(mouse_[1], -100.0, 100.0));
  mouse_[0] -= x;
  mouse_[1] -= y;
  m_.mouse_move(x, y);
}

// Gamepads come and go. The first one is used until it is unplugged.
void Frontend::pad_event(const SDL_Event& e) {
  switch (e.type) {
    case SDL_EVENT_GAMEPAD_ADDED:
      if (!pad_) pad_ = SDL_OpenGamepad(e.gdevice.which);
      break;
    case SDL_EVENT_GAMEPAD_REMOVED: {
      if (!pad_ || e.gdevice.which != SDL_GetGamepadID(pad_)) break;
      input_.release_buttons();
      SDL_CloseGamepad(pad_);
      pad_ = nullptr;
      int n = 0;
      SDL_JoystickID* ids = SDL_GetGamepads(&n);
      for (int i = 0; ids && i < n && !pad_; ++i) pad_ = SDL_OpenGamepad(ids[i]);
      SDL_free(ids);
      break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP:
      if (pad_ && e.gbutton.which == SDL_GetGamepadID(pad_)) pad_button(e.gbutton.button, e.gbutton.down);
      break;
  }
}

void Frontend::pad_button(int b, bool down) {
  if (b == SDL_GAMEPAD_BUTTON_START || b == SDL_GAMEPAD_BUTTON_GUIDE) {
    if (down) toggle_menu();
    return;
  }
  if (!menu_.open()) {
    input_.button(b, down);
    return;
  }
  if (!down) return;
  switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: menu_.key(Menu::Key::Up); break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: menu_.key(Menu::Key::Down); break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: menu_.key(Menu::Key::Left); break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: menu_.key(Menu::Key::Right); break;
    case SDL_GAMEPAD_BUTTON_SOUTH: menu_command(Menu::Key::Select); break;
    case SDL_GAMEPAD_BUTTON_EAST: menu_command(Menu::Key::Back); break;
    case SDL_GAMEPAD_BUTTON_WEST: menu_command(Menu::Key::Delete); break;
  }
}

void Frontend::poll_pad() {
  auto axis = [this](SDL_GamepadAxis a) { return int(SDL_GetGamepadAxis(pad_, a)); };
  const int x = axis(SDL_GAMEPAD_AXIS_LEFTX), y = axis(SDL_GAMEPAD_AXIS_LEFTY);
  if (!menu_.open()) {
    input_.axes(x, y, axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER), axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    return;
  }
  constexpr int DEAD = 18000;
  const int dir = y < -DEAD ? 1 : y > DEAD ? 2 : x < -DEAD ? 3 : x > DEAD ? 4 : 0;
  const Uint64 now = SDL_GetTicks();
  if (dir && (dir != pad_dir_ || now >= pad_repeat_)) {
    pad_repeat_ = now + (dir != pad_dir_ ? 400 : 120);
    constexpr Menu::Key KEYS[] = {Menu::Key::Up, Menu::Key::Down, Menu::Key::Left, Menu::Key::Right};
    menu_command(KEYS[dir - 1]);
  }
  pad_dir_ = dir;
}

// ---- scripts -------------------------------------------------------------

void Frontend::run_script() {
  for (; script_pos_ < script_.size() && script_[script_pos_].frame <= m_.frame_count() && !quit_; ++script_pos_) {
    const ScriptEvent& e = script_[script_pos_];
    if (script_event(e)) continue;
    fprintf(stderr, "f29-retaliator: bad script event: %s %s\n", e.cmd.c_str(), e.args.empty() ? "" : e.args[0].c_str());
    quit_ = true;
  }
}

bool Frontend::script_event(const ScriptEvent& e) {
  auto arg = [&e](size_t i) { return i < e.args.size() ? e.args[i] : std::string(); };
  auto num = [&arg](size_t i) { return std::atoi(arg(i).c_str()); };
  auto written = [&arg](bool ok) {
    if (!ok) fprintf(stderr, "f29-retaliator: cannot write %s\n", arg(0).c_str());
    return ok;
  };
  if (e.cmd == "key") {
    std::string name = arg(0);
    std::replace(name.begin(), name.end(), '_', ' ');
    const SDL_Scancode sc = SDL_GetScancodeFromName(name.c_str());
    if (amiga_rawkey(sc) < 0) return false;
    if (arg(1) == "down" || arg(1) == "up") input_.key(sc, arg(1) == "down");
    else input_.tap(sc);
  } else if (e.cmd == "joy") {
    auto has = [s = arg(0)](char c) { return s.find(c) != std::string::npos; };
    input_.script_joystick(has('u'), has('d'), has('l'), has('r'), has('f'), has('g'));
  } else if (e.cmd == "button") {
    const SDL_GamepadButton b = SDL_GetGamepadButtonFromString(arg(0).c_str());
    if (b == SDL_GAMEPAD_BUTTON_INVALID) return false;
    pad_button(b, arg(1) != "up");
  } else if (e.cmd == "axes") {
    input_.axes(num(0), num(1), num(2), num(3));
  } else if (e.cmd == "mouse") {
    m_.mouse_move(num(0), num(1));
  } else if (e.cmd == "lmb" || e.cmd == "rmb") {
    m_.mouse_button(e.cmd == "rmb", num(0) != 0);
  } else if (e.cmd == "shot") {
    return written(write_ppm(arg(0), m_.framebuffer(), amiga::FB_W, amiga::FB_H, 2));
  } else if (e.cmd == "view") {
    if (gl_) {  // what the window shows, with the menu
      draw_gl(0);
      int w = 0, h = 0;
      const std::vector<uint32_t> pixels = gl_->read(w, h);
      return written(write_ppm(arg(0), pixels, w, h, 1));
    }
    const std::vector<uint32_t>* pixels = native_.update() ? native_.picture(CPU_SCALE) : nullptr;
    if (!pixels) fprintf(stderr, "f29-retaliator: no native scene\n");
    return pixels && written(write_ppm(arg(0), *pixels, 320 * CPU_SCALE, amiga::FB_H * CPU_SCALE, 1));
  } else if (e.cmd == "save" || e.cmd == "load") {
    const std::string error = e.cmd == "save" ? write_state(arg(0), m_, store_.checksum()) : load_state(arg(0));
    if (!error.empty()) fprintf(stderr, "f29-retaliator: %s\n", error.c_str());
    return error.empty();
  } else if (e.cmd == "menu") {
    Menu::Key k;
    if (arg(0) == "toggle") toggle_menu();
    else if (menu_key(SDL_GetScancodeFromName(arg(0).c_str()), k)) menu_command(k);
    else return false;
  } else if (e.cmd == "set") {
    bool known = false;
    settings_.each([&](const char* key, int& value, int least, int most) {
      if (arg(0) != key) return;
      value = std::clamp(num(1), least, most);
      known = true;
    });
    apply_settings();
    return known;
  } else if (e.cmd == "ram") {
    std::ofstream out(arg(0), std::ios::binary);
    out.write(reinterpret_cast<const char*>(m_.ram), std::streamsize(m_.ram_size));
    return written(bool(out.flush()));
  } else if (e.cmd == "profile") {
    if (!m_.profile) {
      m_.profile = std::make_unique<amiga::Machine::Profile>();
      m_.profile->count.resize(m_.ram_size / 2);
    } else {
      const bool ok = m_.write_profile(arg(0));
      m_.profile.reset();
      return written(ok);
    }
  } else if (e.cmd == "quit") {
    quit_ = true;
  } else {
    return false;
  }
  return true;
}
