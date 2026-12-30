// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "frontend.hpp"
#include "app_icon.h"
#include "pilot_card.hpp"
#include "startup_report.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

namespace fs = std::filesystem;

namespace {

constexpr const char* TITLE = "f29rx";

// The web build keeps saves in IndexedDB (the page mounts it). No-op elsewhere.
void persist_files() {
#ifdef __EMSCRIPTEN__
  EM_ASM({ FS.syncfs(false, function(err) { if (err) console.warn("f29rx: saving failed", err); }); });
#endif
}

bool sdl_error(const char* what) {
  fprintf(stderr, "f29rx: %s: %s\n", what, SDL_GetError());
  return false;
}

std::string time_label(std::time_t t) {
  if (t <= 0) return {};
  std::tm tm{};
#if defined(_WIN32)
  if (localtime_s(&tm, &t) != 0) return {};
#else
  if (!localtime_r(&t, &tm)) return {};
#endif
  char text[32];
  return std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", &tm) ? text : "";
}

std::time_t file_time(const fs::path& path) {
  std::error_code ec;
  const auto written = fs::last_write_time(path, ec);
  if (ec) return 0;
  // Portable across GCC 9 (ArkOS sysroot, no std::chrono::clock_cast) and newer compilers.
  const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
      written - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
  return std::chrono::system_clock::to_time_t(sctp);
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

const char* face_name(SDL_Gamepad* pad, SDL_GamepadButton button) {
  const SDL_GamepadType type = pad ? SDL_GetGamepadType(pad) : SDL_GAMEPAD_TYPE_STANDARD;
  const SDL_GamepadButtonLabel label = pad ? SDL_GetGamepadButtonLabel(pad, button)
                                           : SDL_GetGamepadButtonLabelForType(type, button);
  switch (label) {
    case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
    case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
    case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return "Cross";
    case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return "Circle";
    case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return "Square";
    case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "Triangle";
    default: return "A";
  }
}

// Shoulder names for the pad family SDL reports. `trigger` is the axis button.
const char* shoulder_name(SDL_Gamepad* pad, bool right, bool trigger) {
  const SDL_GamepadType type = pad ? SDL_GetGamepadType(pad) : SDL_GAMEPAD_TYPE_STANDARD;
  const bool ps = type == SDL_GAMEPAD_TYPE_PS3 || type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5;
  const bool nintendo = type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO
      || type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT
      || type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT
      || type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR;
  if (ps) return right ? (trigger ? "R2" : "R1") : (trigger ? "L2" : "L1");
  if (nintendo) return right ? (trigger ? "ZR" : "R") : (trigger ? "ZL" : "L");
  return right ? (trigger ? "RT" : "RB") : (trigger ? "LT" : "LB");
}

pilot_card::Pad prompts_for(SDL_Gamepad* pad) {
  using Face = pilot_card::Pad::Face;
  pilot_card::Pad out;
  const SDL_GamepadType type = pad ? SDL_GetGamepadType(pad) : SDL_GAMEPAD_TYPE_STANDARD;
  switch (type) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
      out.family = pilot_card::Pad::Family::PlayStation;
      break;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
      out.family = pilot_card::Pad::Family::Nintendo;
      break;
    default: break;
  }
  auto face = [&](SDL_GamepadButton b) {
    switch (pad ? SDL_GetGamepadButtonLabel(pad, b) : SDL_GetGamepadButtonLabelForType(type, b)) {
      case SDL_GAMEPAD_BUTTON_LABEL_B: return Face::B;
      case SDL_GAMEPAD_BUTTON_LABEL_X: return Face::X;
      case SDL_GAMEPAD_BUTTON_LABEL_Y: return Face::Y;
      case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return Face::Cross;
      case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return Face::Circle;
      case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return Face::Square;
      case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return Face::Triangle;
      default: return Face::A;
    }
  };
  out.south = face(SDL_GAMEPAD_BUTTON_SOUTH);
  out.east = face(SDL_GAMEPAD_BUTTON_EAST);
  out.west = face(SDL_GAMEPAD_BUTTON_WEST);
  out.north = face(SDL_GAMEPAD_BUTTON_NORTH);
  return out;
}

// The menu keeps its shape and fills the height of the emulated screen.
SDL_FRect menu_on(pilot_card::Rect game) {
  const float s = float(game.h) / float(Menu::H);
  const float mw = float(Menu::W) * s;
  return {float(game.x) + (float(game.w) - mw) / 2.f, float(game.y), mw, float(game.h)};
}

// OpenGL places a quad in fractions of the viewport. These are fractions of the game.
SDL_FRect menu_fraction(pilot_card::Rect game) {
  const SDL_FRect at = menu_on(game);
  return {(at.x - float(game.x)) / float(game.w), 0.f, at.w / float(game.w), 1.f};
}

// In VR the menu is ahead of the pilot, the two columns are beside it and the brief
// is below like a kneeboard, all at arm's length and turned to the pilot.
constexpr float VR_PANEL_SCALE = 2.5f;     // pixels per unit
constexpr double VR_UNIT = .00115;         // metres
constexpr double VR_MENU_DISTANCE = .68;   // metres, in front of the instruments
constexpr double VR_MENU_PITCH = -.02, VR_COLUMN_YAW = .66, VR_BRIEF_PITCH = -.86;  // radians
enum VrSlot { VR_PICTURE, VR_HUD, VR_MENU, VR_FLIGHT, VR_SYSTEMS, VR_BRIEF };

constexpr float VR_EYE_CHOICES[] = {-1.f, 0.f, 0.032f, 0.064f, 0.1f, 0.2f, 0.5f, 1.f, 2.f, 5.f};
constexpr float VR_COCKPIT_DISTANCES[] = {0.5f, 0.6f, 0.7f, 0.8f, 1.0f, 1.5f, 0.f};

}  // namespace

Frontend::Frontend(const Options& opt, Computer& machine, DiskStore& store)
    : opt_(opt), m_(machine), view_h_(int(std::lround(VIEW_W * machine.picture_height() / 4))), store_(store), input_(machine),
      native_(NativeView::create(machine)),
      vr_3d_cockpit_(opt.vr_3d_cockpit) {}

