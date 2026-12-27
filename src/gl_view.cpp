// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "gl_view.hpp"

#include <SDL3/SDL_opengl.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <type_traits>
#include <utility>

namespace {

constexpr int SAMPLES = 8;

constexpr const char* IMAGE_VERTEX = R"(#version 330 core
uniform vec4 at;
out vec2 uv;
void main() {
  vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  uv = p;
  p = at.xy + p * at.zw;
  gl_Position = vec4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
})";
constexpr const char* IMAGE_FRAGMENT = R"(#version 330 core
uniform sampler2D image;
uniform float opaque;
in vec2 uv;
out vec4 colour;
void main() {
  colour = texture(image, uv);
  colour.a = max(colour.a, opaque);  // or the desktop would shine through
})";
constexpr const char* SCENE_VERTEX = R"(#version 330 core
uniform vec2 size;
layout(location = 0) in vec2 position;
layout(location = 1) in vec4 rgba;
flat out vec4 fill;
void main() {
  fill = rgba;
  // Upside down, like the images.
  gl_Position = vec4(position / size * 2.0 - 1.0, 0.0, 1.0);
})";
constexpr const char* SCENE_FRAGMENT = R"(#version 330 core
flat in vec4 fill;
out vec4 colour;
void main() { colour = fill; })";

struct SceneVertex {
  float x, y;
  uint32_t argb;
};

// Collects triangles in the order in which they are to be painted.
class Triangles final : public did::Painter {
public:
  Triangles(const did::Viewport& viewport, const std::array<uint32_t, did::FILLS>& colours)
      : Painter(viewport), colours_(colours) {}

  void fill(const std::vector<did::Point>& p, int style) override {
    const uint32_t c = colours_[size_t(style)];
    auto add = [&](const did::Point& q) { vertices.push_back({float(q.x), float(q.y), c}); };
    for (size_t i = 2; i < p.size(); ++i) {
      add(p[0]);
      add(p[i - 1]);
      add(p[i]);
    }
  }

  std::vector<SceneVertex> vertices;

private:
  std::array<uint32_t, did::FILLS> colours_;
};

}  // namespace

#define GL_FUNCTIONS(F) \
  F(PFNGLCREATESHADERPROC, CreateShader) F(PFNGLSHADERSOURCEPROC, ShaderSource) F(PFNGLCOMPILESHADERPROC, CompileShader) \
  F(PFNGLGETSHADERIVPROC, GetShaderiv) F(PFNGLDELETESHADERPROC, DeleteShader) F(PFNGLCREATEPROGRAMPROC, CreateProgram) \
  F(PFNGLATTACHSHADERPROC, AttachShader) F(PFNGLLINKPROGRAMPROC, LinkProgram) F(PFNGLGETPROGRAMIVPROC, GetProgramiv) \
  F(PFNGLUSEPROGRAMPROC, UseProgram) F(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) F(PFNGLUNIFORM4FPROC, Uniform4f) \
  F(PFNGLUNIFORM1FPROC, Uniform1f) F(PFNGLUNIFORM2FPROC, Uniform2f) F(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) F(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) \
  F(PFNGLGENBUFFERSPROC, GenBuffers) F(PFNGLBINDBUFFERPROC, BindBuffer) F(PFNGLBUFFERDATAPROC, BufferData) \
  F(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) F(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) \
  F(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) F(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
  F(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers) F(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer) \
  F(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, RenderbufferStorageMultisample) \
  F(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer) F(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) \
  F(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) F(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer) \
  F(void(APIENTRYP)(GLenum), Enable) F(void(APIENTRYP)(GLenum), Disable) F(void(APIENTRYP)(GLenum, GLenum), BlendFunc) \
  F(void(APIENTRYP)(GLint, GLint, GLsizei, GLsizei), Viewport) F(void(APIENTRYP)(GLbitfield), Clear) \
  F(void(APIENTRYP)(GLfloat, GLfloat, GLfloat, GLfloat), ClearColor) F(void(APIENTRYP)(GLenum, GLint, GLsizei), DrawArrays) \
  F(void(APIENTRYP)(GLsizei, GLuint*), GenTextures) F(void(APIENTRYP)(GLenum, GLuint), BindTexture) \
  F(void(APIENTRYP)(GLenum, GLenum, GLint), TexParameteri) F(void(APIENTRYP)(GLenum, GLint*), GetIntegerv) \
  F(void(APIENTRYP)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*), TexImage2D) \
  F(void(APIENTRYP)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*), TexSubImage2D) \
  F(void(APIENTRYP)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*), ReadPixels) \
  F(GLenum(APIENTRYP)(), GetError)

