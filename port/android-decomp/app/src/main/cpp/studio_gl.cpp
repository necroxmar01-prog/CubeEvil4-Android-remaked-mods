// CubeEvil4 Studio's 3D view (studio_gl.h)
#include "studio_gl.h"
#include <string>
#include <cstdlib>
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>

namespace re4::studio {
namespace {

const char *kMeshVs = R"(#version 300 es
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
uniform mat4 viewProjection;
out vec3 vNormal;
out vec2 vUv;
void main() {
  vNormal = normal;
  vUv = uv;
  gl_Position = viewProjection * vec4(position, 1.0);
}
)";

const char *kMeshFs = R"(#version 300 es
precision mediump float;
in vec3 vNormal;
in vec2 vUv;
uniform sampler2D image;
uniform int textured;
uniform int alphaTest;
uniform int highlight;
uniform vec3 light;
out vec4 color;
void main() {
  vec4 base = textured != 0 ? texture(image, vUv) : vec4(0.72, 0.74, 0.78, 1.0);
  if (alphaTest != 0 && base.a < 0.5) discard;
  vec3 n = normalize(vNormal);
  float d = max(dot(n, light), 0.0);
  float rim = pow(1.0 - abs(n.z), 2.0) * 0.12;
  color = vec4(base.rgb * (0.38 + 0.72 * d) + rim, 1.0);
  // the piece the list points at: tinted in the Studio's accent
  if (highlight != 0) color.rgb = mix(color.rgb, vec3(0.88, 0.64, 0.23), 0.5);
}
)";

const char *kLineVs = R"(#version 300 es
layout(location = 0) in vec3 position;
layout(location = 1) in vec4 tint;
uniform mat4 viewProjection;
out vec4 vTint;
void main() {
  vTint = tint;
  gl_Position = viewProjection * vec4(position, 1.0);
  gl_PointSize = 9.0;
}
)";

const char *kLineFs = R"(#version 300 es
precision mediump float;
in vec4 vTint;
out vec4 color;
void main() { color = vTint; }
)";

unsigned compile(unsigned kind, const char *source, std::string *why) {
  const unsigned s = glCreateShader(kind);
  glShaderSource(s, 1, &source, nullptr);
  glCompileShader(s);
  GLint ok = 0;
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[512] = {};
    glGetShaderInfoLog(s, sizeof(log), nullptr, log);
    if (why) *why = log;
    glDeleteShader(s);
    return 0;
  }
  return s;
}

unsigned link(const char *vs, const char *fs, std::string *why) {
  const unsigned v = compile(GL_VERTEX_SHADER, vs, why), f = v ? compile(GL_FRAGMENT_SHADER, fs, why) : 0;
  if (!v || !f) return 0;
  const unsigned p = glCreateProgram();
  glAttachShader(p, v);
  glAttachShader(p, f);
  glLinkProgram(p);
  glDeleteShader(v);
  glDeleteShader(f);
  GLint ok = 0;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) {
    char log[512] = {};
    glGetProgramInfoLog(p, sizeof(log), nullptr, log);
    if (why) *why = log;
    glDeleteProgram(p);
    return 0;
  }
  return p;
}

using Mat4 = std::array<float, 16>;  // column-major

Mat4 multiply(const Mat4 &a, const Mat4 &b) {
  Mat4 r{};
  for (int c = 0; c < 4; ++c)
    for (int row = 0; row < 4; ++row) {
      float s = 0;
      for (int k = 0; k < 4; ++k) s += a[k * 4 + row] * b[c * 4 + k];
      r[c * 4 + row] = s;
    }
  return r;
}

Mat4 perspective(float fovY, float aspect, float nearZ, float farZ) {
  const float f = 1.f / std::tan(fovY / 2);
  Mat4 m{};
  m[0] = f / aspect;
  m[5] = f;
  m[10] = (farZ + nearZ) / (nearZ - farZ);
  m[11] = -1;
  m[14] = 2 * farZ * nearZ / (nearZ - farZ);
  return m;
}