Frontend::~Frontend() {
  if (audio_) SDL_DestroyAudioStream(audio_);
  if (pad_) SDL_CloseGamepad(pad_);
  if (help_tex_) SDL_DestroyTexture(help_tex_);
  if (menu_tex_) SDL_DestroyTexture(menu_tex_);
  if (native_tex_) SDL_DestroyTexture(native_tex_);
  if (tex_) SDL_DestroyTexture(tex_);
  vr_.shutdown();  // while the OpenGL context still exists
  gl_.reset();
  if (ren_) SDL_DestroyRenderer(ren_);
  if (win_) SDL_DestroyWindow(win_);
  SDL_Quit();
}

int Frontend::window_w() const {
  if (opt_.width) return opt_.width;
  if (opt_.vr && vr_opt_.simulate) return 2 * std::clamp(vr_opt_.eye_size, 64, 4096);
  return VIEW_W * opt_.scale / 3;
}

int Frontend::window_h() const {
  if (opt_.height) return opt_.height;
  if (opt_.vr && vr_opt_.simulate) return std::clamp(vr_opt_.eye_size, 64, 4096);
  return view_h_ * opt_.scale / 3;
}

bool Frontend::init() {
  if (!opt_.script.empty() && !load_script(opt_.script, script_)) {
    fprintf(stderr, "f29rx: cannot read %s\n", opt_.script.c_str());
    return false;
  }
  if (!opt_.wav.empty() && !wav_.open(opt_.wav, AUDIO_RATE)) {
    fprintf(stderr, "f29rx: cannot write %s\n", opt_.wav.c_str());
    return false;
  }
  if (!opt_.headless) {
    settings_path_ = settings_file();
    if (!settings_path_.empty()) settings_.load(settings_path_);
  }
  if (opt_.cpu_speed) settings_.cpu_speed = opt_.cpu_speed;
  if (opt_.original) settings_.native = 0;
  if (opt_.vr) {
    settings_.native = 1;
    if (const char* sim = std::getenv("F29_VR_SIM")) vr::parse_sim(sim, vr_opt_);
    if (opt_.vr_mono) vr_opt_.stereo = false;
  }
  load_sounds();
  apply_settings();
  if (opt_.headless) return true;

  SDL_SetAppMetadata(TITLE, F29_VERSION, "f29rx");
  if (opt_.vr) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) return sdl_error("SDL_Init");
  if (!open_window()) return false;
  report_video(win_);
  if (ren_) report_renderer(ren_);
  if (opt_.vr) {
    if (!gl_) {
      fprintf(stderr, "f29rx: --vr requires OpenGL 3.3\n");
      return false;
    }
    std::string err;
    if (!vr_.init([](const char* n) { return reinterpret_cast<void*>(SDL_GL_GetProcAddress(n)); }, vr_opt_, err)) {
      fprintf(stderr, "f29rx: --vr: %s\n", err.c_str());
      return false;
    }
    vr_on_ = true;
    fprintf(stderr, "f29rx: vr: %s\n", vr_.description().c_str());
    if (!vr_.simulated() || opt_.fast) gl_->set_vsync(false);
  } else if (gl_ && opt_.fast) {
    gl_->set_vsync(false);
  }
  const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, AUDIO_RATE};
  audio_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
  if (audio_) {
    SDL_ResumeAudioStreamDevice(audio_);
    report_audio(SDL_GetAudioStreamDevice(audio_));
  } else {
    fprintf(stderr, "f29rx: no sound: %s\n", SDL_GetError());
  }
  next_frame_ = SDL_GetTicksNS();
  return true;
}

bool Frontend::open_window() {
  const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (opt_.fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
  GlView::set_attributes();
  win_ = SDL_CreateWindow(TITLE, window_w(), window_h(), flags | SDL_WINDOW_OPENGL);
  if (win_ && (gl_ = GlView::create(win_))) {
    app_icon_set(win_);
    return true;
  }
  if (opt_.vr) return false;
#ifdef F29_GLES
  fprintf(stderr, "f29rx: no OpenGL ES 3.0, drawing without it\n");
#else
  fprintf(stderr, "f29rx: no OpenGL 3.3, drawing without it\n");
#endif
  if (win_) SDL_DestroyWindow(win_);
  win_ = SDL_CreateWindow(TITLE, window_w(), window_h(), flags);
  if (!win_) return sdl_error("SDL_CreateWindow");
  app_icon_set(win_);
  ren_ = SDL_CreateRenderer(win_, nullptr);
  if (!ren_) return sdl_error("SDL_CreateRenderer");
  SDL_SetRenderLogicalPresentation(ren_, VIEW_W, view_h_, SDL_LOGICAL_PRESENTATION_LETTERBOX);
  tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, FB_W, FB_H);
  if (!tex_) return sdl_error("SDL_CreateTexture");
  return true;
}

int Frontend::run() {
  m_.set_host(this);
#ifdef __EMSCRIPTEN__
  // A blocking loop never returns to the browser, so input and WebGL stall.
  emscripten_set_main_loop_arg([](void* p) {
    auto* self = static_cast<Frontend*>(p);
    if (!self->step()) {
      self->finish();
      emscripten_cancel_main_loop();
    }
  }, this, 0, 1);
  return 0;
#else
  while (step()) {}
  finish();
  return m_.crashed() ? 1 : 0;
#endif
}

bool Frontend::step() {
  if (quit_ || m_.halted()) return false;
#ifdef __EMSCRIPTEN__
  // Called once per animation frame: skip until the machine's next frame is due.
  if (!(menu_.open() && !opt_.headless) && !opt_.fast && next_frame_ != 0) {
    const Uint64 now = SDL_GetTicksNS();
    if (now + 1'000'000 < next_frame_) return true;
  }
#endif
  input_.update();
  run_script();
  if (!opt_.headless) poll_events();
  if (quit_) return false;
  if (menu_.open() && !opt_.headless) {  // the game waits
    present();
#ifndef __EMSCRIPTEN__
    if (!vr_.paced()) SDL_Delay(10);
#endif
    next_frame_ = SDL_GetTicksNS();
    return true;
  }
  send_mouse();
  m_.run_frame();
  store_.update(m_);
  if (opt_.frames >= 0 && m_.frame_count() >= uint64_t(opt_.frames)) return false;
  return true;
}

