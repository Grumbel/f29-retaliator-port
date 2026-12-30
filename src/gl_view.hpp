// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Draws the picture of the game, native 3D scenes, the menu, and VR eye views
// (stereo scene, 3D cockpit, live instrument panel, airframe, collimated HUD)
// with OpenGL 3.3 Core.
#pragma once

#include "native_view.hpp"
#include "vr_airframe.hpp"
#include "vr_cockpit.hpp"
#include "vr_math.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

class GlView {
public:
  // Null if there is no OpenGL 3.3. The window needs SDL_WINDOW_OPENGL.
  static std::unique_ptr<GlView> create(SDL_Window* window);
  static void set_attributes();  // before the window is created
  ~GlView();

  // The picture is letterboxed into the window. `content` is the part of that
  // picture the game uses, in picture pixels; a negative width uses all of it.
  // The rest is margin (the pilot card). Game drawing uses the content.
  void begin(int shape_w, int shape_h, SDL_FRect content = {-1.f, -1.f, -1.f, -1.f});
  // XRGB or, if `blend`, premultiplied ARGB. The place is in parts of the game.
  void image(const uint32_t* pixels, int w, int h, bool linear, bool blend, SDL_FRect at = {0, 0, 1, 1});
  // Premultiplied ARGB across the whole picture, including the margin around the
  // game. Null pixels: the same as the last time.
  void cover(const uint32_t* pixels, int w, int h);
  void scene(const NativeView& view);
  // The size of the game's part of the window, in pixels, after begin().
  int area_w() const { return area_.w; }
  int area_h() const { return area_.h; }
  // Instead of scene() and the picture over it: the 3D cockpit as eye 0 of `head`
  // sees it, which is as large as the game's part of the window.
  void cockpit(const NativeView& view, const vr::HeadView& head);
  // XRGB pixels of the picture, as displayed (canvas or whole window).
  std::vector<uint32_t> read(int& w, int& h) const;
  std::vector<uint32_t> read_window(int& w, int& h) const;
  void set_vsync(bool on);
  void end();

  // ---- VR eye rendering (into the currently bound eye framebuffer) ----
  void vr_begin_eye(int w, int h);
  void vr_scene_eye(const NativeView& view, const vr::HeadView& head, int eye_index);
  // Uploads a 2D image into a VR texture slot: opaque, with alpha, or for vr_panel_eye()
  // with alpha that is already multiplied.
  enum class Alpha { None, Straight, Panel };
  void vr_set_image(int slot, const uint32_t* argb, int w, int h, Alpha alpha);
  // Draws a VR texture slot as a 320x200 screen aligned to `vp` at infinity (distance <= 0)
  // or on a plane `distance` metres ahead of the seat.
  void vr_screen_eye(int slot, const vr::EyeView& eye, const std::array<float, 9>& head_from_seat,
                     const did::Viewport& vp, float size, bool blend, float distance = 0.f);
  // Draws a slot on a rectangle in the cockpit, over everything else.
  void vr_panel_eye(int slot, const vr::EyeView& eye, const std::array<float, 9>& head_from_seat, const vr::Quad& at);
  // Draws the exterior airframe shell, cockpit tub / 3D panel, animated controls, and live
  // instrument faces (sampling `slot` when `modelled` is true).
  void vr_cockpit_eye(int slot, const vr::EyeView& eye, const std::array<float, 9>& head_from_seat,
                      const NativeView& view, float distance, bool modelled);

  struct SceneVertex;

private:
  struct Functions;
  struct Rect { int x, y, w, h; };
  struct VrTex { unsigned id = 0; int w = 0, h = 0; };

  explicit GlView(SDL_Window* window);
  bool init();
  void resize_scene(int w, int h);
  void paint(const std::vector<SceneVertex>& shapes, const std::vector<SceneVertex>& on_land,
             const std::vector<SceneVertex>& on_water);
  void upload(VrTex& to, const uint32_t* pixels, int w, int h, bool linear);
  void quad(unsigned texture, bool blend, SDL_FRect at, Rect view);
  void vr_draw_image_tris(int slot, const std::vector<float>& verts, const float* clip, float sx, float sy,
                          bool blend, float near_z = 0.f);

  SDL_Window* window_;
  SDL_GLContext context_ = nullptr;
  std::unique_ptr<Functions> gl_;
  unsigned image_program_ = 0, scene_program_ = 0;
  unsigned vr_image_program_ = 0, cockpit_program_ = 0;
  unsigned vao_ = 0, scene_vao_ = 0, vertices_ = 0;
  unsigned vr_image_vao_ = 0, vr_image_vbo_ = 0;
  unsigned cockpit_vao_ = 0, interior_vbo_ = 0, controls_vbo_ = 0, airframe_vbo_ = 0;
  int interior_count_ = 0, controls_count_ = 0, airframe_count_ = 0;
  bool interior_modelled_ = false, interior_dos_ = false;
  std::array<float, 3> hybrid_dims_{};
  did::Controls cached_controls_{};
  uint32_t cached_airframe_model_ = 0;
  int cached_plane_type_ = -1;
  uint16_t cached_airframe_flags_ = 0;
  bool airframe_modelled_ = false;
  std::array<uint32_t, did::FILLS> cached_airframe_colours_{};
  std::vector<vr::F29Panel::Vertex> instruments_;
  std::vector<float> glass_verts_;
  std::vector<uint8_t> vr_upload_;
  std::vector<uint8_t> upload_buf_;
  std::array<VrTex, 6> vr_tex_{};
  VrTex texture_, cover_;
  // The scene has a multisampled buffer that is resolved to a texture.
  unsigned samples_fbo_ = 0, samples_ = 0, depth_ = 0, scene_fbo_ = 0, scene_texture_ = 0;
  int scene_w_ = 0, scene_h_ = 0;
  Rect canvas_{};  // the whole picture, in window pixels (origin at the bottom)
  Rect area_{};    // the game, inside the picture
};
