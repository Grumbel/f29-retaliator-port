// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "gl_view.hpp"

#include "did/specks.hpp"

#ifdef F29_GLES
#include <GLES3/gl3.h>
#else
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <type_traits>
#include <utility>

namespace {

constexpr int SAMPLES = 8;

#ifdef F29_GLES
#define F29_GLSL_VERT "#version 300 es\nprecision highp float;\nprecision highp int;\n"
#define F29_GLSL_FRAG "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n"
#else
#define F29_GLSL_VERT "#version 330 core\n"
#define F29_GLSL_FRAG "#version 330 core\n"
#endif

constexpr const char* IMAGE_VERTEX = F29_GLSL_VERT R"(
uniform vec4 at;
out vec2 uv;
void main() {
  vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  uv = p;
  p = at.xy + p * at.zw;
  gl_Position = vec4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
})";
constexpr const char* IMAGE_FRAGMENT = F29_GLSL_FRAG R"(
uniform sampler2D image;
uniform float opaque;
in vec2 uv;
out vec4 colour;
void main() {
  colour = texture(image, uv);
  colour.a = max(colour.a, opaque);  // or the desktop would shine through
})";

constexpr const char* SCENE_VERTEX = F29_GLSL_VERT R"(
uniform vec2 size;
uniform float flip_y;
layout(location = 0) in vec2 position;
layout(location = 1) in vec4 rgba;
layout(location = 2) in float layer;
layout(location = 3) in vec3 world;  // camera space; z == 0 for sky, z < 0 for ground plane
flat out vec4 fill;
flat out float kind;
out vec3 at;
void main() {
  fill = rgba;
  vec2 ndc = position / size * 2.0 - 1.0;
  if (world.z > 0.0) {
    kind = 0.0;
    at = world;
    gl_Position = vec4(ndc.x * world.z, ndc.y * flip_y * world.z, layer * world.z, world.z);
  } else {
    kind = world.z < 0.0 ? 2.0 : 1.0;
    at = vec3(position, 0.0);
    gl_Position = vec4(ndc.x, ndc.y * flip_y, layer, 1.0);
  }
})";
constexpr const char* SCENE_FRAGMENT = F29_GLSL_FRAG R"(
uniform vec4 haze;        // sky rgb, a = 1 when aerial perspective is on
uniform vec4 ground;      // down vector (xyz), altitude * |down|^2 (w)
uniform vec4 proj;        // cx, cy, fx, fy
uniform vec2 haze_range;  // distance, power
flat in vec4 fill;
flat in float kind;
in vec3 at;
out vec4 colour;
void main() {
  colour = fill;
  if (haze.a > 0.0 && kind != 1.0) {
    float dist;
    if (kind > 1.5) {
      vec3 ray = vec3((at.xy - proj.xy) / proj.zw, 1.0);
      float denom = dot(ray, ground.xyz);
      dist = denom > 1e-6 ? ground.w / denom * length(ray) : 1e9;
    } else {
      dist = length(at);
    }
    float amount = dist > 0.0 ? 1.0 - exp(-pow(min(dist / haze_range.x, 10.0), haze_range.y)) : 0.0;
    colour.rgb = mix(colour.rgb, haze.rgb, amount);
  }
})";

constexpr const char* VR_IMAGE_VERTEX = F29_GLSL_VERT R"(
layout(location = 0) in vec3 pos;
layout(location = 1) in vec2 uv;
uniform mat3 clip;
uniform float near_z;
out vec2 v_uv;
void main() {
  v_uv = uv;
  vec3 c = clip * pos;
  gl_Position = vec4(c.xy, near_z > 0.0 ? c.z - 2.0 * near_z : 0.0, c.z);
})";
constexpr const char* VR_IMAGE_FRAGMENT = F29_GLSL_FRAG R"(
uniform sampler2D image;
uniform vec4 tex_info;  // texture size, output pixels per texel
in vec2 v_uv;
out vec4 colour;
void main() {
  // Keep enlarged pixel art crisp: filter only over the last output pixel between texels.
  vec2 p = v_uv * tex_info.xy - 0.5;
  vec2 i = floor(p);
  vec2 f = clamp((p - i - 0.5) * tex_info.zw + 0.5, 0.0, 1.0);
  colour = texture(image, (i + f + 0.5) / tex_info.xy);
})";

constexpr const char* COCKPIT_VERTEX = F29_GLSL_VERT R"(
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_paint;
uniform mat3 u_clip;
uniform mat3 u_m;
uniform vec3 u_off;
uniform float u_near;
out vec3 v_pos;
out vec3 v_paint;
void main() {
  v_pos = a_pos;
  v_paint = a_paint;
  vec3 c = u_clip * (u_m * (a_pos + u_off));
  gl_Position = vec4(c.xy, c.z - 2.0 * u_near, c.z);
})";
constexpr const char* COCKPIT_FRAGMENT = F29_GLSL_FRAG R"(
in vec3 v_pos;
in vec3 v_paint;
uniform vec4 u_light;  // seat-space sun direction, w < 0 for unlit exterior/hybrid
out vec4 colour;
void main() {
  vec3 paint = v_paint;
  if (u_light.w >= 0.0) {
    vec3 sun = u_light.xyz;
    float x = v_pos.x / 0.53;
    float drop = -0.17 - v_pos.y;
    float side = sun.y - abs(x * sun.y + (drop + 0.06) * sun.x / 0.53);
    float facing = 0.28 * sun.y - sun.z - 0.36 * x * sun.x;
    float lit = smoothstep(-0.07, 0.08, side) * smoothstep(0.0, 0.15, sun.y);
    float panel_l = max(facing, 0.0) * smoothstep(-0.01, 0.04, drop * facing - 0.022 * sun.y);
    float direct = lit * mix(panel_l, sun.y, smoothstep(-0.015, 0.01, -drop));
    vec3 light = vec3(0.82, 0.85, 0.91) + vec3(0.55, 0.48, 0.36) * direct;
    paint *= mix(vec3(1.0), light, u_light.w);
    paint *= 1.0 - 0.45 * smoothstep(0.24, 0.62, drop);
  }
  colour = vec4(paint, 1.0);
})";

}  // namespace