Mat4 lookAt(const std::array<float, 3> &eye, const std::array<float, 3> &at,
            const std::array<float, 3> &up = {0, 1, 0}) {
  std::array<float, 3> f{at[0] - eye[0], at[1] - eye[1], at[2] - eye[2]};
  float l = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
  if (l < 1e-6f) f = {0, 0, -1}, l = 1;
  for (auto &v : f) v /= l;
  std::array<float, 3> s{f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0]};  // f x up
  l = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
  if (l < 1e-6f) s = {1, 0, 0}, l = 1;
  for (auto &v : s) v /= l;
  const std::array<float, 3> u{s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0]};
  Mat4 m{};
  m[0] = s[0], m[4] = s[1], m[8] = s[2];
  m[1] = u[0], m[5] = u[1], m[9] = u[2];
  m[2] = -f[0], m[6] = -f[1], m[10] = -f[2];
  m[12] = -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]);
  m[13] = -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]);
  m[14] = f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2];
  m[15] = 1;
  return m;
}

void pushTriangle(std::vector<float> &out, const std::array<float, 3> &a, const std::array<float, 3> &b,
                  const std::array<float, 3> &c, const std::array<float, 4> &col) {
  for (const auto *p : {&a, &b, &c})
    out.insert(out.end(), {(*p)[0], (*p)[1], (*p)[2], col[0], col[1], col[2], col[3]});
}

void pushLine(std::vector<float> &out, const std::array<float, 3> &a, const std::array<float, 3> &b,
              const std::array<float, 4> &c) {
  out.insert(out.end(), {a[0], a[1], a[2], c[0], c[1], c[2], c[3], b[0], b[1], b[2], c[0], c[1], c[2], c[3]});
}

}  // namespace

float GizmoSize(float distance) { return std::max(60.f, distance * 0.07f); }

bool ToScreen(const std::array<float, 16> &m, int width, int height, const std::array<float, 3> &p, float out[2]) {
  const float x = m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12];
  const float y = m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13];
  const float w = m[3] * p[0] + m[7] * p[1] + m[11] * p[2] + m[15];
  if (w <= 1e-4f) return false;
  out[0] = (x / w * 0.5f + 0.5f) * float(width);
  out[1] = (0.5f - y / w * 0.5f) * float(height);
  return true;
}

bool ScreenRay(const std::array<float, 16> &m, int width, int height, float x, float y, std::array<float, 3> &from,
               std::array<float, 3> &dir) {
  // Gauss–Jordan on the 4×4 (column-major as GL keeps it)
  double w[4][8];
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 8; ++c) w[r][c] = c < 4 ? double(m[std::size_t(c * 4 + r)]) : (c - 4 == r ? 1 : 0);
  for (int c = 0; c < 4; ++c) {
    int piv = c;
    for (int r = c + 1; r < 4; ++r)
      if (std::fabs(w[r][c]) > std::fabs(w[piv][c])) piv = r;
    if (std::fabs(w[piv][c]) < 1e-12) return false;
    for (int k = 0; k < 8; ++k) std::swap(w[c][k], w[piv][k]);
    const double d = w[c][c];
    for (int k = 0; k < 8; ++k) w[c][k] /= d;
    for (int r = 0; r < 4; ++r)
      if (r != c) {
        const double f = w[r][c];
        for (int k = 0; k < 8; ++k) w[r][k] -= f * w[c][k];
      }
  }
  const double nx = 2.0 * x / std::max(1, width) - 1.0, ny = 1.0 - 2.0 * y / std::max(1, height);
  auto at = [&](double z) {
    double p[4];
    for (int r = 0; r < 4; ++r) p[r] = w[r][4] * nx + w[r][5] * ny + w[r][6] * z + w[r][7];
    return std::array<float, 3>{float(p[0] / p[3]), float(p[1] / p[3]), float(p[2] / p[3])};
  };
  from = at(-1);
  const auto to = at(1);
  dir = {to[0] - from[0], to[1] - from[1], to[2] - from[2]};
  return true;
}

