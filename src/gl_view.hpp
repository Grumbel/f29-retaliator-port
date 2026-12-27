// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Draws the picture of the game, native 3D scenes and the menu with OpenGL.
#pragma once

#include "native_view.hpp"

#include <SDL3/SDL.h>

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
  // The same, across the whole picture, including the margin around the game.
  void cover(const uint32_t* pixels, int w, int h, bool linear, bool blend);
  void scene(const NativeView& view);
  // XRGB pixels of the picture, as displayed.
  std::vector<uint32_t> read(int& w, int& h) const;
  void end();

private:
  struct Functions;
  struct Rect { int x, y, w, h; };

  explicit GlView(SDL_Window* window);
  bool init();
  void resize_scene(int w, int h);
  void upload(const uint32_t* pixels, int w, int h, bool linear);
  void quad(unsigned texture, bool blend, SDL_FRect at, Rect view);

  SDL_Window* window_;
  SDL_GLContext context_ = nullptr;
  std::unique_ptr<Functions> gl_;
  unsigned image_program_ = 0, scene_program_ = 0;
  unsigned vao_ = 0, scene_vao_ = 0, vertices_ = 0, texture_ = 0;
  int texture_w_ = 0, texture_h_ = 0;
  // The scene has a multisampled buffer that is resolved to a texture.
  unsigned samples_fbo_ = 0, samples_ = 0, scene_fbo_ = 0, scene_texture_ = 0;
  int scene_w_ = 0, scene_h_ = 0;
  Rect canvas_{};  // the whole picture, in window pixels (origin at the bottom)
  Rect area_{};    // the game, inside the picture
};