constexpr float LAND = -.5f, WATER = .5f;

struct GlView::SceneVertex {
  float x, y;
  float layer;       // LAND, WATER or neither (0), kept in the depth buffer for the specks
  uint32_t abgr;     // R, G, B, A bytes in little-endian memory (GL_RGBA / ES 3.0 compatible)
  float px, py, pz;  // camera-space position; pz == 0 for sky, pz < 0 for ground plane
};

namespace {

// Collects triangles in the order in which they are to be painted.
class Triangles final : public did::Painter {
public:
  Triangles(const did::Viewport& viewport, const std::array<uint32_t, did::FILLS>& colours)
      : Painter(viewport), colours_(colours) {}
  Triangles(const did::Projection& projection, const std::array<uint32_t, did::FILLS>& colours)
      : Painter(projection), colours_(colours) {}

  void fill(const std::vector<did::Point>& p, int style) override {
    const uint32_t c = colours_[size_t(style)];
    const uint32_t abgr = (c & 0xFF00FF00u) | ((c & 0x00FF0000u) >> 16) | ((c & 0x000000FFu) << 16);
    const float layer = !on_ground() ? 0 : did::is_water(c) ? WATER : LAND;
    const Surface surf = surface();
    const auto& pos = positions();
    auto add = [&](size_t i) {
      const did::Point& q = p[i];
      if (surf == Surface::Sky) vertices.push_back({float(q.x), float(q.y), layer, abgr, 0.f, 0.f, 0.f});
      else if (surf == Surface::Ground) vertices.push_back({float(q.x), float(q.y), layer, abgr, 0.f, 0.f, -1.f});
      else {
        const did::Position& w = pos[i];
        vertices.push_back({float(q.x), float(q.y), layer, abgr, float(w.x), float(w.y), float(w.z)});
      }
    };
    for (size_t i = 2; i < p.size(); ++i) {
      add(0);
      add(i - 1);
      add(i);
    }
  }

  void mark(const std::vector<did::Point>& p, double shade) override {
    const auto& pos = positions();
    auto add = [&p, &pos](std::vector<GlView::SceneVertex>& to, double alpha, uint32_t colour, float layer) {
      const uint32_t abgr = uint32_t(std::lround(255 * std::min(1.0, alpha))) << 24 | colour;
      for (const size_t i : {0u, 1u, 2u, 0u, 2u, 3u}) {
        const did::Position& w = pos[i];
        to.push_back({float(p[i].x), float(p[i].y), layer, abgr, float(w.x), float(w.y), float(w.z)});
      }
    };
    // Each is drawn for both. What lies there is only known for each pixel.
    add(on_land, std::abs(shade), shade > 0 ? 0xFFFFFF : 0, LAND / 2);
    add(on_water, did::on_water(shade), 0xFFFFFF, WATER / 2);
  }

  uint32_t sky_colour() const { return colours_[did::SKY]; }
  std::vector<GlView::SceneVertex> vertices, on_land, on_water;

private:
  std::array<uint32_t, did::FILLS> colours_;
};

}  // namespace

#ifdef F29_GLES
#define GL_FUNCTIONS(F) \
  F(decltype(&::glCreateShader), CreateShader) F(decltype(&::glShaderSource), ShaderSource) \
  F(decltype(&::glCompileShader), CompileShader) F(decltype(&::glGetShaderiv), GetShaderiv) \
  F(decltype(&::glGetShaderInfoLog), GetShaderInfoLog) F(decltype(&::glDeleteShader), DeleteShader) \
  F(decltype(&::glCreateProgram), CreateProgram) F(decltype(&::glAttachShader), AttachShader) \
  F(decltype(&::glLinkProgram), LinkProgram) F(decltype(&::glGetProgramiv), GetProgramiv) \
  F(decltype(&::glGetProgramInfoLog), GetProgramInfoLog) F(decltype(&::glUseProgram), UseProgram) \
  F(decltype(&::glGetUniformLocation), GetUniformLocation) \
  F(decltype(&::glUniform1i), Uniform1i) F(decltype(&::glUniform1f), Uniform1f) \
  F(decltype(&::glUniform2f), Uniform2f) F(decltype(&::glUniform3f), Uniform3f) \
  F(decltype(&::glUniform4f), Uniform4f) F(decltype(&::glUniformMatrix3fv), UniformMatrix3fv) \
  F(decltype(&::glGenVertexArrays), GenVertexArrays) F(decltype(&::glBindVertexArray), BindVertexArray) \
  F(decltype(&::glGenBuffers), GenBuffers) F(decltype(&::glBindBuffer), BindBuffer) \
  F(decltype(&::glBufferData), BufferData) \
  F(decltype(&::glEnableVertexAttribArray), EnableVertexAttribArray) \
  F(decltype(&::glVertexAttribPointer), VertexAttribPointer) \
  F(decltype(&::glGenFramebuffers), GenFramebuffers) F(decltype(&::glBindFramebuffer), BindFramebuffer) \
  F(decltype(&::glGenRenderbuffers), GenRenderbuffers) F(decltype(&::glBindRenderbuffer), BindRenderbuffer) \
  F(decltype(&::glRenderbufferStorageMultisample), RenderbufferStorageMultisample) \
  F(decltype(&::glFramebufferRenderbuffer), FramebufferRenderbuffer) \
  F(decltype(&::glFramebufferTexture2D), FramebufferTexture2D) \
  F(decltype(&::glCheckFramebufferStatus), CheckFramebufferStatus) \
  F(decltype(&::glBlitFramebuffer), BlitFramebuffer) \
  F(decltype(&::glActiveTexture), ActiveTexture) \
  F(decltype(&::glEnable), Enable) F(decltype(&::glDisable), Disable) F(decltype(&::glBlendFunc), BlendFunc) \
  F(decltype(&::glCullFace), CullFace) F(decltype(&::glPolygonOffset), PolygonOffset) \
  F(decltype(&::glDepthMask), DepthMask) F(decltype(&::glDepthFunc), DepthFunc) \
  F(decltype(&::glViewport), Viewport) F(decltype(&::glClear), Clear) \
  F(decltype(&::glClearColor), ClearColor) F(decltype(&::glDrawArrays), DrawArrays) \
  F(decltype(&::glGenTextures), GenTextures) F(decltype(&::glBindTexture), BindTexture) \
  F(decltype(&::glTexParameteri), TexParameteri) F(decltype(&::glPixelStorei), PixelStorei) \
  F(decltype(&::glGetIntegerv), GetIntegerv) F(decltype(&::glTexImage2D), TexImage2D) \
  F(decltype(&::glTexSubImage2D), TexSubImage2D) F(decltype(&::glReadPixels), ReadPixels) \
  F(decltype(&::glGenerateMipmap), GenerateMipmap) F(decltype(&::glGetError), GetError)