void Frontend::finish() {
  store_.update(m_, true);
  persist_files();
}

void Frontend::frame(const uint32_t*, const int16_t* audio, size_t n) {
  wav_.add(audio, n);
  if (opt_.headless) return;
#ifdef __EMSCRIPTEN__
  if (!opt_.fast) {
    frame_len_ = play(audio, n);
    next_frame_ += Uint64(frame_len_ * 1e9);
    const Uint64 now = SDL_GetTicksNS();
    if (now > next_frame_ + 100'000'000) next_frame_ = now;
  }
  present(0);
  return;
#else
  if (opt_.fast) {
    present(0);
    return;
  }
  show_until_next(play(audio, n));
#endif
}

// The picture with native 3D scenes, or null if there is none.
SDL_Texture* Frontend::update_native() {
  const std::vector<uint32_t>* pixels = native_->update() ? native_->picture(CPU_SCALE) : nullptr;
  if (!pixels) return nullptr;
  if (!native_tex_) {
    native_tex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, 320 * CPU_SCALE, FB_H * CPU_SCALE);
    if (!native_tex_) return nullptr;
    SDL_SetTextureScaleMode(native_tex_, SDL_SCALEMODE_LINEAR);
  }
  SDL_UpdateTexture(native_tex_, nullptr, pixels->data(), 320 * CPU_SCALE * 4);
  return native_tex_;
}

bool Frontend::draw_gl(double later) {
  const bool menu = menu_.open();
  const pilot_card::Frame frame = picture_frame();
  const SDL_FRect game{float(frame.game.x), float(frame.game.y), float(frame.game.w), float(frame.game.h)};
  const bool linear = settings_.filter;
  const bool native = native_->update(later);
  cockpit_shown_ = native && settings_.cockpit && native_->frame().has_panel();
  if (cockpit_shown_ && !menu) {  // not a picture of the game: it fills the window
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(win_, &w, &h);
    gl_->begin(std::max(w, 1), std::max(h, 1));
  } else {
    gl_->begin(frame.w, frame.h, menu ? game : SDL_FRect{-1.f, -1.f, -1.f, -1.f});
  }
  const bool looking = update_look();
  const bool moved = cockpit_shown_ && settings_.motion;
  const Motion::Pose head = update_motion(moved, later).pose(settings_.motion);
  if (cockpit_shown_) {
    constexpr double DEGREE = 3.14159265358979323846 / 180;
    gl_->cockpit(*native_, vr::monitor_view(look_[0] * DEGREE, look_[1] * DEGREE, gl_->area_w(), gl_->area_h(),
                                             settings_.fov * DEGREE, head.pos, {head.pitch, head.yaw, head.roll}));
  } else if (native) {
    gl_->scene(*native_);
    gl_->image(native_->overlay().data(), 320, FB_H, linear, true);
  } else {
    gl_->image(m_.framebuffer().data(), FB_W, FB_H, linear, false);
  }
  if (menu) {
    const bool changed = draw_help(frame);
    gl_->cover(changed ? help_.pixels().data() : nullptr, help_.w(), help_.h());
    const ui::Canvas& drawn = menu_.draw(help_.scale() * float(frame.game.h) / float(Menu::H));
    gl_->image(drawn.pixels().data(), drawn.w(), drawn.h(), true, true, menu_fraction(frame.game));
  }
  return (native && native_->smooth()) || looking || moved;
}

const Motion& Frontend::update_motion(bool on, double later) {
  const Jolts jolts = native_->take_jolts();
  if (on) motion_.update(native_->flight(), jolts, double(native_->frame().controls.right),
                         (double(m_.frame_count()) + later) / m_.frames_per_second(), native_->flying());
  else motion_.forget();
  return motion_;
}

// The runtime has ended or wants the headset back: the game goes on in the window.
void Frontend::leave_vr() {
  fprintf(stderr, "f29rx: vr: the runtime has ended\n");
  vr_.shutdown();
  vr_on_ = false;
  if (!opt_.fast) gl_->set_vsync(true);
  apply_settings();
  menu_.close();
  open_menu();
}

bool Frontend::draw_vr(double later, bool& rendered) {
  rendered = false;
  const vr::Session::Step step = vr_.begin_frame(vr_head_);
  if (vr_.exit_requested()) {
    leave_vr();
    return false;
  }
  if (step == vr::Session::Step::Idle) return false;
  rendered = true;
  bool moving = false;
  if (step == vr::Session::Step::Render) {
    const bool menu = menu_.open();
    const bool native = native_->update(later);
    const bool has_panel = native && native_->frame().has_panel();
    const bool modelled = has_panel && vr_3d_cockpit_;
    if (native) {
      gl_->vr_set_image(0, native_->panel_overlay().data(), 320, FB_H, GlView::Alpha::Straight);
      gl_->vr_set_image(1, native_->hud().data(), 320, FB_H, GlView::Alpha::Straight);
    } else {
      gl_->vr_set_image(0, m_.framebuffer().data(), FB_W, FB_H, GlView::Alpha::None);
    }
    if (menu) upload_vr_menu();
    // The cockpit moves around the player, but the view never turns by itself.
    const bool moved = has_panel && settings_.vr_motion;
    const Motion::Pose pose = update_motion(moved, later).pose(.5 * settings_.vr_motion);
    const vr::HeadView head = vr_head_;  // of the menu, which stays in its place
    if (moved) vr::shift(vr_head_, pose.pos);
    constexpr did::Viewport FLAT_VP{319, 199, 160, 100};
    for (int i = 0; i < 2; ++i) {
      const vr::EyeView& eye = vr_head_.eye[i];
      vr_.begin_eye(i);
      gl_->vr_begin_eye(eye.width, eye.height);
      if (native) {
        gl_->vr_scene_eye(*native_, vr_head_, i);
        if (has_panel) {
          gl_->vr_cockpit_eye(0, eye, vr_head_.head_from_seat, *native_, vr_cockpit_distance_, modelled);
          if (!modelled)
            gl_->vr_screen_eye(0, eye, vr_head_.head_from_seat, native_->viewport(), 1.f, true, vr_cockpit_distance_);
          // Collimated HUD symbols at infinity, aligned with the 3D horizon.
          gl_->vr_screen_eye(1, eye, vr_head_.head_from_seat, native_->viewport(), 1.f, true, 0.f);
        } else {
          gl_->vr_screen_eye(0, eye, vr_head_.head_from_seat, native_->viewport(), 1.f, true, 0.f);
          gl_->vr_screen_eye(1, eye, vr_head_.head_from_seat, native_->viewport(), 1.f, true, 0.f);
        }
      } else {
        gl_->vr_screen_eye(0, eye, vr_head_.head_from_seat, FLAT_VP, 0.8f, false, 1.2f);
      }
      if (menu) draw_vr_menu(head.eye[i]);
      vr_.end_eye(i);
    }
    moving = native && (native_->smooth() || moved);
  }
  vr_.end_frame();
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(win_, &w, &h);
  vr_.mirror(w, h);
  return moving;
}

