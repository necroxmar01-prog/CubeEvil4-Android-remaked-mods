// CubeEvil4 Studio's model editor, the pieces' shapes (studio_pieces.h).
#include "studio_pieces.h"
#include "model_skin.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <unordered_map>

namespace re4::studio::pieces {
namespace {
using V = std::array<double, 3>;
V sub(V a, V b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V add(V a, V b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V mul(V a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
double dot(V a, V b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(V a, V b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double len(V a) { return std::sqrt(dot(a, a)); }
std::uint32_t be32(const Bytes &b, std::size_t p) {
  if (p + 4 > b.size()) throw std::runtime_error("the archive is cut short");
  return std::uint32_t(b[p]) << 24 | std::uint32_t(b[p + 1]) << 16 | std::uint32_t(b[p + 2]) << 8 | b[p + 3];
}

// the closest point of triangle abc to p (Ericson, Real-Time Collision Detection 5.1.5)
V closest(V p, V a, V b, V c) {
  const V ab = sub(b, a), ac = sub(c, a), ap = sub(p, a);
  const double d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0 && d2 <= 0) return a;
  const V bp = sub(p, b);
  const double d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0 && d4 <= d3) return b;
  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) return add(a, mul(ab, d1 / (d1 - d3)));
  const V cp = sub(p, c);
  const double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0 && d5 <= d6) return c;
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) return add(a, mul(ac, d2 / (d2 - d6)));
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return add(b, mul(sub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
  const double denom = 1.0 / (va + vb + vc);
  return add(a, add(mul(ab, vb * denom), mul(ac, vc * denom)));
}

struct Entries {
  std::size_t body = 0;
  std::vector<std::size_t> start, stop;  // within the file
};
Entries entriesOf(const Bytes &a) {
  Entries e;
  if (a.size() < 0x440 || be32(a, 0x20) != 0) throw std::runtime_error("not a disc archive");
  e.body = be32(a, 0x2C);
  const std::size_t len = be32(a, 0x24);
  const std::uint32_t n = be32(a, e.body);
  if (n == 0 || n > 4096) throw std::runtime_error("not a disc archive");
  std::size_t rel = be32(a, e.body + 4);
  if (rel < 16 + std::size_t(n) * 8 || rel >= len || rel % 32) rel = len;
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::size_t s = be32(a, e.body + 16 + i * 4);
    const std::size_t t = i + 1 < n ? be32(a, e.body + 16 + (i + 1) * 4) : rel;
    e.start.push_back(s ? e.body + s : 0), e.stop.push_back(s && t > s ? e.body + t : 0);
  }
  return e;
}
Bytes entryBytes(const Bytes &a, const Entries &e, unsigned i) {
  if (i >= e.start.size() || !e.start[i] || e.stop[i] <= e.start[i] || e.stop[i] > a.size())
    throw std::runtime_error("model " + std::to_string(i) + " is not in the archive");
  return Bytes(a.begin() + long(e.start[i]), a.begin() + long(e.stop[i]));
}
}  // namespace

bool PushUnder(const Bytes &archive, unsigned inner, const std::set<unsigned> &innerColours, unsigned cover,
               const std::set<unsigned> &coverColours, double depth, double reach, Bytes &out, std::string &log,
               std::string *why) {
  try {
    const Entries e = entriesOf(archive);
    const Bytes ib = entryBytes(archive, e, inner), cb = entryBytes(archive, e, cover);
    const SkinnedModel im(ib), cm(cb);
    if (im.mesh.parts != cm.mesh.parts) throw std::runtime_error("the two models are on other skeletons");
    // the cover's triangles (bind pose) with their outward normals (by the corners' own normals)
    std::vector<std::array<V, 3>> tris;
    std::vector<V> normals;
    for (const auto &pr : cm.mesh.primitives) {
      const unsigned colour = pr.displayList < cm.mesh.materialHeaders.size() ? cm.mesh.materialHeaders[pr.displayList][12] : 0xFF;
      if (!coverColours.empty() && !coverColours.count(colour)) continue;
      for (const auto &t : pr.triangles) {
        std::array<V, 3> q;
        V nsum{0, 0, 0};
        for (int k = 0; k < 3; ++k) {
          const auto &ref = pr.vertices.at(t[std::size_t(k)]);
          const auto &p = cm.mesh.positions.at(ref.position);
          q[std::size_t(k)] = {p[0], p[1], p[2]};
          if (ref.normal < cm.mesh.normals.size()) {
            const auto &n = cm.mesh.normals[ref.normal];
            nsum = add(nsum, V{n[0], n[1], n[2]});
          }
        }
        V n = cross(sub(q[1], q[0]), sub(q[2], q[0]));
        const double l = len(n);
        if (l < 1e-9) continue;
        n = mul(n, 1.0 / l);
        if (len(nsum) > 1e-9 && dot(n, nsum) < 0) n = mul(n, -1.0);
        tris.push_back(q), normals.push_back(n);
      }
    }
    if (tris.empty()) throw std::runtime_error("the cover has no triangles");
    // a grid of the triangles (cells of `reach`)
    const double cell = std::max(10.0, reach);
    auto key = [&](long x, long y, long z) { return (x * 73856093L) ^ (y * 19349663L) ^ (z * 83492791L); };
    std::unordered_map<long, std::vector<std::uint32_t>> grid;
    for (std::uint32_t t = 0; t < tris.size(); ++t) {
      V lo = tris[t][0], hi = tris[t][0];
      for (const auto &p : tris[t])
        for (int k = 0; k < 3; ++k) lo[std::size_t(k)] = std::min(lo[std::size_t(k)], p[std::size_t(k)]),
                                    hi[std::size_t(k)] = std::max(hi[std::size_t(k)], p[std::size_t(k)]);
      for (long x = long(std::floor(lo[0] / cell)); x <= long(std::floor(hi[0] / cell)); ++x)
        for (long y = long(std::floor(lo[1] / cell)); y <= long(std::floor(hi[1] / cell)); ++y)
          for (long z = long(std::floor(lo[2] / cell)); z <= long(std::floor(hi[2] / cell)); ++z) grid[key(x, y, z)].push_back(t);
    }
    // the inner parts' positions
    std::vector<char> mine(im.mesh.positions.size(), 0);
    for (const auto &pr : im.mesh.primitives) {
      const unsigned colour = pr.displayList < im.mesh.materialHeaders.size() ? im.mesh.materialHeaders[pr.displayList][12] : 0xFF;
      if (!innerColours.empty() && !innerColours.count(colour)) continue;
      for (const auto &t : pr.triangles)
        for (auto c : t) {
          const auto i = pr.vertices.at(c).position;
          if (i < mine.size()) mine[i] = 1;
        }
    }
    if (inner == cover)  // two layers of one model (a shirt and a jacket put on together): the cover's points stay
      for (const auto &pr : im.mesh.primitives) {
        const unsigned colour = pr.displayList < im.mesh.materialHeaders.size() ? im.mesh.materialHeaders[pr.displayList][12] : 0xFF;
        if (!coverColours.empty() && !coverColours.count(colour)) continue;
        for (const auto &t : pr.triangles)
          for (auto c : t) {
            const auto i = pr.vertices.at(c).position;
            if (i < mine.size()) mine[i] = 0;
          }
      }
    out = archive;
    const std::size_t vtx = e.start[inner] + be32(ib, 0x30);
    const unsigned shift = ib.at(0x28);
    const double s = std::ldexp(1.0, int(shift));
    std::size_t moved = 0;
    double most = 0;
    for (std::size_t i = 0; i < im.mesh.positions.size(); ++i) {
      if (!mine[i]) continue;
      const auto &pp = im.mesh.positions[i];
      const V p{pp[0], pp[1], pp[2]};
      double best = reach;
      long bt = -1;
      V bq{};
      const long cx = long(std::floor(p[0] / cell)), cy = long(std::floor(p[1] / cell)), cz = long(std::floor(p[2] / cell));
      for (long x = cx - 1; x <= cx + 1; ++x)
        for (long y = cy - 1; y <= cy + 1; ++y)
          for (long z = cz - 1; z <= cz + 1; ++z) {
            auto it = grid.find(key(x, y, z));
            if (it == grid.end()) continue;
            for (auto t : it->second) {
              const V q = closest(p, tris[t][0], tris[t][1], tris[t][2]);
              const double d = len(sub(p, q));
              if (d < best) best = d, bt = long(t), bq = q;
            }
          }
      if (bt < 0) continue;
      const V n = normals[std::size_t(bt)];
      const double above = dot(sub(p, bq), n);  // > 0: outside the cover
      if (above <= -depth) continue;
      const V np = sub(p, mul(n, above + depth));
      most = std::max(most, above + depth);
      for (int k = 0; k < 3; ++k) {
        const long q = std::max(-32768L, std::min(32767L, std::lround(np[std::size_t(k)] * s)));
        const unsigned u = unsigned(q) & 0xFFFF;
        out.at(vtx + i * 8 + std::size_t(k) * 2) = std::uint8_t(u >> 8), out.at(vtx + i * 8 + std::size_t(k) * 2 + 1) = std::uint8_t(u);
      }
      ++moved;
    }
    char line[200];
    std::snprintf(line, sizeof line, "model %u under model %u: %zu positions moved, up to %.0f mm (%zu triangles over them)\n",
                  inner, cover, moved, most, tris.size());
    log += line;
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

SkinnedModelView ViewOf(const Bytes &model) {
  const SkinnedModel sm(model);
  SkinnedModelView v;
  v.positions = sm.mesh.positions;
  for (const auto &j : sm.mesh.joints) {
    v.jointCenter.push_back({j.center[0], j.center[1], j.center[2]});
    v.jointParent.push_back(j.parent);
  }
  for (const auto &w : sm.weights) {
    std::array<int, 3> jt{0, 0, 0};
    std::array<float, 3> rt{0, 0, 0};
    for (unsigned k = 0; k < w.count && k < 3; ++k) jt[k] = int(w.joints[k]), rt[k] = w.rates[k];
    v.weightJoint.push_back(jt), v.weightRate.push_back(rt), v.weightCount.push_back(w.count);
  }
  for (auto pw : sm.positionWeights) v.positionWeight.push_back(pw);
  for (const auto &pr : sm.mesh.primitives) {
    const unsigned colour = pr.displayList < sm.mesh.materialHeaders.size() ? sm.mesh.materialHeaders[pr.displayList][12] : 0xFF;
    for (const auto &t : pr.triangles) {
      v.triangles.push_back({pr.vertices.at(t[0]).position, pr.vertices.at(t[1]).position, pr.vertices.at(t[2]).position});
      v.triangleColour.push_back(colour);
    }
  }
  return v;
}

std::vector<std::array<float, 3>> ShapePositions(const SkinnedModelView &m, const Shape &shape,
                                                 const std::set<unsigned> &only) {
  const std::size_t nj = m.jointCenter.size();
  if (nj < 25 || m.positionWeight.size() < m.positions.size()) return {};
  std::vector<V> J(nj, V{0, 0, 0});
  for (std::size_t b = 0; b < nj; ++b) {
    V at{m.jointCenter[b][0], m.jointCenter[b][1], m.jointCenter[b][2]};
    if (m.jointParent[b] < b) at = add(at, J[m.jointParent[b]]);
    J[b] = at;
  }
  auto bone = [&](int b) { return std::size_t(b) < J.size() ? J[std::size_t(b)] : V{0, 0, 0}; };
  auto onSeg = [](V p, V a, V b, double &t) {
    const V ab = sub(b, a);
    const double l2 = dot(ab, ab);
    t = l2 > 1e-9 ? std::max(0.0, std::min(1.0, dot(sub(p, a), ab) / l2)) : 0.0;
    return add(a, mul(ab, t));
  };
  auto change = [&](int b, V p) -> V {
    V d{0, 0, 0};
    double t = 0;
    const bool right = b >= 5 && b <= 10;
    const int up = right ? 7 : 13, el = right ? 8 : 14, wr = right ? 10 : 16;
    const double side = right ? -1.0 : 1.0;  // Leon's right arm lies at -x
    if (b == 5 || b == 11) {
      d = add(d, V{side * shape.width, shape.shoulders, 0});
    } else if (b == 6 || b == 7 || b == 12 || b == 13) {
      const V c = onSeg(p, bone(up), bone(el), t);
      d = add(d, mul(sub(p, c), shape.arms - 1));
      d = add(d, V{side * shape.width * (1 - t), shape.shoulders * (1 - t), 0});
    } else if (b == 8 || b == 9 || b == 14 || b == 15) {
      const V c = onSeg(p, bone(el), bone(wr), t);
      d = add(d, mul(sub(p, c), shape.forearms - 1));
    } else if (b == 2) {  // the chest (not the neck, 3: the head sits on it)
      const V ax = bone(2);
      d = add(d, V{(p[0] - ax[0]) * (shape.chest - 1), 0, (p[2] - ax[2]) * (shape.chest - 1)});
    } else if (b == 0 || b == 1 || b == 17) {
      const V ax = bone(1);
      d = add(d, V{(p[0] - ax[0]) * (shape.waist - 1), 0, (p[2] - ax[2]) * (shape.waist - 1)});
    } else if (b == 18 || b == 22 || b == 19 || b == 23) {
      const V c = onSeg(p, bone(b), bone(b + 1), t);
      d = add(d, mul(sub(p, c), shape.legs - 1));
    }
    return d;
  };
  // the surface's normals at the positions (for the thickness)
  std::vector<V> pn;
  if (shape.thick != 0) {
    pn.assign(m.positions.size(), V{0, 0, 0});
    std::vector<double> area(m.positions.size(), 0.0);
    for (const auto &t : m.triangles) {
      if (t[0] >= pn.size() || t[1] >= pn.size() || t[2] >= pn.size()) continue;
      const auto &a = m.positions[t[0]], &b = m.positions[t[1]], &c = m.positions[t[2]];
      const V n = cross(sub(V{b[0], b[1], b[2]}, V{a[0], a[1], a[2]}), sub(V{c[0], c[1], c[2]}, V{a[0], a[1], a[2]}));
      for (auto k : t) pn[k] = add(pn[k], n), area[k] += len(n);
    }
    for (std::size_t i = 0; i < pn.size(); ++i) {
      auto &n = pn[i];
      const double l = len(n);
      if (l > 0.3 * area[i] && l > 1e-9) {
        n = mul(n, 1.0 / l);
        continue;
      }
      // a sheet seen from both sides (a badge, a cape's two faces): its faces' directions cancel; away from its bone
      const unsigned wi = i < m.positionWeight.size() ? m.positionWeight[i] : ~0u;
      const V p{m.positions[i][0], m.positions[i][1], m.positions[i][2]};
      const V d = wi < m.weightCount.size() ? sub(p, bone(m.weightJoint[wi][0])) : V{0, 0, 0};
      const double dl = len(d);
      n = dl > 1e-6 ? mul(d, 1.0 / dl) : V{0, 0, 0};
    }
  }
  std::vector<char> take(m.positions.size(), only.empty() ? 1 : 0);
  if (!only.empty())
    for (std::size_t t = 0; t < m.triangles.size(); ++t)
      if (only.count(m.triangleColour[t]))
        for (auto k : m.triangles[t])
          if (k < take.size()) take[k] = 1;
  std::vector<std::array<float, 3>> out = m.positions;
  for (std::size_t i = 0; i < m.positions.size(); ++i) {
    if (!take[i]) continue;
    const unsigned wi = m.positionWeight[i];
    if (wi >= m.weightCount.size()) continue;
    const auto &pp = m.positions[i];
    const V p{pp[0], pp[1], pp[2]};
    V d{0, 0, 0};
    for (unsigned j = 0; j < m.weightCount[wi] && j < 3; ++j) d = add(d, mul(change(m.weightJoint[wi][j], p), m.weightRate[wi][j]));
    if (!pn.empty()) d = add(d, mul(pn[i], shape.thick));
    out[i] = {float(p[0] + d[0]), float(p[1] + d[1]), float(p[2] + d[2])};
  }
  return out;
}

bool ShapeAdjust(const Bytes &archive, const std::vector<unsigned> &models, const Shape &shape, Bytes &out,
                 std::string &log, std::string *why, const std::set<unsigned> &only) {
  try {
    const Entries e = entriesOf(archive);
    out = archive;
    std::size_t total = 0;
    for (unsigned entry : models) {
      const Bytes mb = entryBytes(archive, e, entry);
      const SkinnedModelView v = ViewOf(mb);
      const auto np = ShapePositions(v, shape, only);
      if (np.empty()) continue;
      const std::size_t vtx = e.start[entry] + be32(mb, 0x30);
      const double s = std::ldexp(1.0, int(mb.at(0x28)));
      std::size_t moved = 0;
      for (std::size_t i = 0; i < np.size(); ++i) {
        if (std::fabs(np[i][0] - v.positions[i][0]) + std::fabs(np[i][1] - v.positions[i][1]) +
                std::fabs(np[i][2] - v.positions[i][2]) < 0.01)
          continue;
        for (int k = 0; k < 3; ++k) {
          const long q = std::max(-32768L, std::min(32767L, std::lround(double(np[i][std::size_t(k)]) * s)));
          const unsigned u = unsigned(q) & 0xFFFF;
          out.at(vtx + i * 8 + std::size_t(k) * 2) = std::uint8_t(u >> 8), out.at(vtx + i * 8 + std::size_t(k) * 2 + 1) = std::uint8_t(u);
        }
        ++moved;
      }
      total += moved;
      char line[120];
      std::snprintf(line, sizeof line, "model %u: %zu positions reshaped\n", entry, moved);
      log += line;
    }
    if (!total) throw std::runtime_error("nothing to change (the sliders as they were, or no model on Leon's skeleton)");
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

bool ApplyLayers(const Bytes &archive, const std::vector<Layer> &bottomFirst, double depth, double reach, Bytes &out,
                 std::string &log, std::string *why) {
  try {
    if (bottomFirst.size() < 2) throw std::runtime_error("two layers at least");
    Bytes now = archive;
    for (std::size_t i = 0; i + 1 < bottomFirst.size(); ++i) {
      const auto &low = bottomFirst[i];
      // the covers: every layer above, gathered per model
      std::map<unsigned, std::set<unsigned>> covers;
      for (std::size_t j = i + 1; j < bottomFirst.size(); ++j) covers[bottomFirst[j].model].insert(bottomFirst[j].colour);
      for (const auto &[model, colours] : covers) {
        Bytes next;
        std::string w;
        if (!PushUnder(now, low.model, {low.colour}, model, colours, depth, reach, next, log, &w)) {
          if (w.find("no triangles") != std::string::npos) continue;
          throw std::runtime_error(w);
        }
        now = std::move(next);
      }
    }
    out = std::move(now);
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

}  // namespace re4::studio::pieces