#else
#define GL_FUNCTIONS(F) \
  F(PFNGLCREATESHADERPROC, CreateShader) F(PFNGLSHADERSOURCEPROC, ShaderSource) F(PFNGLCOMPILESHADERPROC, CompileShader) \
  F(PFNGLGETSHADERIVPROC, GetShaderiv) F(PFNGLGETSHADERINFOLOGPROC, GetShaderInfoLog) F(PFNGLDELETESHADERPROC, DeleteShader) \
  F(PFNGLCREATEPROGRAMPROC, CreateProgram) F(PFNGLATTACHSHADERPROC, AttachShader) F(PFNGLLINKPROGRAMPROC, LinkProgram) \
  F(PFNGLGETPROGRAMIVPROC, GetProgramiv) F(PFNGLGETPROGRAMINFOLOGPROC, GetProgramInfoLog) F(PFNGLUSEPROGRAMPROC, UseProgram) \
  F(PFNGLGETUNIFORMLOCATIONPROC, GetUniformLocation) \
  F(PFNGLUNIFORM1IPROC, Uniform1i) F(PFNGLUNIFORM1FPROC, Uniform1f) F(PFNGLUNIFORM2FPROC, Uniform2f) \
  F(PFNGLUNIFORM3FPROC, Uniform3f) F(PFNGLUNIFORM4FPROC, Uniform4f) F(PFNGLUNIFORMMATRIX3FVPROC, UniformMatrix3fv) \
  F(PFNGLGENVERTEXARRAYSPROC, GenVertexArrays) F(PFNGLBINDVERTEXARRAYPROC, BindVertexArray) \
  F(PFNGLGENBUFFERSPROC, GenBuffers) F(PFNGLBINDBUFFERPROC, BindBuffer) F(PFNGLBUFFERDATAPROC, BufferData) \
  F(PFNGLENABLEVERTEXATTRIBARRAYPROC, EnableVertexAttribArray) F(PFNGLVERTEXATTRIBPOINTERPROC, VertexAttribPointer) \
  F(PFNGLGENFRAMEBUFFERSPROC, GenFramebuffers) F(PFNGLBINDFRAMEBUFFERPROC, BindFramebuffer) \
  F(PFNGLGENRENDERBUFFERSPROC, GenRenderbuffers) F(PFNGLBINDRENDERBUFFERPROC, BindRenderbuffer) \
  F(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, RenderbufferStorageMultisample) \
  F(PFNGLFRAMEBUFFERRENDERBUFFERPROC, FramebufferRenderbuffer) F(PFNGLFRAMEBUFFERTEXTURE2DPROC, FramebufferTexture2D) \
  F(PFNGLCHECKFRAMEBUFFERSTATUSPROC, CheckFramebufferStatus) F(PFNGLBLITFRAMEBUFFERPROC, BlitFramebuffer) \
  F(PFNGLACTIVETEXTUREPROC, ActiveTexture) \
  F(void(APIENTRYP)(GLenum), Enable) F(void(APIENTRYP)(GLenum), Disable) F(void(APIENTRYP)(GLenum, GLenum), BlendFunc) \
  F(void(APIENTRYP)(GLenum), CullFace) F(void(APIENTRYP)(GLfloat, GLfloat), PolygonOffset) \
  F(void(APIENTRYP)(GLboolean), DepthMask) F(void(APIENTRYP)(GLenum), DepthFunc) \
  F(void(APIENTRYP)(GLint, GLint, GLsizei, GLsizei), Viewport) F(void(APIENTRYP)(GLbitfield), Clear) \
  F(void(APIENTRYP)(GLfloat, GLfloat, GLfloat, GLfloat), ClearColor) F(void(APIENTRYP)(GLenum, GLint, GLsizei), DrawArrays) \
  F(void(APIENTRYP)(GLsizei, GLuint*), GenTextures) F(void(APIENTRYP)(GLenum, GLuint), BindTexture) \
  F(void(APIENTRYP)(GLenum, GLenum, GLint), TexParameteri) F(void(APIENTRYP)(GLenum, GLint), PixelStorei) \
  F(void(APIENTRYP)(GLenum, GLint*), GetIntegerv) \
  F(void(APIENTRYP)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*), TexImage2D) \
  F(void(APIENTRYP)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*), TexSubImage2D) \
  F(void(APIENTRYP)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*), ReadPixels) \
  F(PFNGLGENERATEMIPMAPPROC, GenerateMipmap) F(GLenum(APIENTRYP)(), GetError)
#endif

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
      if (!ok) {
        char log[512] = {};
        GetShaderInfoLog(s, sizeof log, nullptr, log);
        fprintf(stderr, "f29rx: shader compile failed: %s\n", log);
        DeleteShader(s);
        return 0;
      }
      AttachShader(p, s);
      DeleteShader(s);
    }
    LinkProgram(p);
    GetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
      char log[512] = {};
      GetProgramInfoLog(p, sizeof log, nullptr, log);
      fprintf(stderr, "f29rx: shader link failed: %s\n", log);
    }
    return ok ? p : 0;
  }
};