pilot_card::Frame Frontend::picture_frame() const {
  if (!menu_.open()) return {VIEW_W, view_h_, {0, 0, VIEW_W, view_h_}};
  int w = VIEW_W, h = view_h_;
  if (gl_) SDL_GetWindowSizeInPixels(win_, &w, &h);
  else if (!ren_ || !SDL_GetRenderOutputSize(ren_, &w, &h)) SDL_GetWindowSizeInPixels(win_, &w, &h);
  return pilot_card::place(w, h, VIEW_W, view_h_);
}

float Frontend::picture_scale(const pilot_card::Frame& frame) const {
  int w = frame.w, h = frame.h;
  if (gl_) SDL_GetWindowSizeInPixels(win_, &w, &h);
  else if (ren_) SDL_GetRenderOutputSize(ren_, &w, &h);
  return std::clamp(std::min(float(w) / float(frame.w), float(h) / float(frame.h)), 0.1f, 2.5f);
}

pilot_card::Pad Frontend::prompts() const {
  pilot_card::Pad pad = prompts_for(pad_);
  pad.dos = m_.platform() == Platform::Pc;
  pad.look = gl_ && !vr_on_ && settings_.native && settings_.cockpit;
  return pad;
}

bool Frontend::draw_help(const pilot_card::Frame& frame) {
  const HelpKey key{frame, prompts(), picture_scale(frame)};
  if (key == help_key_) return false;
  help_key_ = key;
  help_.reset(float(frame.w), float(frame.h), key.scale);
  pilot_card::draw(help_, frame.w, frame.h, frame.game, key.pad);
  return true;
}

void Frontend::upload_vr_menu() {
  auto set = [this](int slot, const ui::Canvas& c) {
    gl_->vr_set_image(slot, c.pixels().data(), c.w(), c.h(), GlView::Alpha::Panel);
  };
  set(VR_MENU, menu_.draw(VR_PANEL_SCALE));
  const HelpKey key{{}, prompts(), VR_PANEL_SCALE};
  if (key == vr_help_key_) return;
  vr_help_key_ = key;
  ui::Canvas canvas;
  using namespace pilot_card;
  for (const bool flight : {true, false}) {
    canvas.reset(COLUMN_W, COLUMN_H, VR_PANEL_SCALE);
    column(canvas, {0, 0, COLUMN_W, COLUMN_H}, key.pad, flight);
    set(flight ? VR_FLIGHT : VR_SYSTEMS, canvas);
  }
  canvas.reset(BRIEF_W, BRIEF_H, VR_PANEL_SCALE);
  brief(canvas, {0, 0, BRIEF_W, BRIEF_H}, key.pad);
  set(VR_BRIEF, canvas);
}

void Frontend::draw_vr_menu(const vr::EyeView& eye) {
  // In front of the hybrid cockpit's panel too: nearer and smaller, so that it looks
  // the same size.
  const bool hybrid = !vr_3d_cockpit_ && vr_cockpit_distance_ > 0.f;
  const double k = hybrid ? std::min(1.0, 0.9 * double(vr_cockpit_distance_) / VR_MENU_DISTANCE) : 1.0;
  const double unit = VR_UNIT * k, distance = VR_MENU_DISTANCE * k;
  auto panel = [&](int slot, double yaw, double pitch, double w, double h) {
    gl_->vr_panel_eye(slot, eye, vr_head_.head_from_seat, vr::facing_quad(yaw, pitch, distance, w * unit, h * unit));
  };
  panel(VR_BRIEF, 0, VR_BRIEF_PITCH, pilot_card::BRIEF_W, pilot_card::BRIEF_H);
  panel(VR_FLIGHT, -VR_COLUMN_YAW, VR_MENU_PITCH, pilot_card::COLUMN_W, pilot_card::COLUMN_H);
  panel(VR_SYSTEMS, VR_COLUMN_YAW, VR_MENU_PITCH, pilot_card::COLUMN_W, pilot_card::COLUMN_H);
  panel(VR_MENU, 0, VR_MENU_PITCH, Menu::W, Menu::H);
}

bool Frontend::upload(SDL_Texture*& texture, const ui::Canvas& canvas) {
  if (texture && (texture->w != canvas.w() || texture->h != canvas.h())) {
    SDL_DestroyTexture(texture);
    texture = nullptr;
  }
  if (!texture) {
    texture = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, canvas.w(), canvas.h());
    if (!texture) return sdl_error("SDL_CreateTexture");
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
  }
  SDL_UpdateTexture(texture, nullptr, canvas.pixels().data(), canvas.w() * 4);
  return true;
}