struct GlView::Functions {
#define DECLARE(type, name) std::decay_t<type> name = nullptr;
  GL_FUNCTIONS(DECLARE)
#undef DECLARE

  bool load() {
#define LOAD(type, name) \
    if (!(name = reinterpret_cast<decltype(name)>(SDL_GL_GetProcAddress("gl" #name)))) return false;
    GL_FUNCTIONS(LOAD)
#undef LOAD
    return true;
  }

  GLuint program(const char* vertex, const char* fragment) {
    const GLuint p = CreateProgram();
    GLint ok = 0;
    for (auto [type, source] : {std::pair(GLenum(GL_VERTEX_SHADER), vertex), std::pair(GLenum(GL_FRAGMENT_SHADER), fragment)}) {
      const GLuint s = CreateShader(type);
      ShaderSource(s, 1, &source, nullptr);
      CompileShader(s);
      GetShaderiv(s, GL_COMPILE_STATUS, &ok);
      if (!ok) return 0;
      AttachShader(p, s);
      DeleteShader(s);
    }
    LinkProgram(p);
    GetProgramiv(p, GL_LINK_STATUS, &ok);
    return ok ? p : 0;
  }
};

void GlView::set_attributes() {
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
}

std::unique_ptr<GlView> GlView::create(SDL_Window* window) {
  std::unique_ptr<GlView> view(new GlView(window));
  if (!view->init()) return nullptr;
  return view;
}

GlView::GlView(SDL_Window* window) : window_(window), gl_(std::make_unique<Functions>()) {}

GlView::~GlView() {
  if (context_) SDL_GL_DestroyContext(context_);  // and everything in it
}

bool GlView::init() {
  context_ = SDL_GL_CreateContext(window_);
  if (!context_ || !gl_->load()) return false;
  SDL_GL_SetSwapInterval(1);
  auto& gl = *gl_;
  image_program_ = gl.program(IMAGE_VERTEX, IMAGE_FRAGMENT);
  scene_program_ = gl.program(SCENE_VERTEX, SCENE_FRAGMENT);
  if (!image_program_ || !scene_program_) return false;
  gl.GenVertexArrays(1, &vao_);
  gl.GenVertexArrays(1, &scene_vao_);
  gl.GenBuffers(1, &vertices_);
  gl.BindVertexArray(scene_vao_);
  gl.BindBuffer(GL_ARRAY_BUFFER, vertices_);
  gl.EnableVertexAttribArray(0);
  gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), nullptr);
  gl.EnableVertexAttribArray(1);
  gl.VertexAttribPointer(1, GL_BGRA, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SceneVertex),
                         reinterpret_cast<const void*>(offsetof(SceneVertex, argb)));
  gl.GenTextures(1, &texture_);
  gl.GenTextures(1, &scene_texture_);
  gl.GenFramebuffers(1, &samples_fbo_);
  gl.GenFramebuffers(1, &scene_fbo_);
  gl.GenRenderbuffers(1, &samples_);
  return gl.GetError() == GL_NO_ERROR;
}

void GlView::begin(int shape_w, int shape_h, SDL_FRect content) {
  auto& gl = *gl_;
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window_, &w, &h);
  const double scale = std::min(double(w) / shape_w, double(h) / shape_h);
  canvas_.w = std::max(1, int(std::lround(shape_w * scale)));
  canvas_.h = std::max(1, int(std::lround(shape_h * scale)));
  canvas_.x = (w - canvas_.w) / 2;
  canvas_.y = (h - canvas_.h) / 2;
  if (content.w < 0) content = {0, 0, float(shape_w), float(shape_h)};
  area_.w = std::max(1, int(std::lround(content.w * scale)));
  area_.h = std::max(1, int(std::lround(content.h * scale)));
  area_.x = canvas_.x + int(std::lround(content.x * scale));
  // Window pixels, origin at the bottom. `content.y` is from the top.
  area_.y = canvas_.y + canvas_.h - int(std::lround((content.y + content.h) * scale));
  if (area_.x < canvas_.x) area_.x = canvas_.x;
  if (area_.y < canvas_.y) area_.y = canvas_.y;
  if (area_.x + area_.w > canvas_.x + canvas_.w) area_.w = canvas_.x + canvas_.w - area_.x;
  if (area_.y + area_.h > canvas_.y + canvas_.h) area_.h = canvas_.y + canvas_.h - area_.y;
  area_.w = std::max(1, area_.w);
  area_.h = std::max(1, area_.h);
  gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
  gl.Viewport(0, 0, w, h);
  gl.ClearColor(0, 0, 0, 1);
  gl.Clear(GL_COLOR_BUFFER_BIT);
}