void GlView::set_attributes() {
#ifdef F29_GLES
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
#else
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#endif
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
  vr_image_program_ = gl.program(VR_IMAGE_VERTEX, VR_IMAGE_FRAGMENT);
  cockpit_program_ = gl.program(COCKPIT_VERTEX, COCKPIT_FRAGMENT);
  if (!image_program_ || !scene_program_ || !vr_image_program_ || !cockpit_program_) return false;

  gl.GenVertexArrays(1, &vao_);
  gl.GenVertexArrays(1, &scene_vao_);
  gl.GenBuffers(1, &vertices_);
  gl.BindVertexArray(scene_vao_);
  gl.BindBuffer(GL_ARRAY_BUFFER, vertices_);
  gl.EnableVertexAttribArray(0);
  gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), nullptr);
  gl.EnableVertexAttribArray(1);
  gl.VertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SceneVertex),
                         reinterpret_cast<const void*>(offsetof(SceneVertex, abgr)));
  gl.EnableVertexAttribArray(2);
  gl.VertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(SceneVertex),
                         reinterpret_cast<const void*>(offsetof(SceneVertex, layer)));
  gl.EnableVertexAttribArray(3);
  gl.VertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex),
                         reinterpret_cast<const void*>(offsetof(SceneVertex, px)));

  gl.GenVertexArrays(1, &vr_image_vao_);
  gl.GenBuffers(1, &vr_image_vbo_);
  gl.BindVertexArray(vr_image_vao_);
  gl.BindBuffer(GL_ARRAY_BUFFER, vr_image_vbo_);
  gl.EnableVertexAttribArray(0);
  gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), nullptr);
  gl.EnableVertexAttribArray(1);
  gl.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float),
                         reinterpret_cast<const void*>(3 * sizeof(float)));

  gl.GenVertexArrays(1, &cockpit_vao_);
  gl.GenBuffers(1, &interior_vbo_);
  gl.GenBuffers(1, &controls_vbo_);
  gl.GenBuffers(1, &airframe_vbo_);

  gl.GenTextures(1, &texture_.id);
  gl.GenTextures(1, &cover_.id);
  gl.GenTextures(1, &scene_texture_);
  gl.GenFramebuffers(1, &samples_fbo_);
  gl.GenFramebuffers(1, &scene_fbo_);
  gl.GenRenderbuffers(1, &samples_);
  gl.GenRenderbuffers(1, &depth_);
  return gl.GetError() == GL_NO_ERROR;
}

void GlView::set_vsync(bool on) { SDL_GL_SetSwapInterval(on ? 1 : 0); }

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
  gl.Disable(GL_DEPTH_TEST);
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
  gl.ActiveTexture(GL_TEXTURE0);
  gl.BindTexture(GL_TEXTURE_2D, texture);
  gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void GlView::upload(VrTex& to, const uint32_t* pixels, int w, int h, bool linear) {
  auto& gl = *gl_;
  gl.ActiveTexture(GL_TEXTURE0);
  gl.BindTexture(GL_TEXTURE_2D, to.id);
#ifdef F29_GLES
  const size_t count = size_t(w) * size_t(h);
  upload_buf_.resize(count * 4);
  for (size_t i = 0; i < count; ++i) {
    const uint32_t c = pixels[i];
    upload_buf_[i * 4 + 0] = uint8_t(c >> 16);
    upload_buf_[i * 4 + 1] = uint8_t(c >> 8);
    upload_buf_[i * 4 + 2] = uint8_t(c);
    upload_buf_[i * 4 + 3] = uint8_t(c >> 24);
  }
  const GLenum format = GL_RGBA, type = GL_UNSIGNED_BYTE;
  const void* data = upload_buf_.data();
#else
  const GLenum format = GL_BGRA, type = GL_UNSIGNED_INT_8_8_8_8_REV;
  const void* data = pixels;
#endif
  if (w != to.w || h != to.h) {
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, format, type, data);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    to.w = w;
    to.h = h;
  } else {
    gl.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, format, type, data);
  }
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
}

void GlView::image(const uint32_t* pixels, int w, int h, bool linear, bool blend, SDL_FRect at) {
  upload(texture_, pixels, w, h, linear);
  quad(texture_.id, blend, at, area_);
}

void GlView::cover(const uint32_t* pixels, int w, int h) {
  if (pixels) upload(cover_, pixels, w, h, true);
  quad(cover_.id, true, {0, 0, 1, 1}, canvas_);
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
  gl.BindRenderbuffer(GL_RENDERBUFFER, depth_);
  gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, std::min(SAMPLES, int(most)), GL_DEPTH_COMPONENT24, w, h);
  gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
  gl.BindTexture(GL_TEXTURE_2D, scene_texture_);
  gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  gl.BindFramebuffer(GL_FRAMEBUFFER, scene_fbo_);
  gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, scene_texture_, 0);
}

// Expects the program and that blending is on. Leaves the depth buffer empty.
void GlView::paint(const std::vector<SceneVertex>& shapes, const std::vector<SceneVertex>& on_land,
                   const std::vector<SceneVertex>& on_water) {
  auto& gl = *gl_;
  auto draw = [&](const std::vector<SceneVertex>& v) {
    gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.size() * sizeof(SceneVertex)), v.data(), GL_STREAM_DRAW);
    gl.DrawArrays(GL_TRIANGLES, 0, GLsizei(v.size()));
  };
  gl.BindVertexArray(scene_vao_);
  gl.BindBuffer(GL_ARRAY_BUFFER, vertices_);
  if (on_land.empty()) { draw(shapes); return; }
  // The shapes are painted in their order. The depth buffer only remembers whether
  // the last one at each pixel is land (in front), water (behind) or neither.
  gl.Enable(GL_DEPTH_TEST);
  gl.DepthFunc(GL_ALWAYS);
  gl.DepthMask(GL_TRUE);
  draw(shapes);
  gl.DepthMask(GL_FALSE);
  gl.DepthFunc(GL_GREATER);
  draw(on_land);
  gl.DepthFunc(GL_LESS);
  draw(on_water);
  gl.DepthMask(GL_TRUE);
  gl.Clear(GL_DEPTH_BUFFER_BIT);
  gl.DepthMask(GL_FALSE);
  gl.Disable(GL_DEPTH_TEST);
}