bool Frontend::present(double later) {
  if (vr_on_ && gl_) {
    bool rendered = false;
    const bool moving = draw_vr(later, rendered);
    if (rendered) {
      gl_->end();
      return moving;
    }
  }
  if (gl_) {
    const bool moving = draw_gl(later);
    gl_->end();
    return moving;
  }
  const bool menu = menu_.open();
  const pilot_card::Frame frame = picture_frame();
  SDL_SetRenderLogicalPresentation(ren_, frame.w, frame.h, SDL_LOGICAL_PRESENTATION_LETTERBOX);
  SDL_UpdateTexture(tex_, nullptr, m_.framebuffer().data(), FB_W * 4);
  SDL_SetTextureScaleMode(tex_, settings_.filter ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
  SDL_SetRenderDrawColor(ren_, 0, 0, 0, 255);
  SDL_RenderClear(ren_);
  SDL_Texture* native = update_native();
  const SDL_FRect game{float(frame.game.x), float(frame.game.y), float(frame.game.w), float(frame.game.h)};
  SDL_RenderTexture(ren_, native ? native : tex_, nullptr, menu ? &game : nullptr);
  if (menu) {
    if (draw_help(frame) || !help_tex_) upload(help_tex_, help_);
    if (help_tex_) SDL_RenderTexture(ren_, help_tex_, nullptr, nullptr);
    const SDL_FRect at = menu_on(frame.game);
    if (upload(menu_tex_, menu_.draw(help_.scale() * at.h / float(Menu::H)))) SDL_RenderTexture(ren_, menu_tex_, nullptr, &at);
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
    if (!vr_.paced()) {
      const Uint64 until = more ? std::min(next_frame_, begin + shortest) : next_frame_;
      if (now < until) SDL_DelayPrecise(until - now);
      now = SDL_GetTicksNS();
    }
    more = more && now < next_frame_;
  }
}

// ---- menu ----------------------------------------------------------------

void Frontend::apply_settings() {
  m_.set_cpu_speed(settings_.cpu_speed);
  native_->configure({settings_.native != 0 || vr_on_, settings_.smooth != 0, settings_.distance, settings_.specks != 0,
                      settings_.haze != 0});
  if (auto* pc = dynamic_cast<pc::Machine*>(&m_)) {
    pc->set_new_effects(settings_.effects != 0);
    const auto part = [](int percent) { return float(percent) / 100; };
    pc->set_volumes(part(settings_.music_volume), part(settings_.speaker_volume));
    pc->effects().set_volumes({part(settings_.engine_volume), part(settings_.wind_volume), part(settings_.weapon_volume), part(settings_.cockpit_volume)});
  }
  if (audio_) SDL_SetAudioStreamGain(audio_, float(settings_.volume) / 100);
}

// Files of the user replace the new sound effects of the DOS version.
void Frontend::load_sounds() {
  auto* pc = dynamic_cast<pc::Machine*>(&m_);
  const fs::path dir = store_.sounds_dir();
  std::error_code ec;
  if (!pc || dir.empty() || !fs::is_directory(dir, ec)) return;
  for (int i = 1; i < pc::Effects::COUNT; ++i) {
    const fs::path path = dir / (std::string(pc::Effects::name(i)) + ".wav");
    if (!fs::exists(path, ec)) continue;
    const SDL_AudioSpec want{SDL_AUDIO_F32, 1, AUDIO_RATE};
    SDL_AudioSpec spec{};
    Uint8 *file = nullptr, *data = nullptr;
    Uint32 size = 0;
    int bytes = 0;
    if (SDL_LoadWAV(path.string().c_str(), &spec, &file, &size) &&
        SDL_ConvertAudioSamples(&spec, file, int(size), &want, &data, &bytes)) {
      std::vector<float> samples(size_t(bytes) / sizeof(float));
      std::memcpy(samples.data(), data, samples.size() * sizeof(float));
      pc->effects().replace(i, std::move(samples));
    } else {
      fprintf(stderr, "f29rx: %s: %s\n", path.string().c_str(), SDL_GetError());
    }
    SDL_free(data);
    SDL_free(file);
  }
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
    settings_changed();
  };
  return item;
}

MenuItem Frontend::percent(const char* text, int& value) {
  return {
      .text = text,
      .value = [&value] { return value ? std::to_string(value) + "%" : std::string("off"); },
      .change = [this, &value](int step) {
        value = std::clamp((value / 5 + step) * 5, 0, 100);
        settings_changed();
      },
  };
}

void Frontend::settings_changed() {
  apply_settings();
  if (settings_path_.empty()) return;
  if (!settings_.save(settings_path_)) menu_.message = "Cannot write " + settings_path_.string();
  else persist_files();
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
  menu_.push(main_page());
}