Camera FrameBounds(const std::array<float, 3> &minimum, const std::array<float, 3> &maximum) {
  Camera c;
  c.target = {(minimum[0] + maximum[0]) / 2, (minimum[1] + maximum[1]) / 2, (minimum[2] + maximum[2]) / 2};
  float size = 0;
  for (int k = 0; k < 3; ++k) size = std::max(size, maximum[k] - minimum[k]);
  c.distance = std::max(300.f, size * 1.7f);
  return c;
}

bool GlView::create(std::string *why) {
  meshProgram_ = link(kMeshVs, kMeshFs, why);
  lineProgram_ = meshProgram_ ? link(kLineVs, kLineFs, why) : 0;
  if (!meshProgram_ || !lineProgram_) return false;
  glGenVertexArrays(1, &meshVao_);
  glGenVertexArrays(1, &lineVao_);
  glGenBuffers(1, &positionBuffer_);
  glGenBuffers(1, &normalBuffer_);
  glGenBuffers(1, &uvBuffer_);
  glGenBuffers(1, &lineBuffer_);
  glBindVertexArray(meshVao_);
  glBindBuffer(GL_ARRAY_BUFFER, positionBuffer_);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
  glEnableVertexAttribArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, normalBuffer_);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
  glEnableVertexAttribArray(1);
  glBindBuffer(GL_ARRAY_BUFFER, uvBuffer_);
  glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  glEnableVertexAttribArray(2);
  glGenVertexArrays(1, &partnerVao_);
  glGenBuffers(1, &partnerPosition_);
  glGenBuffers(1, &partnerNormal_);
  glGenBuffers(1, &partnerUv_);
  glBindVertexArray(partnerVao_);
  glBindBuffer(GL_ARRAY_BUFFER, partnerPosition_);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
  glEnableVertexAttribArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, partnerNormal_);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
  glEnableVertexAttribArray(1);
  glBindBuffer(GL_ARRAY_BUFFER, partnerUv_);
  glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  glEnableVertexAttribArray(2);
  glBindVertexArray(lineVao_);
  glBindBuffer(GL_ARRAY_BUFFER, lineBuffer_);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), nullptr);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 7 * sizeof(float), reinterpret_cast<void *>(3 * sizeof(float)));
  glEnableVertexAttribArray(1);
  glBindVertexArray(0);
  return true;
}

void GlView::destroy() {
  if (!textures_.empty()) glDeleteTextures(GLsizei(textures_.size()), textures_.data());
  textures_.clear();
  if (!partnerTextures_.empty()) glDeleteTextures(GLsizei(partnerTextures_.size()), partnerTextures_.data());
  partnerTextures_.clear();
  const unsigned buffers[] = {positionBuffer_, normalBuffer_, uvBuffer_, lineBuffer_, partnerPosition_, partnerNormal_,
                              partnerUv_};
  glDeleteBuffers(7, buffers);
  const unsigned vaos[] = {meshVao_, lineVao_, partnerVao_};
  glDeleteVertexArrays(3, vaos);
  glDeleteProgram(meshProgram_);
  glDeleteProgram(lineProgram_);
  meshProgram_ = lineProgram_ = 0;
}

namespace {

void uploadTextures(const Viewer &viewer, std::vector<unsigned> &textures) {
  if (!textures.empty()) glDeleteTextures(GLsizei(textures.size()), textures.data());
  textures.assign(viewer.textures().size(), 0);
  for (std::size_t i = 0; i < textures.size(); ++i) {
    const auto &t = viewer.textures()[i];
    if (t.rgba.empty() || t.rgba.size() < std::size_t(t.width) * t.height * 4) continue;
    glGenTextures(1, &textures[i]);
    glBindTexture(GL_TEXTURE_2D, textures[i]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, GLsizei(t.width), GLsizei(t.height), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 t.rgba.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    const auto wrap = [](unsigned w) { return w == 1 ? GL_REPEAT : w == 2 ? GL_MIRRORED_REPEAT : GL_CLAMP_TO_EDGE; };
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap(t.wrapS));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap(t.wrapT));
  }
}

}  // namespace