void GlView::scene(const NativeView& view) {
  auto& gl = *gl_;
  const did::Viewport v = view.viewport();
  Triangles triangles(v, view.colours());
  view.draw(triangles);

  // The whole pixels that the scene covers, and its size in their units.
  const double height = area_.h * (v.max_y + 1.0) / FB_H;
  resize_scene(area_.w, std::max(1, int(std::ceil(height))));
  gl.BindFramebuffer(GL_FRAMEBUFFER, samples_fbo_);
  gl.Viewport(0, 0, scene_w_, scene_h_);
  gl.Disable(GL_DEPTH_TEST);
  gl.Enable(GL_BLEND);
  gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  gl.Clear(GL_COLOR_BUFFER_BIT);
  gl.UseProgram(scene_program_);
  gl.Uniform2f(gl.GetUniformLocation(scene_program_, "size"), float(v.max_x + 1), float((v.max_y + 1) * scene_h_ / height));
  gl.Uniform1f(gl.GetUniformLocation(scene_program_, "flip_y"), 1.f);
  const uint32_t sky = triangles.sky_colour();
  const did::Position d = triangles.down();
  const did::Projection& p = triangles.projection();
  gl.Uniform4f(gl.GetUniformLocation(scene_program_, "haze"), float(sky >> 16 & 255) / 255.f,
               float(sky >> 8 & 255) / 255.f, float(sky & 255) / 255.f, view.haze() ? 1.f : 0.f);
  gl.Uniform4f(gl.GetUniformLocation(scene_program_, "ground"), float(d.x), float(d.y), float(d.z),
               float(triangles.altitude() * (d.x * d.x + d.y * d.y + d.z * d.z)));
  gl.Uniform4f(gl.GetUniformLocation(scene_program_, "proj"), float(p.cx), float(p.cy), float(p.fx), float(p.fy));
  gl.Uniform2f(gl.GetUniformLocation(scene_program_, "haze_range"), float(did::HAZE_DISTANCE), float(did::HAZE_POWER));
  paint(triangles.vertices, triangles.on_land, triangles.on_water);

  gl.BindFramebuffer(GL_READ_FRAMEBUFFER, samples_fbo_);
  gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, scene_fbo_);
  gl.BlitFramebuffer(0, 0, scene_w_, scene_h_, 0, 0, scene_w_, scene_h_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  quad(scene_texture_, false, {0, 0, 1, float(scene_h_) / float(area_.h)}, area_);
}

void GlView::cockpit(const NativeView& view, const vr::HeadView& head) {
  auto& gl = *gl_;
  const vr::EyeView& eye = head.eye[0];
  vr_set_image(0, view.panel_overlay().data(), 320, FB_H, Alpha::Straight);
  vr_set_image(1, view.hud().data(), 320, FB_H, Alpha::Straight);
  resize_scene(eye.width, eye.height);
  gl.BindFramebuffer(GL_FRAMEBUFFER, samples_fbo_);
  vr_begin_eye(eye.width, eye.height);
  vr_scene_eye(view, head, 0);
  vr_cockpit_eye(0, eye, head.head_from_seat, view, 0, true);
  vr_screen_eye(1, eye, head.head_from_seat, view.viewport(), 1.f, true);
  gl.DepthMask(GL_TRUE);

  gl.BindFramebuffer(GL_READ_FRAMEBUFFER, samples_fbo_);
  gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, scene_fbo_);
  gl.BlitFramebuffer(0, 0, scene_w_, scene_h_, 0, 0, scene_w_, scene_h_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  quad(scene_texture_, false, {0, 1, 1, -1}, area_);  // its first row is the lowest
}

std::vector<uint32_t> GlView::read(int& w, int& h) const {
  auto& gl = *gl_;
  w = canvas_.w;
  h = canvas_.h;
  std::vector<uint32_t> pixels(size_t(w) * size_t(h));
  gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
#ifdef F29_GLES
  std::vector<uint8_t> rgba(pixels.size() * 4);
  gl.ReadPixels(canvas_.x, canvas_.y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  for (size_t i = 0; i < pixels.size(); ++i)
    pixels[i] = uint32_t(rgba[i * 4 + 3]) << 24 | uint32_t(rgba[i * 4 + 0]) << 16 |
                uint32_t(rgba[i * 4 + 1]) << 8 | uint32_t(rgba[i * 4 + 2]);
#else
  gl.ReadPixels(canvas_.x, canvas_.y, w, h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, pixels.data());
#endif
  for (int y = 0; y < h / 2; ++y)
    std::swap_ranges(pixels.begin() + std::ptrdiff_t(y) * w, pixels.begin() + std::ptrdiff_t(y + 1) * w,
                     pixels.begin() + std::ptrdiff_t(h - 1 - y) * w);
  if (const GLenum error = gl.GetError()) fprintf(stderr, "f29rx: OpenGL error %x\n", error);
  return pixels;
}

std::vector<uint32_t> GlView::read_window(int& w, int& h) const {
  auto& gl = *gl_;
  SDL_GetWindowSizeInPixels(window_, &w, &h);
  std::vector<uint32_t> pixels(size_t(w) * size_t(h));
  gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
#ifdef F29_GLES
  std::vector<uint8_t> rgba(pixels.size() * 4);
  gl.ReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  for (size_t i = 0; i < pixels.size(); ++i)
    pixels[i] = uint32_t(rgba[i * 4 + 3]) << 24 | uint32_t(rgba[i * 4 + 0]) << 16 |
                uint32_t(rgba[i * 4 + 1]) << 8 | uint32_t(rgba[i * 4 + 2]);
#else
  gl.ReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, pixels.data());
#endif
  for (int y = 0; y < h / 2; ++y)
    std::swap_ranges(pixels.begin() + std::ptrdiff_t(y) * w, pixels.begin() + std::ptrdiff_t(y + 1) * w,
                     pixels.begin() + std::ptrdiff_t(h - 1 - y) * w);
  if (const GLenum error = gl.GetError()) fprintf(stderr, "f29rx: OpenGL error %x\n", error);
  return pixels;
}

void GlView::end() { SDL_GL_SwapWindow(window_); }