MenuPage Frontend::main_page() {
  MenuPage page{"F29RX", {}};
  page.items.push_back({.text = "Continue", .select = [this] { menu_.close(); }});
  page.items.push_back({.text = "Save...", .select = [this] { open_slots(true); }});
  page.items.push_back({.text = "Load...", .select = [this] { open_slots(false); }});
  page.items.push_back({.text = "Sound...", .select = [this] { menu_.push(sound_page()); }});
  page.items.push_back({.text = "Controls", .select = [this] { open_controls(); }});
  page.items.push_back(choice("Processor", settings_.cpu_speed, {{1, m_.platform() == Platform::Pc ? "386" : "Amiga 500"}, {2, "2x, faster game"}, {4, "4x, faster game"}}));
  // For a choice that others below it depend on: they come and go.
  auto add_parent = [this, &page](MenuItem item) {
    item.change = [this, change = item.change, at = int(page.items.size())](int step) {
      change(step);
      const std::string message = menu_.message;
      MenuPage again = main_page();
      again.at = at;
      menu_.replace(std::move(again));
      menu_.message = message;
    };
    page.items.push_back(std::move(item));
  };
  if (!vr_on_) add_parent(choice("3D scenes", settings_.native, {{0, "original"}, {1, "high resolution"}}));
  if (settings_.native || vr_on_) {
    page.items.push_back(choice("  Motion", settings_.smooth, {{0, "original steps"}, {1, "smooth"}}));
    page.items.push_back(choice("  View distance", settings_.distance, {{1, "original"}, {2, "2x"}, {4, "4x"}, {8, "8x"}}));
    page.items.push_back(choice("  Ground specks", settings_.specks, {{0, "off"}, {1, "on"}}));
    page.items.push_back(choice("  Aerial perspective", settings_.haze, {{0, "off"}, {1, "on"}}));
    if (gl_ && !vr_on_) {
      add_parent(choice("  Cockpit", settings_.cockpit, {{0, "original"}, {1, "3D"}}));
      if (settings_.cockpit)
        page.items.push_back(choice("  Field of view", settings_.fov, {{60, "60 degrees"}, {70, "70 degrees"}, {80, "80 degrees"}, {90, "90 degrees"}, {100, "100 degrees"}, {110, "110 degrees"}, {120, "120 degrees"}}));
      if (settings_.cockpit)
        page.items.push_back(choice("  G-forces and shaking", settings_.motion, {{0, "off"}, {1, "normal"}, {2, "strong"}}));
    }
  }
  if (vr_on_) {
    page.items.push_back({
        .text = "VR cockpit",
        .value = [this] { return std::string(vr_3d_cockpit_ ? "3D" : "hybrid"); },
        .change = [this](int) { vr_3d_cockpit_ = !vr_3d_cockpit_; },
    });
    page.items.push_back({
        .text = "  Hybrid panel",
        .value = [this] {
          if (vr_cockpit_distance_ <= 0.f) return std::string("at infinity");
          char b[32];
          std::snprintf(b, sizeof b, "%.1f m ahead", double(vr_cockpit_distance_));
          return std::string(b);
        },
        .change = [this](int step) {
          constexpr int n = int(std::size(VR_COCKPIT_DISTANCES));
          int i = 0;
          while (i < n - 1 && VR_COCKPIT_DISTANCES[i] != vr_cockpit_distance_) ++i;
          vr_cockpit_distance_ = VR_COCKPIT_DISTANCES[(i + step + n) % n];
        },
    });
    page.items.push_back(choice("  G-forces and shaking", settings_.vr_motion, {{0, "off"}, {1, "gentle"}, {2, "normal"}}));
    page.items.push_back({
        .text = "VR eye distance",
        .value = [this] {
          auto mm = [](float m) { return std::to_string(int(std::lround(m * 1000.f))) + " mm"; };
          const float d = vr_.eye_distance();
          if (d < 0) return "headset (" + mm(vr_.headset_eye_distance()) + ")";
          return d == 0 ? std::string("mono") : mm(d);
        },
        .change = [this](int step) {
          constexpr int n = int(std::size(VR_EYE_CHOICES));
          int i = 0;
          while (i < n - 1 && VR_EYE_CHOICES[i] != vr_.eye_distance()) ++i;
          vr_.set_eye_distance(VR_EYE_CHOICES[(i + step + n) % n]);
        },
    });
    page.items.push_back({.text = "Recentre VR view", .select = [this] { vr_.recentre(); menu_.close(); }});
  }
  page.items.push_back(choice("Pixels", settings_.filter, {{0, "sharp"}, {1, "smoothed"}}));
  if (win_) page.items.push_back({.text = "Full screen on / off", .select = [this] { toggle_fullscreen(); }});
  page.items.push_back({.text = "Quit", .select = [this] { quit_ = true; }});
  return page;
}

MenuPage Frontend::sound_page() {
  MenuPage page{"SOUND", {}};
  page.items.push_back(percent("Volume", settings_.volume));
  if (m_.platform() != Platform::Pc) return page;
  page.items.push_back(percent("Music", settings_.music_volume));
  MenuItem effects = choice("Sound effects", settings_.effects, {{0, "original"}, {1, "new"}});
  effects.change = [this, change = effects.change, at = int(page.items.size())](int step) {
    change(step);
    const std::string message = menu_.message;
    MenuPage again = sound_page();  // the items below are others now
    again.at = at;
    menu_.replace(std::move(again));
    menu_.message = message;
  };
  page.items.push_back(std::move(effects));
  if (settings_.effects) {
    page.items.push_back(percent("  Engine", settings_.engine_volume));
    page.items.push_back(percent("  Wind", settings_.wind_volume));
    page.items.push_back(percent("  Weapons and explosions", settings_.weapon_volume));
    page.items.push_back(percent("  Cockpit and warnings", settings_.cockpit_volume));
  } else {
    page.items.push_back(percent("  PC speaker", settings_.speaker_volume));
  }
  return page;
}