void GlView::quad(unsigned texture, bool blend, SDL_FRect at, Rect view) {
  auto& gl = *gl_;
  gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
  gl.Viewport(view.x, view.y, view.w, view.h);
  if (blend) gl.Enable(GL_BLEND); else gl.Disable(GL_BLEND);
  gl.BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  gl.UseProgram(image_program_);
  gl.Uniform4f(gl.GetUniformLocation(image_program_, "at"), at.x, at.y, at.w, at.h);
  gl.Uniform1f(gl.GetUniformLocation(image_program_, "opaque"), blend ? 0 : 1);
  gl.BindVertexArray(vao_);
  gl.BindTexture(GL_TEXTURE_2D, texture);
  gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void GlView::upload(const uint32_t* pixels, int w, int h, bool linear) {
  auto& gl = *gl_;
  gl.BindTexture(GL_TEXTURE_2D, texture_);
  if (w != texture_w_ || h != texture_h_) {
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, pixels);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    texture_w_ = w;
    texture_h_ = h;
  } else {
    gl.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, pixels);
  }
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
}

void GlView::image(const uint32_t* pixels, int w, int h, bool linear, bool blend, SDL_FRect at) {
  upload(pixels, w, h, linear);
  quad(texture_, blend, at, area_);
}

void GlView::cover(const uint32_t* pixels, int w, int h, bool linear, bool blend) {
  upload(pixels, w, h, linear);
  quad(texture_, blend, {0, 0, 1, 1}, canvas_);
}

void GlView::resize_scene(int w, int h) {
  if (w == scene_w_ && h == scene_h_) return;
  auto& gl = *gl_;
  scene_w_ = w;
  scene_h_ = h;
  GLint most = 0;
  gl.GetIntegerv(GL_MAX_SAMPLES, &most);
  gl.BindRenderbuffer(GL_RENDERBUFFER, samples_);
  gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, std::min(SAMPLES, int(most)), GL_RGBA8, w, h);
  gl.BindFramebuffer(GL_FRAMEBUFFER, samples_fbo_);
  gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, samples_);
  gl.BindTexture(GL_TEXTURE_2D, scene_texture_);
  gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, nullptr);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gl.BindFramebuffer(GL_FRAMEBUFFER, scene_fbo_);
  gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, scene_texture_, 0);
}

void GlView::scene(const NativeView& view) {
  auto& gl = *gl_;
  const did::Viewport v = view.viewport();
  Triangles triangles(v, view.colours());
  view.draw(triangles);

  // The whole pixels that the scene covers, and its size in their units.
  const double height = area_.h * (v.max_y + 1.0) / amiga::FB_H;
  resize_scene(area_.w, std::max(1, int(std::ceil(height))));
  gl.BindFramebuffer(GL_FRAMEBUFFER, samples_fbo_);
  gl.Viewport(0, 0, scene_w_, scene_h_);
  gl.Enable(GL_BLEND);
  gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  gl.Clear(GL_COLOR_BUFFER_BIT);
  gl.UseProgram(scene_program_);
  gl.Uniform2f(gl.GetUniformLocation(scene_program_, "size"), float(v.max_x + 1), float((v.max_y + 1) * scene_h_ / height));
  gl.BindVertexArray(scene_vao_);
  gl.BindBuffer(GL_ARRAY_BUFFER, vertices_);
  gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(triangles.vertices.size() * sizeof(SceneVertex)), triangles.vertices.data(), GL_STREAM_DRAW);
  gl.DrawArrays(GL_TRIANGLES, 0, GLsizei(triangles.vertices.size()));

  gl.BindFramebuffer(GL_READ_FRAMEBUFFER, samples_fbo_);
  gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, scene_fbo_);
  gl.BlitFramebuffer(0, 0, scene_w_, scene_h_, 0, 0, scene_w_, scene_h_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  quad(scene_texture_, false, {0, 0, 1, float(scene_h_) / float(area_.h)}, area_);
}

std::vector<uint32_t> GlView::read(int& w, int& h) const {
  auto& gl = *gl_;
  w = canvas_.w;
  h = canvas_.h;
  std::vector<uint32_t> pixels(size_t(w) * size_t(h));
  gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
  gl.ReadPixels(canvas_.x, canvas_.y, w, h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, pixels.data());
  for (int y = 0; y < h / 2; ++y)
    std::swap_ranges(pixels.begin() + std::ptrdiff_t(y) * w, pixels.begin() + std::ptrdiff_t(y + 1) * w,
                     pixels.begin() + std::ptrdiff_t(h - 1 - y) * w);
  if (const GLenum error = gl.GetError()) fprintf(stderr, "f29-retaliator: OpenGL error %x\n", error);
  return pixels;
}

void GlView::end() { SDL_GL_SwapWindow(window_); }