// ---- VR eye rendering -----------------------------------------------------

void GlView::vr_begin_eye(int w, int h) {
  auto& gl = *gl_;
  gl.Viewport(0, 0, w, h);
  gl.Disable(GL_SCISSOR_TEST);
  gl.Disable(GL_DEPTH_TEST);
  gl.Disable(GL_CULL_FACE);
  gl.Disable(GL_BLEND);
  gl.DepthMask(GL_TRUE);
  gl.ClearColor(0, 0, 0, 1);
  gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  gl.DepthMask(GL_FALSE);
}

void GlView::vr_scene_eye(const NativeView& view, const vr::HeadView& head, int eye_index) {
  auto& gl = *gl_;
  const vr::EyeView& eye = head.eye[eye_index & 1];
  if (eye.width <= 0 || eye.height <= 0) return;

  // Seat -> eye rotation in seat axes (left, up, forward): eye.from_head * head.head_from_seat.
  std::array<float, 9> eye_from_seat_lu{};
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
      for (int k = 0; k < 3; ++k)
        eye_from_seat_lu[size_t(3 * r + c)] += eye.from_head[size_t(3 * r + k)] * head.head_from_seat[size_t(3 * k + c)];
  const did::Matrix eye_from_seat_cam = vr::math::seat_to_camera(eye_from_seat_lu);

  // Eye position in seat axes (metres): transpose(head_from_seat) * eye.pos, then convert to F-29 camera axes.
  double pos_seat_lu[3] = {};
  for (int r = 0; r < 3; ++r)
    for (int k = 0; k < 3; ++k)
      pos_seat_lu[r] += double(head.head_from_seat[size_t(3 * k + r)]) * double(eye.pos[size_t(k)]);
  const did::Vec3 eye_pos_seat_cam{-pos_seat_lu[0], -pos_seat_lu[1], pos_seat_lu[2]};

  const did::Frame eye_frame = did::for_eye(view.frame(), eye_from_seat_cam, eye_pos_seat_cam);
  const did::Projection proj =
      did::Projection::from_frustum(eye.tan_left, eye.tan_right, eye.tan_up, eye.tan_down, eye.width, eye.height);
  Triangles triangles(proj, view.colours());
  view.draw_frame(eye_frame, triangles);

  gl.Viewport(0, 0, eye.width, eye.height);
  gl.Disable(GL_DEPTH_TEST);
  gl.Enable(GL_BLEND);
  gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  gl.UseProgram(scene_program_);
  gl.Uniform2f(gl.GetUniformLocation(scene_program_, "size"), float(eye.width), float(eye.height));
  gl.Uniform1f(gl.GetUniformLocation(scene_program_, "flip_y"), -1.f);
  const uint32_t sky = triangles.sky_colour();
  const did::Position d = triangles.down();
  gl.Uniform4f(gl.GetUniformLocation(scene_program_, "haze"), float(sky >> 16 & 255) / 255.f,
               float(sky >> 8 & 255) / 255.f, float(sky & 255) / 255.f, view.haze() ? 1.f : 0.f);
  gl.Uniform4f(gl.GetUniformLocation(scene_program_, "ground"), float(d.x), float(d.y), float(d.z),
               float(triangles.altitude() * (d.x * d.x + d.y * d.y + d.z * d.z)));
  gl.Uniform4f(gl.GetUniformLocation(scene_program_, "proj"), float(proj.cx), float(proj.cy), float(proj.fx), float(proj.fy));
  gl.Uniform2f(gl.GetUniformLocation(scene_program_, "haze_range"), float(did::HAZE_DISTANCE), float(did::HAZE_POWER));
  paint(triangles.vertices, triangles.on_land, triangles.on_water);
  gl.Disable(GL_BLEND);
}

void GlView::vr_set_image(int slot, const uint32_t* argb, int w, int h, Alpha alpha) {
  if (slot < 0 || slot >= int(vr_tex_.size()) || !argb || w <= 0 || h <= 0) return;
  auto& gl = *gl_;
  VrTex& t = vr_tex_[size_t(slot)];
  vr_upload_.resize(size_t(w) * size_t(h) * 4);
  for (size_t i = 0; i < size_t(w) * size_t(h); ++i) {
    const uint32_t c = argb[i];
    const uint32_t a = alpha == Alpha::None ? 255u : c >> 24;
    const uint32_t k = alpha == Alpha::Straight ? a : 255u;
    vr_upload_[i * 4 + 0] = uint8_t(((c >> 16) & 255u) * k / 255u);
    vr_upload_[i * 4 + 1] = uint8_t(((c >> 8) & 255u) * k / 255u);
    vr_upload_[i * 4 + 2] = uint8_t((c & 255u) * k / 255u);
    vr_upload_[i * 4 + 3] = uint8_t(a);
  }
  gl.ActiveTexture(GL_TEXTURE0);
  if (!t.id) gl.GenTextures(1, &t.id);
  gl.BindTexture(GL_TEXTURE_2D, t.id);
  gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
  if (t.w != w || t.h != h) {
    gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, vr_upload_.data());
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                     alpha == Alpha::Panel ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    t.w = w;
    t.h = h;
  } else {
    gl.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, vr_upload_.data());
  }
  if (alpha == Alpha::Panel) gl.GenerateMipmap(GL_TEXTURE_2D);
}

void GlView::vr_draw_image_tris(int slot, const std::vector<float>& verts, const float* clip, float sx, float sy,
                                bool blend, float near_z) {
  auto& gl = *gl_;
  const VrTex& t = vr_tex_[size_t(slot)];
  if (!t.id || verts.empty()) return;
  gl.ActiveTexture(GL_TEXTURE0);
  gl.BindTexture(GL_TEXTURE_2D, t.id);
  gl.UseProgram(vr_image_program_);
  gl.Uniform1i(gl.GetUniformLocation(vr_image_program_, "image"), 0);
  gl.Uniform1f(gl.GetUniformLocation(vr_image_program_, "near_z"), near_z);
  gl.Uniform4f(gl.GetUniformLocation(vr_image_program_, "tex_info"), float(t.w), float(t.h), std::max(1.f, sx),
               std::max(1.f, sy));
  gl.UniformMatrix3fv(gl.GetUniformLocation(vr_image_program_, "clip"), 1, GL_FALSE, clip);
  gl.BindVertexArray(vr_image_vao_);
  gl.BindBuffer(GL_ARRAY_BUFFER, vr_image_vbo_);
  gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(verts.size() * sizeof(float)), verts.data(), GL_STREAM_DRAW);
  if (blend) {
    gl.Enable(GL_BLEND);
    gl.BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  } else {
    gl.Disable(GL_BLEND);
  }
  gl.DrawArrays(GL_TRIANGLES, 0, GLsizei(verts.size() / 5));
  gl.Disable(GL_BLEND);
}