void Frontend::open_controls() {
  MenuPage page{"CONTROLS", {}};
  auto line = [&page](const char* text, std::function<std::string()> value) {
    page.items.push_back({.text = text, .value = std::move(value)});
  };
  auto plain = [&line](const char* text, const char* value) { line(text, [value] { return std::string(value); }); };
  auto face = [this](SDL_GamepadButton b) { return std::string(face_name(pad_, b)); };
  auto shoulder = [this](bool right) { return std::string(shoulder_name(pad_, right, false)); };
  const bool dos = m_.platform() == Platform::Pc;
  plain("Fly", "left stick, arrows");
  plain("Throttle", "right stick, - and =");
  line("Fire", [face, this] { return face(SDL_GAMEPAD_BUTTON_SOUTH) + ", " + shoulder_name(pad_, true, true) + ", Space"; });
  line("Next weapon", [face] { return face(SDL_GAMEPAD_BUTTON_EAST) + ", Return"; });
  line("Lock target", [face] { return face(SDL_GAMEPAD_BUTTON_WEST) + ", T"; });
  line("Drop the lock", [face, dos] { return face(SDL_GAMEPAD_BUTTON_NORTH) + (dos ? ", Backspace" : ", X"); });
  plain("Brakes", "D-pad up, B");
  plain("Flaps", "D-pad left, F");
  plain("Landing gear", "D-pad down, G");
  plain(dos ? "Autopilot" : "Level the wings", dos ? "D-pad right, A" : "D-pad right, Home");
  line("Flare", [shoulder, dos] { return shoulder(false) + (dos ? ", V" : ", keypad ."); });
  line("Chaff", [shoulder, dos] { return shoulder(true) + "+" + shoulder(false) + (dos ? ", C" : ", keypad 0"); });
  line("Displays 1, 2, 3", [shoulder] { return shoulder(true) + " + left, up, right"; });
  line("Stealth", [shoulder] { return shoulder(true) + " + down, S"; });
  line("Afterburner", [face, shoulder, dos] { return shoulder(true) + "+" + face(SDL_GAMEPAD_BUTTON_SOUTH) + (dos ? ", Z" : ", 8"); });
  line("Radar range", [face, shoulder] { return shoulder(true) + "+" + face(SDL_GAMEPAD_BUTTON_EAST) + ", R"; });
  line("Cockpit view", [face, shoulder] { return shoulder(true) + "+" + face(SDL_GAMEPAD_BUTTON_WEST) + " cycles F1-F4"; });
  line("HUD", [face, shoulder] { return shoulder(true) + "+" + face(SDL_GAMEPAD_BUTTON_NORTH) + ", H"; });
  plain("Outside views", dos ? "F5 to F9" : "F5, F6, F9, F10, 4");
  if (dos) plain("Look up, missile", "F11, F12, F10");
  else plain("Ahead, look up, missile", "6, 7, 5");
  if (prompts().look) plain("Look around (hold)", "right mouse, left trigger");
  plain("Pause", "Back, P");
  line("Eject (twice)", [shoulder] { return shoulder(true) + "+Back, Escape"; });
  plain("End on the runway", dos ? "Escape" : "Q");
  if (dos) plain("Displays, sound, detail", "M, Q, D");
  else plain("Joystick, mouse, keys", "J, M, K");
  if (vr_on_) plain("Recentre VR view", "Ctrl+R");
  plain("New or original 3D scenes", "Alt+G");
  plain("This menu", dos ? "Start, Ctrl+F12" : "Start, F12");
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
  if (empty) menu_.message = "There are no savestates of this version";
}

