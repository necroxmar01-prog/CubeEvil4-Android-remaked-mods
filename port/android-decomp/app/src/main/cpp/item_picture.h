// A small picture of an item from its own model on the player's discs (SS/item/idmXXX.bin and .tpl, what the game shows when an item is
// examined), for the row of key items (core_mode.cpp keyBarBuild; DevJunior, 02.01.2027, the remake's way to use keys). Drawn here once
// into n x n colours, turned as the game's examine view turns it. Nothing of it is kept in a file.
#pragma once
#include "subscreen_data.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace re4 {

// n x n colours, 0xAARRGGBB, top row first; empty when there is nothing to draw
inline std::vector<std::uint32_t> ItemPicture(const OriginalItemModel &m, int n) {
  const auto &mesh = m.mesh;
  using V = std::array<float, 3>;
  V c{}, s{};
  for (int k = 0; k < 3; ++k) {
    const float a = m.rotationDegrees[std::size_t(k)] * 0.0174532925f;
    c[std::size_t(k)] = std::cos(a), s[std::size_t(k)] = std::sin(a);
  }
  auto turn = [&](V p) {  // about x, then y, then z
    p = {p[0], p[1] * c[0] - p[2] * s[0], p[1] * s[0] + p[2] * c[0]};
    p = {p[0] * c[1] + p[2] * s[1], p[1], -p[0] * s[1] + p[2] * c[1]};
    return V{p[0] * c[2] - p[1] * s[2], p[0] * s[2] + p[1] * c[2], p[2]};
  };
  std::vector<V> at(mesh.positions.size());
  float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
  for (std::size_t i = 0; i < at.size(); ++i) at[i] = turn(mesh.positions[i]);
  for (const auto &p : mesh.primitives)
    for (const auto &t : p.triangles)
      for (const auto v : t) {
        const std::size_t i = v < p.vertices.size() ? p.vertices[v].position : at.size();
        if (i >= at.size() || !std::isfinite(at[i][0] + at[i][1] + at[i][2])) return {};
        for (int k = 0; k < 2; ++k) lo[k] = std::min(lo[k], at[i][std::size_t(k)]), hi[k] = std::max(hi[k], at[i][std::size_t(k)]);
      }
  const float span = std::max(hi[0] - lo[0], hi[1] - lo[1]);
  if (!(span > 1e-6f) || n < 8 || n > 256) return {};
  const int big = n * 2;  // four samples a colour
  const float k = float(big) * 0.92f / span, mx = (lo[0] + hi[0]) * 0.5f, my = (lo[1] + hi[1]) * 0.5f;
  std::vector<float> depth(std::size_t(big) * std::size_t(big), -1e30f);
  std::vector<std::array<float, 4>> ink(depth.size(), std::array<float, 4>{});
  for (const auto &p : mesh.primitives) {
    const Texture *tex = nullptr;
    if (p.displayList < mesh.materialHeaders.size()) {
      const unsigned no = mesh.materialHeaders[p.displayList][12];
      if (no < m.textures.size() && m.textures[no].width && m.textures[no].rgba.size() >= std::size_t(m.textures[no].width) * m.textures[no].height * 4) tex = &m.textures[no];
    }
    for (const auto &t : p.triangles) {
      float x[3], y[3], z[3], u[3] = {}, v[3] = {}, light[3];
      for (std::size_t j = 0; j < 3; ++j) {
        const auto &r = p.vertices[t[j]];
        x[j] = (at[r.position][0] - mx) * k + float(big) * 0.5f, y[j] = float(big) * 0.5f - (at[r.position][1] - my) * k, z[j] = at[r.position][2];
        if (r.texcoord < mesh.texcoords.size()) u[j] = mesh.texcoords[r.texcoord][0], v[j] = mesh.texcoords[r.texcoord][1];
        V nrm = r.normal < mesh.normals.size() ? turn(mesh.normals[r.normal]) : V{0, 0, 1};
        const float l = std::sqrt(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
        light[j] = 0.5f + 0.75f * std::max(0.0f, l > 1e-6f ? (nrm[0] * -0.35f + nrm[1] * 0.45f + nrm[2] * 0.82f) / l : 1.0f);
      }
      const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
      if (!(std::fabs(area) > 1e-9f)) continue;
      const int x0 = std::max(0, int(std::floor(std::min({x[0], x[1], x[2]})))), x1 = std::min(big - 1, int(std::ceil(std::max({x[0], x[1], x[2]}))));
      const int y0 = std::max(0, int(std::floor(std::min({y[0], y[1], y[2]})))), y1 = std::min(big - 1, int(std::ceil(std::max({y[0], y[1], y[2]}))));
      for (int py = y0; py <= y1; ++py)
        for (int px = x0; px <= x1; ++px) {
          const float fx = float(px) + 0.5f, fy = float(py) + 0.5f;
          const float w1 = ((fx - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (fy - y[0])) / area;
          const float w2 = ((x[1] - x[0]) * (fy - y[0]) - (fx - x[0]) * (y[1] - y[0])) / area;
          const float w0 = 1.0f - w1 - w2;
          if (w0 < 0 || w1 < 0 || w2 < 0) continue;
          const std::size_t o = std::size_t(py) * std::size_t(big) + std::size_t(px);
          const float d = z[0] * w0 + z[1] * w1 + z[2] * w2;
          if (d <= depth[o]) continue;
          float rgb[3] = {0.7f, 0.7f, 0.7f};
          if (tex) {
            auto wrap = [](float f, unsigned size, unsigned mode) {
              if (!std::isfinite(f)) f = 0;
              if (mode == 0) f = std::min(1.0f, std::max(0.0f, f));
              else if (mode == 2) f = std::fabs(f - 2.0f * std::floor(f * 0.5f + 0.5f));
              else f -= std::floor(f);
              return std::min(size - 1, unsigned(f * float(size)));
            };
            const unsigned tx = wrap(u[0] * w0 + u[1] * w1 + u[2] * w2, tex->width, tex->wrapS), ty = wrap(v[0] * w0 + v[1] * w1 + v[2] * w2, tex->height, tex->wrapT);
            const std::uint8_t *q = &tex->rgba[(std::size_t(ty) * tex->width + tx) * 4];
            if (q[3] < 96) continue;
            for (int j = 0; j < 3; ++j) rgb[j] = float(q[j]) / 255.0f;
          }
          depth[o] = d;
          const float l = light[0] * w0 + light[1] * w1 + light[2] * w2;
          ink[o] = {std::min(1.0f, rgb[0] * l), std::min(1.0f, rgb[1] * l), std::min(1.0f, rgb[2] * l), 1.0f};
        }
    }
  }
  std::vector<std::uint32_t> out(std::size_t(n) * std::size_t(n));
  bool any = false;
  for (int y = 0; y < n; ++y)
    for (int x = 0; x < n; ++x) {
      float sum[4] = {};
      for (int j = 0; j < 4; ++j)
        for (int q = 0; q < 4; ++q) sum[q] += ink[std::size_t(y * 2 + j / 2) * std::size_t(big) + std::size_t(x * 2 + j % 2)][std::size_t(q)];
      if (sum[3] <= 0) continue;
      any = true;
      auto b = [&](int q) { return std::uint32_t(sum[q] / sum[3] * 255.0f + 0.5f); };
      out[std::size_t(y) * std::size_t(n) + std::size_t(x)] = std::uint32_t(sum[3] * 63.75f) << 24 | b(0) << 16 | b(1) << 8 | b(2);
    }
  return any ? out : std::vector<std::uint32_t>{};
}

// The path below `root` whatever the case of its names on this disc folder; "" when there is none
inline std::string AnyCasePath(const std::string &root, const std::string &below) {
  std::filesystem::path at(root);
  std::error_code no;
  for (const auto &part : std::filesystem::path(below)) {
    if (std::filesystem::exists(at / part, no)) {
      at /= part;
      continue;
    }
    bool found = false;
    for (std::filesystem::directory_iterator it(at, no), end; !no && it != end && !found; it.increment(no)) {
      const std::string a = it->path().filename().string(), b = part.string();
      if (a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); }))
        at = it->path(), found = true;
    }
    if (!found) return {};
  }
  return at.string();
}

}  // namespace re4