void GlView::vr_screen_eye(int slot, const vr::EyeView& eye, const std::array<float, 9>& head_from_seat,
                           const did::Viewport& vp, float size, bool blend, float distance) {
  if (slot < 0 || slot >= int(vr_tex_.size()) || !vr_tex_[size_t(slot)].id || eye.width <= 0 || eye.height <= 0)
    return;
  // Original 320x200 screen directions in seat axes (x left, y up, z forward),
  // matching FOCAL = 256 so collimated HUD symbols align with the 3D horizon.
  const float cx = float(vp.center_x) + 0.5f, cy = float(vp.center_y) + 0.5f;
  const float xl = size * cx / 256.f, xr = size * (cx - 320.f) / 256.f;
  const float yt = size * cy / 256.f, yb = size * (cy - 200.f) / 256.f;
  std::vector<float> q = {xl, yt, 1, 0, 0, xr, yt, 1, 1, 0, xr, yb, 1, 1, 1,
                          xl, yt, 1, 0, 0, xr, yb, 1, 1, 1, xl, yb, 1, 0, 1};
  double pe[9];
  vr::math::eye_projection(eye, pe);
  float clip[9];
  const bool is_near = distance > 0.f;
  if (is_near) {
    for (size_t i = 0; i < 6; ++i) {
      float* v = &q[i * 5];
      double h[3];
      for (int r = 0; r < 3; ++r) {
        h[r] = -double(eye.pos[size_t(r)]);
        for (int c = 0; c < 3; ++c)
          h[r] += double(head_from_seat[size_t(r * 3 + c)]) * double(v[c]) * double(distance);
      }
      for (int r = 0; r < 3; ++r) v[r] = float(h[r]);
    }
  }
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) {
      double v = 0;
      if (is_near) v = pe[r * 3 + c];
      else
        for (int k = 0; k < 3; ++k) v += pe[r * 3 + k] * double(head_from_seat[size_t(k * 3 + c)]);
      clip[c * 3 + r] = float(v);
    }
  const VrTex& t = vr_tex_[size_t(slot)];
  const float sx = float(eye.width) / (eye.tan_right - eye.tan_left) * (xl - xr) / float(t.w);
  const float sy = float(eye.height) / (eye.tan_up - eye.tan_down) * (yt - yb) / float(t.h);
  gl_->Viewport(0, 0, eye.width, eye.height);
  vr_draw_image_tris(slot, q, clip, sx, sy, blend);
}

void GlView::vr_panel_eye(int slot, const vr::EyeView& eye, const std::array<float, 9>& head_from_seat,
                          const vr::Quad& at) {
  if (slot < 0 || slot >= int(vr_tex_.size()) || eye.width <= 0 || eye.height <= 0) return;
  std::vector<float> verts;
  for (size_t i : {0, 1, 2, 0, 2, 3}) {
    for (size_t r = 0; r < 3; ++r) {
      float v = -eye.pos[r];
      for (size_t c = 0; c < 3; ++c) v += head_from_seat[r * 3 + c] * at[i][c];
      verts.push_back(v);
    }
    verts.push_back(i == 1 || i == 2 ? 1.f : 0.f);
    verts.push_back(i >= 2 ? 1.f : 0.f);
  }
  double pe[9];
  vr::math::eye_projection(eye, pe);
  float clip[9];
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) clip[c * 3 + r] = float(pe[r * 3 + c]);
  gl_->Viewport(0, 0, eye.width, eye.height);
  vr_draw_image_tris(slot, verts, clip, 1, 1, true);
}