MenuPage Frontend::make_slots(bool saving) {
  struct Found { SavedState state; std::time_t time; int number; };
  std::vector<Found> found;
  for (const fs::path& path : store_.state_files()) {
    std::ifstream in(path, std::ios::binary);
    StateHeader header;
    const StateHeaderKind kind = read_state_header(in, header);
    if (!lists_state(kind, header, store_.checksum())) continue;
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
  persist_files();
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
  persist_files();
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
  persist_files();
  MenuPage page = make_slots(saving);
  if (!page.items.empty()) page.at = std::min(index, int(page.items.size()) - 1);
  const bool empty = page.items.empty();
  menu_.replace(std::move(page));
  menu_.message = empty ? "There are no savestates of this version" : "Deleted";
}

std::string Frontend::load_state(const fs::path& path) {
  const std::string error = read_state(path, m_, store_.checksum());
  if (error.empty()) {
    input_.forget();
    native_->forget();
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
  SDL_SetWindowTitle(win_, on ? (std::string(TITLE) + (m_.platform() == Platform::Pc ? "  [Ctrl+F12: menu, releases the mouse]" : "  [F12: menu, releases the mouse]")).c_str() : TITLE);
  mouse_[0] = mouse_[1] = 0;
  if (!on) { m_.mouse_button(0, false); m_.mouse_button(1, false); }
}

void Frontend::release_all() {
  input_.release_all();
  look_mouse_ = look_pad_ = false;
  set_grab(false);
}

void Frontend::poll_events() {
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    switch (e.type) {
      case SDL_EVENT_QUIT: quit_ = true; break;
      case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: key_event(e.key); break;
      case SDL_EVENT_WINDOW_FOCUS_LOST: release_all(); break;
      case SDL_EVENT_MOUSE_MOTION: if (grab_ || look_mouse_) move_mouse(e.motion.xrel, e.motion.yrel); break;
      case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: mouse_event(e.button); break;
      default: pad_event(e); break;
    }
  }
  if (pad_) poll_pad();
}

void Frontend::key_event(const SDL_KeyboardEvent& e) {
  const SDL_Scancode sc = e.scancode;
  const bool alt = e.mod & SDL_KMOD_ALT;
  const bool ctrl = e.mod & SDL_KMOD_CTRL;
  if (vr_on_ && sc == SDL_SCANCODE_R && (ctrl || vr_recentre_held_)) {
    if (e.down && !e.repeat) {
      vr_recentre_held_ = true;
      vr_.recentre();
    }
    if (!e.down) vr_recentre_held_ = false;
    return;
  }
  if (Menu::Key k; menu_.open() && e.down && !alt && menu_key(sc, k)) { menu_command(k); return; }
  if (e.repeat) {
    // Held arrows go on in the menu, as with a gamepad.
    Menu::Key k;
    if (e.down && menu_.open() && !alt && !ctrl && menu_key(sc, k) && k <= Menu::Key::Right) menu_command(k);
    return;
  }
  if (e.down && alt && e.key == SDLK_G && !vr_on_) {
    settings_.native = !settings_.native;
    apply_settings();
    if (!settings_.save(settings_path_)) menu_.message = "Cannot write " + settings_path_.string();
    return;
  }
  // The DOS version has views on F11 and F12.
  const bool dos = m_.platform() == Platform::Pc;
  if (e.down && ((sc == SDL_SCANCODE_F11 && !dos) || (sc == SDL_SCANCODE_RETURN && alt))) toggle_fullscreen();
  else if (sc == SDL_SCANCODE_F12 && (!dos || ctrl || menu_.open())) { if (e.down) toggle_menu(); }
  else if (!menu_.open()) input_.key(sc, e.down);
}

void Frontend::mouse_event(const SDL_MouseButtonEvent& e) {
  if (menu_.open()) return;
  // The game itself uses the right button only where there is no cockpit.
  if (e.button == SDL_BUTTON_RIGHT && (e.down ? cockpit_on() : look_mouse_)) { look_mouse_ = e.down; return; }
  if (!grab_) { if (e.down && e.button == SDL_BUTTON_LEFT) set_grab(true); return; }
  if (e.button == SDL_BUTTON_LEFT) m_.mouse_button(0, e.down);
  if (e.button == SDL_BUTTON_RIGHT) m_.mouse_button(1, e.down);
}

bool Frontend::update_look() {
  const Uint64 now = SDL_GetTicksNS();
  const float seconds = std::min(float(double(now - look_at_) * 1e-9), 0.1f);
  look_at_ = now;
  if (!cockpit_shown_) look_mouse_ = look_pad_ = false;
  if (!look_mouse_ && !look_fixed_) {
    const float follow = 1 - std::exp(-10 * seconds);
    for (int i = 0; i < 2; ++i) {
      const float to = look_pad_ ? look_stick_[i] : 0;
      look_[i] += (to - look_[i]) * follow;
      if (std::abs(look_[i] - to) < 0.02f) look_[i] = to;
    }
  }
  look_[0] = std::clamp(look_[0], -160.f, 160.f);
  look_[1] = std::clamp(look_[1], -75.f, 85.f);
  return cockpit_shown_ && (look_mouse_ || look_pad_ || look_[0] != 0 || look_[1] != 0);
}

// Window coordinates to mouse counts, keeping the fraction.
void Frontend::move_mouse(float dx, float dy) {
  if (look_mouse_) {
    look_[0] += dx * 0.2f;
    look_[1] -= dy * 0.2f;
    return;
  }
  int w = 1, h = 1;
  SDL_GetWindowSize(win_, &w, &h);
  const double f = COUNTS_PER_PIXEL * 320.0 / std::max(1, std::min(w, h * VIEW_W / view_h_));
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
      if (pad_) break;
      pad_ = SDL_OpenGamepad(e.gdevice.which);
      report_gamepad(pad_);
      break;
    case SDL_EVENT_GAMEPAD_REMOVED: {
      if (!pad_ || e.gdevice.which != SDL_GetGamepadID(pad_)) break;
      input_.release_buttons();
      look_pad_ = false;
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
    const int rx = axis(SDL_GAMEPAD_AXIS_RIGHTX);
    int ry = axis(SDL_GAMEPAD_AXIS_RIGHTY);
    look_pad_ = cockpit_on() && axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > (look_pad_ ? 8000 : 14000);
    if (look_pad_) {  // the right stick is the head, not the throttle
      auto angle = [](int v, float most) { return std::abs(v) < 6000 ? 0.f : float(v) / 32768 * most; };
      look_stick_[0] = angle(rx, 150);
      look_stick_[1] = angle(-ry, 70);
      ry = 0;
    }
    input_.axes(x, y, rx, ry,
                axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER), axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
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
    fprintf(stderr, "f29rx: bad script event: %s %s\n", e.cmd.c_str(), e.args.empty() ? "" : e.args[0].c_str());
    quit_ = true;
  }
}

bool Frontend::script_event(const ScriptEvent& e) {
  auto arg = [&e](size_t i) { return i < e.args.size() ? e.args[i] : std::string(); };
  auto num = [&arg](size_t i) { return std::atoi(arg(i).c_str()); };
  auto written = [&arg](bool ok) {
    if (!ok) fprintf(stderr, "f29rx: cannot write %s\n", arg(0).c_str());
    return ok;
  };
  if (e.cmd == "key") {
    std::string name = arg(0);
    std::replace(name.begin(), name.end(), '_', ' ');
    const SDL_Scancode sc = SDL_GetScancodeFromName(name.c_str());
    if (key_code(m_.platform(), sc) < 0) return false;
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
    if (e.args.size() >= 6) input_.axes(num(0), num(1), num(2), num(3), num(4), num(5));
    else input_.axes(num(0), num(1), 0, 0, num(2), num(3));
  } else if (e.cmd == "mouse") {
    m_.mouse_move(num(0), num(1));
  } else if (e.cmd == "lmb" || e.cmd == "rmb") {
    m_.mouse_button(e.cmd == "rmb", num(0) != 0);
  } else if (e.cmd == "shot") {
    return written(write_ppm(arg(0), m_.framebuffer(), FB_W, FB_H, 2));
  } else if (e.cmd == "view") {
    if (vr_on_ && gl_) {
      bool rendered = false;
      draw_vr(0, rendered);
      int w = 0, h = 0;
      const std::vector<uint32_t> pixels = gl_->read_window(w, h);
      return rendered && written(write_ppm(arg(0), pixels, w, h, 1));
    }
    if (gl_) {  // what the window shows, with the menu
      draw_gl(0);
      int w = 0, h = 0;
      const std::vector<uint32_t> pixels = gl_->read(w, h);
      return written(write_ppm(arg(0), pixels, w, h, 1));
    }
    const std::vector<uint32_t>* pixels = native_->update() ? native_->picture(CPU_SCALE) : nullptr;
    if (!pixels) fprintf(stderr, "f29rx: no native scene\n");
    return pixels && written(write_ppm(arg(0), *pixels, 320 * CPU_SCALE, FB_H * CPU_SCALE, 1));
  } else if (e.cmd == "save" || e.cmd == "load") {
    const std::string error = e.cmd == "save" ? write_state(arg(0), m_, store_.checksum()) : load_state(arg(0));
    if (!error.empty()) fprintf(stderr, "f29rx: %s\n", error.c_str());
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
  } else if (e.cmd == "look") {
    look_[0] = float(num(0));
    look_[1] = float(num(1));
    look_fixed_ = true;
  } else if (e.cmd == "ram") {
    std::ofstream out(arg(0), std::ios::binary);
    out.write(reinterpret_cast<const char*>(m_.memory()), std::streamsize(m_.memory_size()));
    return written(bool(out.flush()));
  } else if (e.cmd == "profile") {
    auto* amiga = dynamic_cast<amiga::Machine*>(&m_);
    if (!amiga) return false;
    if (!amiga->profile) {
      amiga->profile = std::make_unique<amiga::Machine::Profile>();
      amiga->profile->count.resize(amiga->ram_size / 2);
    } else {
      const bool ok = amiga->write_profile(arg(0));
      amiga->profile.reset();
      return written(ok);
    }
  } else if (e.cmd == "quit") {
    quit_ = true;
  } else {
    return false;
  }
  return true;
}
