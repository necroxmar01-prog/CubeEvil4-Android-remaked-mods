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

// a surface: triangles in the bind pose with their outward normals (by the corners' own normals)
struct Surface {
  std::vector<std::array<V, 3>> tris;
  std::vector<V> normals;
  std::vector<std::array<std::uint32_t, 3>> corners;  // the triangles' positions in their model
};
unsigned colourOf(const SkinnedModel &m, unsigned displayList) {
  return displayList < m.mesh.materialHeaders.size() ? m.mesh.materialHeaders[displayList][12] : 0xFF;
}
void addSurface(const SkinnedModel &m, const std::set<unsigned> &colours, Surface &s) {
  for (const auto &pr : m.mesh.primitives) {
    if (!colours.empty() && !colours.count(colourOf(m, pr.displayList))) continue;
    for (const auto &t : pr.triangles) {
      std::array<V, 3> q;
      std::array<std::uint32_t, 3> at{};
      V nsum{0, 0, 0};
      for (int k = 0; k < 3; ++k) {
        const auto &ref = pr.vertices.at(t[std::size_t(k)]);
        const auto &p = m.mesh.positions.at(ref.position);
        q[std::size_t(k)] = {p[0], p[1], p[2]};
        at[std::size_t(k)] = ref.position;
        if (ref.normal < m.mesh.normals.size()) {
          const auto &n = m.mesh.normals[ref.normal];
          nsum = add(nsum, V{n[0], n[1], n[2]});
        }
      }
      V n = cross(sub(q[1], q[0]), sub(q[2], q[0]));
      const double l = len(n);
      if (l < 1e-9) continue;
      n = mul(n, 1.0 / l);
      if (len(nsum) > 1e-9 && dot(n, nsum) < 0) n = mul(n, -1.0);
      s.tris.push_back(q), s.normals.push_back(n), s.corners.push_back(at);
    }
  }
}
// the triangles in cells of `reach`, for the nearest one to a point
struct Grid {
  const Surface &s;
  double cell;
  std::unordered_map<long, std::vector<std::uint32_t>> cells;
  static long key(long x, long y, long z) { return (x * 73856093L) ^ (y * 19349663L) ^ (z * 83492791L); }
  Grid(const Surface &surface, double reach) : s(surface), cell(std::max(10.0, reach)) {
    for (std::uint32_t t = 0; t < s.tris.size(); ++t) {
      V lo = s.tris[t][0], hi = s.tris[t][0];
      for (const auto &p : s.tris[t])
        for (std::size_t k = 0; k < 3; ++k) lo[k] = std::min(lo[k], p[k]), hi[k] = std::max(hi[k], p[k]);
      for (long x = long(std::floor(lo[0] / cell)); x <= long(std::floor(hi[0] / cell)); ++x)
        for (long y = long(std::floor(lo[1] / cell)); y <= long(std::floor(hi[1] / cell)); ++y)
          for (long z = long(std::floor(lo[2] / cell)); z <= long(std::floor(hi[2] / cell)); ++z) cells[key(x, y, z)].push_back(t);
    }
  }
  // the nearest triangle within `reach` (-1 none) and its closest point
  long nearest(V p, double reach, V &at) const {
    double best = reach;
    long bt = -1;
    const long cx = long(std::floor(p[0] / cell)), cy = long(std::floor(p[1] / cell)), cz = long(std::floor(p[2] / cell));
    for (long x = cx - 1; x <= cx + 1; ++x)
      for (long y = cy - 1; y <= cy + 1; ++y)
        for (long z = cz - 1; z <= cz + 1; ++z) {
          auto it = cells.find(key(x, y, z));
          if (it == cells.end()) continue;
          for (auto t : it->second) {
            const V q = closest(p, s.tris[t][0], s.tris[t][1], s.tris[t][2]);
            const double d = len(sub(p, q));
            if (d < best) best = d, bt = long(t), at = q;
          }
        }
    return bt;
  }
};
// each position's normal from the surface's faces round it (zero where none)
std::vector<V> pointNormals(const Surface &s, std::size_t n) {
  std::vector<V> out(n, V{0, 0, 0});
  for (std::size_t t = 0; t < s.tris.size(); ++t)
    for (auto k : s.corners[t])
      if (k < n) out[k] = add(out[k], s.normals[t]);
  for (auto &v : out) {
    const double l = len(v);
    if (l > 1e-9) v = mul(v, 1.0 / l);
  }
  return out;
}
// p lies over the face's inside (its nearest point on the face is the foot of the perpendicular, not on an edge)
bool overFace(V p, V q, V n) {
  const V d = sub(p, q);
  const double along = std::fabs(dot(d, n)), all = len(d);
  return all < 1e-6 || along >= 0.97 * all;
}
void writePosition(Bytes &out, std::size_t vtx, std::size_t i, double s, V np) {
  for (std::size_t k = 0; k < 3; ++k) {
    const long q = std::max(-32768L, std::min(32767L, std::lround(np[k] * s)));
    const unsigned u = unsigned(q) & 0xFFFF;
    out.at(vtx + i * 8 + k * 2) = std::uint8_t(u >> 8), out.at(vtx + i * 8 + k * 2 + 1) = std::uint8_t(u);
  }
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
    Surface surf;
    addSurface(cm, coverColours, surf);
    if (surf.tris.empty()) throw std::runtime_error("the cover has no triangles");
    const Grid grid(surf, reach);
    const auto &tris = surf.tris;
    const auto &normals = surf.normals;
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
      V bq{};
      const long bt = grid.nearest(p, reach, bq);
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

bool PushOver(const Bytes &archive, const Parts &cover, const std::vector<Parts> &under, double gap, double reach,
              Bytes &out, std::string &log, std::string *why) {
  try {
    const Entries e = entriesOf(archive);
    const Bytes cb = entryBytes(archive, e, cover.model);
    const SkinnedModel cm(cb);
    // what lies under: the surfaces of the other parts
    Surface surf;
    for (const auto &u : under) {
      if (u.model == cover.model) {
        addSurface(cm, u.colours, surf);
        continue;
      }
      const SkinnedModel um(entryBytes(archive, e, u.model));
      if (um.mesh.parts != cm.mesh.parts) throw std::runtime_error("the models are on other skeletons");
      addSurface(um, u.colours, surf);
    }
    if (surf.tris.empty()) throw std::runtime_error("nothing under it");
    const Grid grid(surf, reach);
    // the cover's points (not those the parts under share with it, in one model) and their neighbours
    const std::size_t np = cm.mesh.positions.size();
    std::vector<char> mine(np, 0);
    std::vector<std::vector<std::uint32_t>> next(np);
    for (const auto &pr : cm.mesh.primitives) {
      if (!cover.colours.empty() && !cover.colours.count(colourOf(cm, pr.displayList))) continue;
      for (const auto &t : pr.triangles) {
        std::array<std::uint32_t, 3> q{pr.vertices.at(t[0]).position, pr.vertices.at(t[1]).position, pr.vertices.at(t[2]).position};
        for (int a = 0; a < 3; ++a) {
          if (q[std::size_t(a)] >= np) continue;
          mine[q[std::size_t(a)]] = 1;
          for (int b = 0; b < 3; ++b)
            if (a != b && q[std::size_t(b)] < np) next[q[std::size_t(a)]].push_back(q[std::size_t(b)]);
        }
      }
    }
    for (const auto &u : under)
      if (u.model == cover.model)
        for (const auto &pr : cm.mesh.primitives) {
          if (!u.colours.empty() && !u.colours.count(colourOf(cm, pr.displayList))) continue;
          for (const auto &t : pr.triangles)
            for (auto c : t) {
              const auto i = pr.vertices.at(c).position;
              if (i < np) mine[i] = 0;
            }
        }
    // the piece's own surface and its points' normals: only what faces the same way is fitted (a sleeve's side is
    // not a chest; an arm held out beside a vest's opening does not push it)
    Surface own;
    addSurface(cm, cover.colours, own);
    const std::vector<V> ownNormal = pointNormals(own, np);
    const double most = std::min(reach, 45.0);  // at most this far each round
    // each point that lies under (or less than `gap` over) what is under it moved out along its surface
    std::vector<V> d(np, V{0, 0, 0});
    std::vector<char> fixed(np, 0);
    std::size_t moved = 0;
    double furthest = 0;
    for (std::size_t i = 0; i < np; ++i) {
      if (!mine[i]) continue;
      const auto &pp = cm.mesh.positions[i];
      const V p{pp[0], pp[1], pp[2]};
      V q{};
      const long t = grid.nearest(p, reach, q);
      if (t < 0) continue;
      const V n = surf.normals[std::size_t(t)];
      if (dot(n, ownNormal[i]) < 0.35 || !overFace(p, q, n)) continue;
      const double over = dot(sub(p, q), n);  // > 0: outside what is under it
      if (over >= gap || over < -reach) continue;
      d[i] = mul(n, std::min(most, gap - over));
      fixed[i] = 1;
      furthest = std::max(furthest, len(d[i]));
      ++moved;
    }
    // what is under it poking through the piece's faces between its points (a big flat face of a shirt over a round
    // chest): the face's corners moved out until it lies `gap` over it
    if (!own.tris.empty()) {
      const Grid faces(own, reach);
      auto through = [&](const SkinnedModel &um, const std::set<unsigned> &colours, bool sameModel) {
        Surface us;
        addSurface(um, colours, us);
        const std::vector<V> un = pointNormals(us, um.mesh.positions.size());
        std::vector<char> seen(um.mesh.positions.size(), 0);
        for (const auto &c3 : us.corners)
          for (auto i : c3) {
            if (i >= seen.size() || seen[i] || (sameModel && i < np && mine[i])) continue;
            seen[i] = 1;
            const auto &pp = um.mesh.positions[i];
            const V p{pp[0], pp[1], pp[2]};
            V q{};
            const long f = faces.nearest(p, reach, q);
            if (f < 0) continue;
            const V n = own.normals[std::size_t(f)];
            if (dot(n, un[i]) < 0.35 || !overFace(p, q, n)) continue;
            const double need = std::min(most, dot(sub(p, q), n) + gap);  // how far the face must go out
            if (need <= 0) continue;
            for (auto k : own.corners[std::size_t(f)]) {
              if (k >= np || !mine[k]) continue;
              const double has = dot(d[k], n);
              if (has < need) {
                if (!fixed[k]) ++moved;
                d[k] = add(d[k], mul(n, need - has)), fixed[k] = 1;
              }
            }
          }
      };
      for (const auto &u : under) {
        if (u.model == cover.model) {
          through(cm, u.colours, true);
          continue;
        }
        const SkinnedModel um(entryBytes(archive, e, u.model));
        through(um, u.colours, false);
      }
      for (std::size_t i = 0; i < np; ++i)  // no point further than a round allows
        if (len(d[i]) > most) d[i] = mul(d[i], most / len(d[i]));
      for (std::size_t i = 0; i < np; ++i) furthest = std::max(furthest, len(d[i]));
    }
    // the change fades over the points around (a few steps along the piece), so no fold where it ends
    for (int pass = 0; pass < 6; ++pass) {
      std::vector<V> nd = d;
      for (std::size_t i = 0; i < np; ++i) {
        if (!mine[i] || fixed[i] || next[i].empty()) continue;
        V sum{0, 0, 0};
        for (auto j : next[i]) sum = add(sum, d[j]);
        nd[i] = mul(sum, 0.85 / double(next[i].size()));
      }
      d.swap(nd);
    }
    out = archive;
    const std::size_t vtx = e.start[cover.model] + be32(cb, 0x30);
    const double s = std::ldexp(1.0, int(cb.at(0x28)));
    std::size_t faded = 0;
    for (std::size_t i = 0; i < np; ++i) {
      if (!mine[i] || len(d[i]) < 0.05) continue;
      const auto &pp = cm.mesh.positions[i];
      writePosition(out, vtx, i, s, add(V{pp[0], pp[1], pp[2]}, d[i]));
      if (!fixed[i]) ++faded;
    }
    char line[220];
    std::snprintf(line, sizeof line, "model %u over %zu parts under it: %zu positions moved out, up to %.0f mm, %zu around "
                  "them eased (%zu triangles under)\n", cover.model, under.size(), moved, furthest, faded, surf.tris.size());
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
  // the body's shape follows Leon's bones; a model on fewer of them (a hand: two) is only thickened and placed
  // (DevJunior, 11.12.2026: "no puedo mover las manos de lugar")
  const bool body = nj >= 25 && m.positionWeight.size() >= m.positions.size();
  if (!body && shape.thick == 0 && !shape.placed() && shape.smooth == 0 && shape.length == 0) return {};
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
  // the body's bone each bone goes with: itself up to 25, a bone of cloth, a coat or hair the one its chain hangs from
  // (before, a skirt or a coat's tails stayed where they were while the body under them grew)
  std::vector<int> body_(nj, -1);
  for (std::size_t b = 0; b < nj; ++b) {
    std::size_t at = b;
    for (int guard = 0; guard < 64 && at > 25 && m.jointParent[at] < at; ++guard) at = m.jointParent[at];
    body_[b] = at <= 25 ? int(at) : -1;
  }
  // the chest's front: measured by the shoulders' half width, so that it lies right on a broad and on a slight body
  const double half = (bone(13)[0] - bone(7)[0]) / 2;
  auto swell = [&](V p) -> double {
    if (shape.pecs == 1 || half < 1) return 0;
    const double y = (p[1] - ((bone(7)[1] + bone(13)[1]) / 2 - 0.70 * half)) / half;
    const double x = std::abs(p[0] - bone(2)[0]) / half - 0.47, x2 = x + 0.94;
    const double front = std::max(0.0, std::min(1.0, (p[2] - bone(2)[2]) / (0.35 * half)));
    const double up = y / (y > 0 ? 0.45 : 0.36);
    const double across = std::exp(-0.5 * (x / 0.30) * (x / 0.30)) + std::exp(-0.5 * (x2 / 0.30) * (x2 / 0.30));
    return (shape.pecs - 1) * 0.6 * half * across * std::exp(-0.5 * up * up) * front * front * (3 - 2 * front);
  };
  // the back of the hips, measured by the thighs' joints; cloth (a skirt, a coat's tails) hangs down from the fullest point
  const double hip = (bone(22)[0] - bone(18)[0]) / 2;
  auto swellBack = [&](V p, bool cloth) -> double {
    if (shape.glutes == 1 || hip < 1) return 0;
    const double y = (p[1] - (bone(18)[1] + bone(22)[1]) / 2) / hip;
    const double x = std::abs(p[0] - bone(17)[0]) / hip - 0.72, x2 = x + 1.44;
    const double back = std::max(0.0, std::min(1.0, (bone(18)[2] - p[2]) / (0.6 * hip)));
    const double up = y / (y > 0 ? 0.75 : cloth ? 3.5 : 0.62);
    const double across = std::exp(-0.5 * (x / 0.46) * (x / 0.46)) + std::exp(-0.5 * (x2 / 0.46) * (x2 / 0.46));
    return -(shape.glutes - 1) * 0.85 * hip * across * std::exp(-0.5 * up * up) * back * back * (3 - 2 * back);
  };
  auto change = [&](int bone_, V p) -> V {
    const int b = bone_ >= 0 && std::size_t(bone_) < body_.size() ? body_[std::size_t(bone_)] : -1;
    V d{0, 0, 0};
    double t = 0;
    const bool right = b >= 5 && b <= 10;
    const int up = right ? 7 : 13, el = right ? 8 : 14, wr = right ? 10 : 16;
    const double side = right ? -1.0 : 1.0;  // Leon's right arm lies at -x
    if ((b >= 0 && b <= 3) || b == 5 || b == 11) d[2] += swell(p);
    if (b == 0 || b == 1 || b == 17 || b == 18 || b == 22) d[2] += swellBack(p, bone_ > 25);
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
    } else if (b == 0 || b == 1) {
      const V ax = bone(1);
      d = add(d, V{(p[0] - ax[0]) * (shape.waist - 1), 0, (p[2] - ax[2]) * (shape.waist - 1)});
    } else if (b == 17) {
      const V ax = bone(17);
      d = add(d, V{(p[0] - ax[0]) * (shape.hips - 1), 0, (p[2] - ax[2]) * (shape.hips - 1)});
    } else if (b == 18 || b == 22) {  // a thigh: its top goes with the hips
      const V c = onSeg(p, bone(b), bone(b + 1), t), ax = bone(17);
      d = add(d, mul(sub(p, c), shape.legs - 1));
      d = add(d, V{(p[0] - ax[0]) * (shape.hips - 1) * (1 - t), 0, (p[2] - ax[2]) * (shape.hips - 1) * (1 - t)});
    } else if (b == 19 || b == 23) {  // a calf, its ends left to the knee and the ankle
      const V c = onSeg(p, bone(b), bone(b + 1), t);
      d = add(d, mul(sub(p, c), (shape.legs - 1) * (1 - t) * (1 - t) + (shape.calves - 1) * 4 * t * (1 - t)));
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
  // the positions the rest starts from: smoothed (Taubin: no shrinking) and lengthened
  std::vector<V> start(m.positions.size());
  for (std::size_t i = 0; i < start.size(); ++i) start[i] = {m.positions[i][0], m.positions[i][1], m.positions[i][2]};
  if (shape.smooth > 0) {
    std::vector<std::vector<unsigned>> next(start.size());
    std::map<std::pair<unsigned, unsigned>, int> edges;
    for (const auto &t : m.triangles) {
      if (t[0] >= take.size() || t[1] >= take.size() || t[2] >= take.size()) continue;
      if (!take[t[0]] || !take[t[1]] || !take[t[2]]) continue;
      for (int a = 0; a < 3; ++a) {
        const unsigned p = t[std::size_t(a)], q = t[std::size_t((a + 1) % 3)];
        next[p].push_back(q), next[q].push_back(p);
        ++edges[{std::min(p, q), std::max(p, q)}];
      }
    }
    std::vector<char> edge(start.size(), 0);
    for (const auto &[e, n] : edges)
      if (n == 1) edge[e.first] = edge[e.second] = 1;
    for (int round = 0; round < std::min(shape.smooth, 30); ++round)
      for (double k : {0.5, -0.53}) {
        std::vector<V> now = start;
        for (std::size_t i = 0; i < start.size(); ++i) {
          if (!take[i] || edge[i] || next[i].empty()) continue;
          V avg{0, 0, 0};
          for (auto j : next[i]) avg = add(avg, start[j]);
          avg = mul(avg, 1.0 / double(next[i].size()));
          now[i] = add(start[i], mul(sub(avg, start[i]), k));
        }
        start.swap(now);
      }
  }
  if (shape.length != 0) {
    double lo = 1e30, hi = -1e30;
    for (std::size_t i = 0; i < start.size(); ++i)
      if (take[i]) lo = std::min(lo, start[i][1]), hi = std::max(hi, start[i][1]);
    const double mid = (lo + hi) / 2;
    if (hi > lo)
      for (std::size_t i = 0; i < start.size(); ++i)
        if (take[i] && start[i][1] < mid) start[i][1] -= shape.length * (mid - start[i][1]) / (mid - lo);
  }
  const bool placed = shape.placed();
  V centre{0, 0, 0};
  if (placed) {
    const auto c = PartsCentre(m, only);
    centre = {c[0], c[1], c[2]};
  }
  std::vector<std::array<float, 3>> out = m.positions;
  for (std::size_t i = 0; i < m.positions.size(); ++i) {
    if (!take[i]) continue;
    const V p = start[i];
    V d{0, 0, 0};
    const unsigned wi = i < m.positionWeight.size() ? m.positionWeight[i] : ~0u;
    if (body && wi < m.weightCount.size())
      for (unsigned j = 0; j < m.weightCount[wi] && j < 3; ++j) d = add(d, mul(change(m.weightJoint[wi][j], p), m.weightRate[wi][j]));
    if (!pn.empty()) d = add(d, mul(pn[i], shape.thick));
    V q = add(p, d);
    if (placed) {
      const V r{(q[0] - centre[0]) * shape.size[0], (q[1] - centre[1]) * shape.size[1], (q[2] - centre[2]) * shape.size[2]};
      const auto &R = shape.turn;
      q = {centre[0] + shape.move[0] + R[0] * r[0] + R[1] * r[1] + R[2] * r[2],
           centre[1] + shape.move[1] + R[3] * r[0] + R[4] * r[1] + R[5] * r[2],
           centre[2] + shape.move[2] + R[6] * r[0] + R[7] * r[1] + R[8] * r[2]};
    }
    out[i] = {float(q[0]), float(q[1]), float(q[2])};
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

bool ApplyLayers(const Bytes &archive, const std::vector<Layer> &layers, bool grow, double gap, double reach,
                 Bytes &out, std::string &log, std::string *why) {
  try {
    std::set<int> levels;
    for (const auto &l : layers) levels.insert(l.level);
    if (levels.size() < 2) throw std::runtime_error("two layers at least");
    // the parts of a level (or of the levels below / above it), per model
    auto partsOf = [&](auto keep) {
      std::map<unsigned, std::set<unsigned>> by;
      for (const auto &l : layers)
        if (keep(l.level)) by[l.model].insert(l.colour);
      std::vector<Parts> r;
      for (auto &[m, cs] : by) r.push_back({m, cs});
      return r;
    };
    Bytes now = archive;
    if (grow) {
      for (int level : levels) {
        if (level == *levels.begin()) continue;
        const auto below = partsOf([&](int l) { return l < level; });
        // twice: the first round's eased points can still lie under a bulge
        for (int round = 0; round < 2; ++round)
          for (const auto &cover : partsOf([&](int l) { return l == level; })) {
            Bytes next;
            std::string w;
            if (!PushOver(now, cover, below, gap, reach, next, log, &w)) throw std::runtime_error(w);
            now = std::move(next);
          }
      }
    } else {
      for (auto it = levels.rbegin(); it != levels.rend(); ++it) {
        const int level = *it;
        if (level == *levels.rbegin()) continue;
        const auto above = partsOf([&](int l) { return l > level; });
        for (const auto &inner : partsOf([&](int l) { return l == level; }))
          for (const auto &cover : above) {
            Bytes next;
            std::string w;
            if (!PushUnder(now, inner.model, inner.colours, cover.model, cover.colours, gap, reach, next, log, &w)) {
              if (w.find("no triangles") != std::string::npos) continue;
              throw std::runtime_error(w);
            }
            now = std::move(next);
          }
      }
    }
    out = std::move(now);
    return true;
  } catch (const std::exception &x) {
    if (why) *why = x.what();
    return false;
  }
}

std::map<unsigned, int> PartRegions(const Bytes &model) {
  const SkinnedModel sm(model);
  const auto &js = sm.mesh.joints;
  // each bone's region by its chain up to the head (4) or a hand (10, 16)
  std::vector<int> region(js.size(), 0);
  for (std::size_t b = 0; b < js.size(); ++b) {
    std::size_t at = b;
    for (int guard = 0; guard < 64 && at < js.size(); ++guard) {
      if (at == 4) { region[b] = 1; break; }
      if (at == 10 || at == 16) { region[b] = 2; break; }
      if (js[at].parent >= at) break;
      at = js[at].parent;
    }
  }
  std::map<unsigned, std::array<double, 3>> share;
  for (const auto &pr : sm.mesh.primitives) {
    auto &sh = share[colourOf(sm, pr.displayList)];
    for (const auto &t : pr.triangles)
      for (auto c : t) {
        const auto i = pr.vertices.at(c).position;
        if (i >= sm.positionWeights.size() || sm.positionWeights[i] >= sm.weights.size()) continue;
        const auto &w = sm.weights[sm.positionWeights[i]];
        for (unsigned k = 0; k < w.count && k < 3; ++k)
          if (w.joints[k] < region.size()) sh[std::size_t(region[w.joints[k]])] += w.rates[k];
      }
  }
  std::map<unsigned, int> out;
  for (const auto &[c, sh] : share) {
    const double all = sh[0] + sh[1] + sh[2];
    out[c] = all <= 0 ? 0 : sh[1] >= 0.6 * all ? 1 : sh[2] >= 0.6 * all ? 2 : 0;
  }
  return out;
}

std::map<unsigned, int> PartPlaces(const Bytes &model) {
  const SkinnedModel sm(model);
  const auto &js = sm.mesh.joints;
  std::vector<int> place(js.size(), 0);
  for (std::size_t b = 0; b < js.size(); ++b) {
    std::size_t at = b;
    for (int guard = 0; guard < 64 && at > 25 && at < js.size() && js[at].parent < at; ++guard) at = js[at].parent;
    place[b] = at == 4 ? 1 : at == 10 || at == 16 ? 2 : at <= 3 ? 3 : at <= 15 ? 4 : at == 17 ? 5
               : at == 18 || at == 19 || at == 22 || at == 23 ? 6 : at <= 25 ? 7 : 0;
  }
  std::map<unsigned, std::array<double, 8>> share;
  for (const auto &pr : sm.mesh.primitives) {
    auto &sh = share[colourOf(sm, pr.displayList)];
    for (const auto &t : pr.triangles)
      for (auto c : t) {
        const auto i = pr.vertices.at(c).position;
        if (i >= sm.positionWeights.size() || sm.positionWeights[i] >= sm.weights.size()) continue;
        const auto &w = sm.weights[sm.positionWeights[i]];
        for (unsigned k = 0; k < w.count && k < 3; ++k)
          if (w.joints[k] < place.size()) sh[std::size_t(place[w.joints[k]])] += w.rates[k];
      }
  }
  std::map<unsigned, int> out;
  if (js.size() < 25) return out;  // a hand, a head of its own: its place has a name already
  for (const auto &[c, sh] : share) {
    double all = 0;
    for (double x : sh) all += x;
    if (all <= 0) continue;
    const double low = sh[5] + sh[6] + sh[7];
    out[c] = sh[1] >= 0.6 * all ? 1 : sh[2] >= 0.6 * all ? 2 : sh[4] + sh[2] >= 0.6 * all ? 4
             : low < 0.5 * all ? 3 : sh[7] >= 0.15 * all ? 7 : sh[5] >= 0.3 * all ? 5 : 6;
  }
  return out;
}

std::array<float, 3> PartsCentre(const SkinnedModelView &m, const std::set<unsigned> &only) {
  std::array<float, 3> lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
  bool any = false;
  for (std::size_t t = 0; t < m.triangles.size(); ++t) {
    if (!only.empty() && !only.count(m.triangleColour[t])) continue;
    for (auto k : m.triangles[t]) {
      if (k >= m.positions.size()) continue;
      for (std::size_t a = 0; a < 3; ++a) lo[a] = std::min(lo[a], m.positions[k][a]), hi[a] = std::max(hi[a], m.positions[k][a]);
      any = true;
    }
  }
  if (!any) return {0, 0, 0};
  return {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2};
}

}  // namespace re4::studio::pieces