void GlView::vr_cockpit_eye(int slot, const vr::EyeView& eye, const std::array<float, 9>& head_from_seat,
                            const NativeView& view, float distance, bool modelled) {
  auto& gl = *gl_;
  if (slot < 0 || slot >= int(vr_tex_.size()) || !vr_tex_[size_t(slot)].id || eye.width <= 0 || eye.height <= 0)
    return;
  const did::Frame& frame = view.frame();
  const float depth = distance > 0.f ? distance : 0.7f;
  const float half_w = depth * 160.f / 256.f;
  const float bottom = -depth * (200.f - (float(frame.viewport.center_y) + 0.5f)) / 256.f;
  const std::array<float, 3> dims = modelled ? std::array<float, 3>{} : std::array{half_w, bottom, depth};

  using Vertex = vr::Cockpit::Painted;
  auto upload_mesh = [&](unsigned vbo, const vr::Cockpit& mesh, GLenum usage) {
    gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
    gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(mesh.paint.size() * sizeof(Vertex)), mesh.paint.data(), usage);
    return int(mesh.paint.size());
  };

  if (!interior_count_ || interior_modelled_ != modelled || interior_dos_ != frame.dos_panel() || hybrid_dims_ != dims) {
    interior_modelled_ = modelled;
    interior_dos_ = frame.dos_panel();
    hybrid_dims_ = dims;
    if (modelled) {
      vr::F29Panel panel(interior_dos_);
      instruments_ = std::move(panel.glass);
      interior_count_ = upload_mesh(interior_vbo_, panel, GL_STATIC_DRAW);
    } else {
      vr::Cockpit tub;
      tub.build_hybrid_tub(dims[0], dims[1], dims[2]);
      instruments_.clear();
      interior_count_ = upload_mesh(interior_vbo_, tub, GL_STATIC_DRAW);
    }
  }
  if (modelled && (!controls_count_ || cached_controls_ != frame.controls)) {
    cached_controls_ = frame.controls;
    controls_count_ = upload_mesh(controls_vbo_, vr::moving_controls(frame.controls), GL_STREAM_DRAW);
  }
  const auto colours = view.colours();
  if (frame.player_model &&
      (frame.player_model != cached_airframe_model_ || frame.plane_type != cached_plane_type_ ||
       frame.player_flags != cached_airframe_flags_ || colours != cached_airframe_colours_ ||
       airframe_modelled_ != modelled)) {
    cached_airframe_model_ = frame.player_model;
    cached_plane_type_ = frame.plane_type;
    cached_airframe_flags_ = frame.player_flags;
    cached_airframe_colours_ = colours;
    airframe_modelled_ = modelled;
    const vr::Airframe airframe = vr::build_airframe(view.guest(), frame.player_model, frame.plane_type,
                                                     frame.player_flags, colours, !modelled);
    airframe_count_ = upload_mesh(airframe_vbo_, airframe, GL_STATIC_DRAW);
  }

  double pe[9];
  vr::math::eye_projection(eye, pe);
  float rotation[9], clip[9], offset[3]{};
  for (int c = 0; c < 3; ++c)
    for (int r = 0; r < 3; ++r) {
      rotation[3 * c + r] = head_from_seat[size_t(3 * r + c)];
      clip[3 * c + r] = float(pe[3 * r + c]);
      if (modelled || distance > 0.f) offset[c] -= rotation[3 * c + r] * eye.pos[size_t(r)];
    }

  // Sun direction in seat space (world sun above & slightly ahead, rotated by frame.matrix).
  // In F-29 world space Y is down, so sun direction towards the sky is (0.28, -0.88, 0.38).
  constexpr double sun_world[3] = {0.28, -0.88, 0.38};
  double sun_cam[3] = {};
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) sun_cam[r] += frame.matrix[size_t(3 * r + c)] * sun_world[c];
  // F-29 camera (right, down, forward) -> seat (left, up, forward).
  const float seat_sun[3] = {float(-sun_cam[0]), float(-sun_cam[1]), float(sun_cam[2])};

  constexpr float near_z = 0.015f;
  gl.Viewport(0, 0, eye.width, eye.height);
  gl.UseProgram(cockpit_program_);
  gl.UniformMatrix3fv(gl.GetUniformLocation(cockpit_program_, "u_m"), 1, GL_FALSE, rotation);
  gl.Uniform3f(gl.GetUniformLocation(cockpit_program_, "u_off"), offset[0], offset[1], offset[2]);
  gl.UniformMatrix3fv(gl.GetUniformLocation(cockpit_program_, "u_clip"), 1, GL_FALSE, clip);
  gl.Uniform1f(gl.GetUniformLocation(cockpit_program_, "u_near"), near_z);
  gl.DepthMask(GL_TRUE);
  gl.Enable(GL_DEPTH_TEST);
  gl.DepthFunc(GL_LESS);
  gl.BindVertexArray(cockpit_vao_);

  auto draw_vbo = [&](unsigned vbo, int count) {
    if (count <= 0) return;
    gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
    gl.EnableVertexAttribArray(0);
    gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    gl.EnableVertexAttribArray(1);
    gl.VertexAttribPointer(1, 3, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex),
                           reinterpret_cast<const void*>(offsetof(Vertex, r)));
    gl.DrawArrays(GL_TRIANGLES, 0, count);
  };

  // Pass 1: the airframe. Thin parts like wings are two polygons in the same place
  // with different colours; the side that faces the eye wins.
  gl.Uniform4f(gl.GetUniformLocation(cockpit_program_, "u_light"), 0, 0, 0, -1.f);
  gl.Clear(GL_DEPTH_BUFFER_BIT);
  if (frame.player_model) {
    gl.Enable(GL_CULL_FACE);
    gl.CullFace(GL_FRONT);  // DID's polygons are clockwise from outside
    draw_vbo(airframe_vbo_, airframe_count_);
    gl.CullFace(GL_BACK);
    gl.Enable(GL_POLYGON_OFFSET_FILL);
    gl.PolygonOffset(1.f, 4.f);
    draw_vbo(airframe_vbo_, airframe_count_);
    gl.Disable(GL_POLYGON_OFFSET_FILL);
    gl.Disable(GL_CULL_FACE);
  }

  // Pass 2: cockpit interior tub, 3D instrument panel, and moving controls. The 3D
  // cockpit fits into the airframe; the hybrid one is drawn over it.
  if (!modelled) gl.Clear(GL_DEPTH_BUFFER_BIT);
  if (modelled)
    gl.Uniform4f(gl.GetUniformLocation(cockpit_program_, "u_light"), seat_sun[0], seat_sun[1], seat_sun[2], 1.f);
  else
    gl.Uniform4f(gl.GetUniformLocation(cockpit_program_, "u_light"), 0, 0, 0, -1.f);
  draw_vbo(interior_vbo_, interior_count_);
  if (modelled) draw_vbo(controls_vbo_, controls_count_);

  // Pass 3: live 320x200 instrument faces on the 3D panel.
  if (modelled && !instruments_.empty()) {
    glass_verts_.clear();
    glass_verts_.reserve(instruments_.size() * 5);
    for (const auto& [p, u, v] : instruments_) {
      const float x = p.x + offset[0], y = p.y + offset[1], z = p.z + offset[2];
      for (int r = 0; r < 3; ++r)
        glass_verts_.push_back(rotation[r] * x + rotation[3 + r] * y + rotation[6 + r] * z);
      glass_verts_.push_back(u / 320.f);
      glass_verts_.push_back(v / 200.f);
    }
    const float sx = float(eye.width) / (eye.tan_right - eye.tan_left);
    const float sy = float(eye.height) / (eye.tan_up - eye.tan_down);
    vr_draw_image_tris(slot, glass_verts_, clip, sx / 210.f, sy / 210.f, false, near_z);
  }

  gl.DepthMask(GL_FALSE);
  gl.Disable(GL_DEPTH_TEST);
}