void GlView::upload(const Viewer &viewer) {
  uploadTextures(viewer, textures_);
  glBindBuffer(GL_ARRAY_BUFFER, uvBuffer_);
  glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(viewer.uvs().size() * sizeof(float)), viewer.uvs().data(), GL_STATIC_DRAW);
  uvCount_ = viewer.uvs().size();
}

void GlView::uploadPartner(const Viewer &partner) {
  uploadTextures(partner, partnerTextures_);
  glBindBuffer(GL_ARRAY_BUFFER, partnerUv_);
  glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(partner.uvs().size() * sizeof(float)), partner.uvs().data(),
               GL_STATIC_DRAW);
}

void GlView::draw(const Viewer &viewer, int width, int height, const Camera &camera, const ViewOptions &options,
                  const Viewer *partner) {
  glViewport(0, 0, width, height);
  glClearColor(0.105f, 0.11f, 0.125f, 1);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  const float cp = std::cos(camera.pitch), sp = std::sin(camera.pitch);
  const std::array<float, 3> eye = camera.fixed ? camera.eye
      : std::array<float, 3>{camera.target[0] + camera.distance * cp * std::sin(camera.yaw),
                             camera.target[1] + camera.distance * sp,
                             camera.target[2] + camera.distance * cp * std::cos(camera.yaw)};
  const float aspect = height > 0 ? float(width) / float(height) : 1.f;
  viewProjection_ = camera.fixed
      ? multiply(perspective(camera.fovy, aspect, 20.f, 60000.f), lookAt(eye, camera.target, camera.up))
      : multiply(perspective(0.8f, aspect, std::max(10.f, camera.distance * 0.01f), camera.distance * 20 + 20000),
                 lookAt(eye, camera.target));
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LEQUAL);
  glDisable(GL_CULL_FACE);
  // (host check, 10.12.2026) STUDIO_CULL=back|front: one side culled as the game's GX does, to see holes a model
  // with turned triangles shows in the game and not here (both sides drawn)
  if (const char *cull = std::getenv("STUDIO_CULL")) {
    glEnable(GL_CULL_FACE);
    glCullFace(std::string(cull) == "front" ? GL_FRONT : GL_BACK);
  }
  // the model (and the partner)
  auto drawModel = [&](const Viewer &v, unsigned vao, unsigned pos, unsigned nrm, const std::vector<unsigned> &tex) {
    if (!v.hasModel() || v.positions().empty()) return;
    glUseProgram(meshProgram_);
    glUniformMatrix4fv(glGetUniformLocation(meshProgram_, "viewProjection"), 1, GL_FALSE, viewProjection_.data());
    // the light from over the viewer's shoulder
    std::array<float, 3> l{eye[0] - camera.target[0] + 600, eye[1] - camera.target[1] + 1500,
                           eye[2] - camera.target[2]};
    const float ll = std::max(1e-3f, std::sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]));
    glUniform3f(glGetUniformLocation(meshProgram_, "light"), l[0] / ll, l[1] / ll, l[2] / ll);
    glUniform1i(glGetUniformLocation(meshProgram_, "image"), 0);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, pos);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.positions().size() * sizeof(float)), v.positions().data(),
                 GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, nrm);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.normals().size() * sizeof(float)), v.normals().data(), GL_STREAM_DRAW);
    glActiveTexture(GL_TEXTURE0);
    const GLint texturedAt = glGetUniformLocation(meshProgram_, "textured"),
                alphaAt = glGetUniformLocation(meshProgram_, "alphaTest"),
                highlightAt = glGetUniformLocation(meshProgram_, "highlight");
    for (const auto &d : v.draws()) {
      if (v.isHidden(d)) continue;
      const bool t = options.textured && d.texture >= 0 && std::size_t(d.texture) < tex.size() &&
                     tex[std::size_t(d.texture)];
      glUniform1i(texturedAt, t ? 1 : 0);
      glUniform1i(alphaAt, d.alphaTest ? 1 : 0);
      glUniform1i(highlightAt, v.highlighted(d) ? 1 : 0);
      if (t) glBindTexture(GL_TEXTURE_2D, tex[std::size_t(d.texture)]);
      if ((d.first + d.count) * 3 <= v.positions().size() / 3)
        glDrawArrays(GL_TRIANGLES, GLint(d.first * 3), GLsizei(d.count * 3));
    }
  };
  drawModel(viewer, meshVao_, positionBuffer_, normalBuffer_, textures_);
  if (partner) drawModel(*partner, partnerVao_, partnerPosition_, partnerNormal_, partnerTextures_);
  // the grid, the axes, the skeleton
  std::vector<float> lines, tris;
  const float floorY = viewer.hasModel() ? viewer.restMinimum()[1] : 0.f;
  if (options.grid) {
    const float step = 250.f, half = 3000.f;
    for (float v = -half; v <= half + 1; v += step) {
      const bool major = std::fmod(std::fabs(v) + 1, 1000.f) < 2.f;
      const std::array<float, 4> c = major ? std::array<float, 4>{0.42f, 0.44f, 0.5f, 1}
                                           : std::array<float, 4>{0.24f, 0.25f, 0.29f, 1};
      pushLine(lines, {v, floorY, -half}, {v, floorY, half}, c);
      pushLine(lines, {-half, floorY, v}, {half, floorY, v}, c);
    }
  }
  if (options.axes) {
    pushLine(lines, {0, floorY + 1, 0}, {1000, floorY + 1, 0}, {0.95f, 0.3f, 0.3f, 1});   // X red
    pushLine(lines, {0, floorY + 1, 0}, {0, floorY + 1000, 0}, {0.4f, 0.9f, 0.4f, 1});   // Y green
    pushLine(lines, {0, floorY + 1, 0}, {0, floorY + 1, 1000}, {0.35f, 0.55f, 1.f, 1});  // Z blue
  }
  lines.insert(lines.end(), options.extraLines.begin(), options.extraLines.end());
  const std::size_t worldLines = lines.size();
  if (options.skeleton && viewer.hasModel()) {
    const auto &j = viewer.joints();
    const auto &p = viewer.parents();
    for (std::size_t i = 0; i < j.size() && i < p.size(); ++i)
      if (p[i] != 255 && p[i] < j.size()) pushLine(lines, j[p[i]], j[i], {1.f, 0.78f, 0.25f, 1});
  }
  // the editor's handles and gizmo (over the model as the bones)
  if (!options.handles.empty()) {
    std::array<float, 3> f{camera.target[0] - eye[0], camera.target[1] - eye[1], camera.target[2] - eye[2]};
    const float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (auto &v : f) v /= fl;
    std::array<float, 3> r{-f[2], 0, f[0]};
    const float rl = std::max(1e-6f, std::sqrt(r[0] * r[0] + r[2] * r[2]));
    r = {r[0] / rl, 0, r[2] / rl};
    const std::array<float, 3> u{r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    auto ring = [&](const std::array<float, 3> &c, const std::array<float, 3> &a, const std::array<float, 3> &b,
                    float radius, const std::array<float, 4> &col) {
      const int n = 24;
      for (int k = 0; k < n; ++k) {
        const float t0 = 6.2831853f * float(k) / n, t1 = 6.2831853f * float(k + 1) / n;
        std::array<float, 3> p0, p1;
        for (int i = 0; i < 3; ++i) {
          p0[i] = c[i] + radius * (std::cos(t0) * a[i] + std::sin(t0) * b[i]);
          p1[i] = c[i] + radius * (std::cos(t1) * a[i] + std::sin(t1) * b[i]);
        }
        pushLine(lines, p0, p1, col);
      }
    };
    // a cube (size: half its side) along the model's axes
    auto cube = [&](const std::array<float, 3> &m, float h, const std::array<float, 4> &col) {
      std::array<std::array<float, 3>, 8> v;
      for (int k = 0; k < 8; ++k)
        v[std::size_t(k)] = {m[0] + ((k & 1) ? h : -h), m[1] + ((k & 2) ? h : -h), m[2] + ((k & 4) ? h : -h)};
      static const int f[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
      for (int q = 0; q < 6; ++q) {
        const float shade = 0.65f + 0.07f * float(q);
        const std::array<float, 4> c2{col[0] * shade, col[1] * shade, col[2] * shade, 1};
        pushTriangle(tris, v[std::size_t(f[q][0])], v[std::size_t(f[q][1])], v[std::size_t(f[q][2])], c2);
        pushTriangle(tris, v[std::size_t(f[q][0])], v[std::size_t(f[q][2])], v[std::size_t(f[q][3])], c2);
      }
    };
    const float small = camera.distance * 0.009f;
    for (std::size_t i = 0; i < options.handles.size(); ++i) {
      const bool on = i < options.handleParts.size() && options.handleParts[i] == options.selected;
      ring(options.handles[i], r, u, on ? small * 1.8f : small,
           on ? std::array<float, 4>{1, 1, 1, 1} : std::array<float, 4>{0.35f, 0.85f, 1.f, 1});
      if (on && options.gizmo) {
        const auto &c = options.handles[i];
        const float g = GizmoSize(camera.distance);
        const std::array<float, 4> yellow{1.f, 0.85f, 0.1f, 1};
        const std::array<float, 4> base[3] = {{0.95f, 0.25f, 0.25f, 1}, {0.45f, 0.9f, 0.3f, 1}, {0.3f, 0.5f, 1.f, 1}};
        // toward the viewer from the joint
        std::array<float, 3> toEye{eye[0] - c[0], eye[1] - c[1], eye[2] - c[2]};
        const float te = std::sqrt(toEye[0] * toEye[0] + toEye[1] * toEye[1] + toEye[2] * toEye[2]);
        for (auto &v : toEye) v /= te;
        for (int a = 0; a < 3; ++a) {
          const auto &ax = options.gizmoAxes[std::size_t(a)];
          const auto col = a == options.activeAxis ? yellow : base[a];
          if (options.gizmo == 1) {
            // Unity's move tool: a shaft and a cone at its tip
            const std::array<float, 3> neck{c[0] + ax[0] * g * 0.78f, c[1] + ax[1] * g * 0.78f, c[2] + ax[2] * g * 0.78f};
            const std::array<float, 3> tip{c[0] + ax[0] * g, c[1] + ax[1] * g, c[2] + ax[2] * g};
            pushLine(lines, c, neck, col);
            // two directions across the axis
            std::array<float, 3> s1{ax[1] * toEye[2] - ax[2] * toEye[1], ax[2] * toEye[0] - ax[0] * toEye[2],
                                    ax[0] * toEye[1] - ax[1] * toEye[0]};
            float l1 = std::sqrt(s1[0] * s1[0] + s1[1] * s1[1] + s1[2] * s1[2]);
            if (l1 < 1e-4f) s1 = {1, 0, 0}, l1 = 1;
            for (auto &v : s1) v /= l1;
            const std::array<float, 3> s2{ax[1] * s1[2] - ax[2] * s1[1], ax[2] * s1[0] - ax[0] * s1[2],
                                          ax[0] * s1[1] - ax[1] * s1[0]};
            const float rc = g * 0.08f;
            const int n = 12;
            for (int k = 0; k < n; ++k) {
              const float t0 = 6.2831853f * float(k) / n, t1 = 6.2831853f * float(k + 1) / n;
              std::array<float, 3> p0, p1;
              for (int q = 0; q < 3; ++q) {
                p0[q] = neck[q] + rc * (std::cos(t0) * s1[q] + std::sin(t0) * s2[q]);
                p1[q] = neck[q] + rc * (std::cos(t1) * s1[q] + std::sin(t1) * s2[q]);
              }
              pushTriangle(tris, tip, p0, p1, col);
              pushTriangle(tris, neck, p1, p0, {col[0] * 0.6f, col[1] * 0.6f, col[2] * 0.6f, 1});
            }
          } else if (options.gizmo == 3) {
            // Unity's scale tool: a shaft and a cube at its tip
            const std::array<float, 3> tip{c[0] + ax[0] * g, c[1] + ax[1] * g, c[2] + ax[2] * g};
            pushLine(lines, c, tip, col);
            cube(tip, g * 0.07f, col);
          } else {
            // Unity's rotate tool: the ring around axis a on a sphere, its half toward the viewer
            const auto &b0 = options.gizmoAxes[std::size_t((a + 1) % 3)], &b1 = options.gizmoAxes[std::size_t((a + 2) % 3)];
            const int n = 48;
            for (int k = 0; k < n; ++k) {
              const float t0 = 6.2831853f * float(k) / n, t1 = 6.2831853f * float(k + 1) / n;
              std::array<float, 3> p0, p1, dm;
              for (int q = 0; q < 3; ++q) {
                p0[q] = c[q] + g * (std::cos(t0) * b0[q] + std::sin(t0) * b1[q]);
                p1[q] = c[q] + g * (std::cos(t1) * b0[q] + std::sin(t1) * b1[q]);
                dm[q] = (p0[q] + p1[q]) * 0.5f - c[q];
              }
              const bool front = dm[0] * toEye[0] + dm[1] * toEye[1] + dm[2] * toEye[2] >= -g * 0.02f;
              if (front) pushLine(lines, p0, p1, col);
            }
          }
        }
        if (options.gizmo == 3)  // the middle cube: all three axes at once
          cube(c, g * 0.09f, options.activeAxis == 3 ? yellow : std::array<float, 4>{0.85f, 0.85f, 0.85f, 1});
        if (options.gizmo == 2) {
          ring(c, r, u, g, {0.85f, 0.85f, 0.85f, 1});           // the sphere's outline
          ring(c, r, u, g * 1.15f, {0.55f, 0.55f, 0.55f, 1});  // the outer circle
        }
      }
    }
  }
  if (!lines.empty()) {
    glUseProgram(lineProgram_);
    glUniformMatrix4fv(glGetUniformLocation(lineProgram_, "viewProjection"), 1, GL_FALSE, viewProjection_.data());
    glBindVertexArray(lineVao_);
    glBindBuffer(GL_ARRAY_BUFFER, lineBuffer_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(lines.size() * sizeof(float)), lines.data(), GL_STREAM_DRAW);
    glLineWidth(1.f);
    glDrawArrays(GL_LINES, 0, GLsizei(worldLines / 7));
    if (lines.size() > worldLines) {
      glDisable(GL_DEPTH_TEST);  // the bones over the model
      glDrawArrays(GL_LINES, GLsizei(worldLines / 7), GLsizei((lines.size() - worldLines) / 7));
      glEnable(GL_DEPTH_TEST);
    }
  }
  if (!tris.empty()) {  // the gizmo's cones, over the model too
    glUseProgram(lineProgram_);
    glUniformMatrix4fv(glGetUniformLocation(lineProgram_, "viewProjection"), 1, GL_FALSE, viewProjection_.data());
    glBindVertexArray(lineVao_);
    glBindBuffer(GL_ARRAY_BUFFER, lineBuffer_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(tris.size() * sizeof(float)), tris.data(), GL_STREAM_DRAW);
    glDisable(GL_DEPTH_TEST);
    glDrawArrays(GL_TRIANGLES, 0, GLsizei(tris.size() / 7));
    glEnable(GL_DEPTH_TEST);
  }
  glBindVertexArray(0);
}

}  // namespace re4::studio
