// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "error_window.hpp"
#include "app_icon.h"

#include "error_page.hpp"

#include <SDL3/SDL.h>

#include <cstdio>

namespace {

void draw(SDL_Renderer* ren, ui::Canvas& canvas, const std::string& message) {
  int w = 0, h = 0;
  if (!SDL_GetCurrentRenderOutputSize(ren, &w, &h) || w <= 0 || h <= 0) return;
  error_page::draw(canvas, w, h, "F29RX CANNOT START", message, "Esc, Return or a gamepad button: quit");
  SDL_RenderClear(ren);
  if (SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, canvas.w(), canvas.h())) {
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
    SDL_UpdateTexture(tex, nullptr, canvas.pixels().data(), canvas.w() * 4);
    const SDL_FRect at{0, 0, float(canvas.w()), float(canvas.h())};
    SDL_RenderTexture(ren, tex, nullptr, &at);
    SDL_DestroyTexture(tex);
  }
  SDL_RenderPresent(ren);
}

bool closes(const SDL_Event& e) {
  switch (e.type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: return true;
    case SDL_EVENT_KEY_DOWN:
      return !e.key.repeat && (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER);
    default: return false;
  }
}

}  // namespace

void show_error_window(const std::string& message, int width, int height, bool fullscreen) {
  SDL_SetAppMetadata("f29rx", F29_VERSION, "f29rx");
  SDL_Window* win = nullptr;
  SDL_Renderer* ren = nullptr;
  const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
  if (!SDL_Init(SDL_INIT_VIDEO) || !SDL_CreateWindowAndRenderer("f29rx", width, height, flags, &win, &ren)) {
    fprintf(stderr, "f29rx: cannot show the error in a window: %s\n", SDL_GetError());
    SDL_Quit();
    return;
  }
  app_icon_set(win);
  SDL_InitSubSystem(SDL_INIT_GAMEPAD);  // works without
  ui::Canvas canvas;
  draw(ren, canvas, message);
  SDL_Event e;
  while (SDL_WaitEvent(&e) && !closes(e)) {
    if (e.type == SDL_EVENT_GAMEPAD_ADDED) SDL_OpenGamepad(e.gdevice.which);  // SDL_Quit closes it
    else if (e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST) draw(ren, canvas, message);
  }
  SDL_DestroyRenderer(ren);
  SDL_DestroyWindow(win);
  SDL_Quit();
}
