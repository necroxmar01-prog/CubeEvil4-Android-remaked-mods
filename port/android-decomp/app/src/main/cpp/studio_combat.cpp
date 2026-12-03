// CubeEvil4 Studio's Combat tab (studio_combat.h)
#include "studio_combat.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

namespace re4::studio {

namespace {

const float kPivot[3] = {0.f, 1490.f, 560.f};  // runtime/finisher_cam.cpp kPivot
const float kGameFov = 50.f;                    // the game camera's field of view the shot's zoom scales (degrees)

std::uint32_t be32(const std::vector<std::uint8_t> &b, std::size_t o) {
  return o + 4 <= b.size() ? std::uint32_t(b[o]) << 24 | std::uint32_t(b[o + 1]) << 16 | std::uint32_t(b[o + 2]) << 8 |
                                 b[o + 3]
                           : 0;
}

float bef(const std::vector<std::uint8_t> &b, std::size_t o) {
  const std::uint32_t u = be32(b, o);
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}

std::vector<std::uint8_t> readAll(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// the finishers' table of a finish.dat (runtime/finisher.cpp's reading): "" or why not
std::string readPairs(const std::vector<std::uint8_t> &b, std::vector<CombatPreview::Pair> &out) {
  out.clear();
  const std::uint32_t count = be32(b, 0);
  if (b.size() < 0x20 || count < 2 || count > 0x400 || 0x10 + std::size_t(count) * 8 > b.size())
    return "no finishers' archive (" + std::to_string(b.size()) + " bytes, " + std::to_string(b.size() >= 4 ? count : 0) +
           " entries)";
  const std::size_t fin = be32(b, 0x10);
  if (fin + 8 > b.size()) return "no finishers' table";
  const bool fin2 = std::memcmp(b.data() + fin, "FIN2", 4) == 0;
  if (!fin2 && std::memcmp(b.data() + fin, "FIN1", 4) != 0) return "no finishers' table";
  const std::uint32_t rec = fin2 ? 72 : 60, n = be32(b, fin + 4);
  if (n < 1 || n > 32 || fin + 8 + std::size_t(n) * rec > b.size()) return "a broken finishers' table";
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::size_t r = fin + 8 + std::size_t(i) * rec;
    CombatPreview::Pair p;
    p.kind = b[r];
    p.leon = unsigned(b[r + 8]) << 8 | b[r + 9];
    p.enemy = unsigned(b[r + 10]) << 8 | b[r + 11];
    p.leonEnd = unsigned(b[r + 16]) << 8 | b[r + 17];
    p.x = bef(b, r + 28), p.z = bef(b, r + 32), p.ang = bef(b, r + 36), p.heading = bef(b, r + 40);
    char name[17] = {};
    std::memcpy(name, b.data() + r + 44, 16);
    p.name = name;
    out.push_back(p);
  }
  return "";
}

void readTracks(const std::vector<std::uint8_t> &b, std::vector<CombatPreview::Track> &out) {
  out.clear();
  if (b.size() < 8 || std::memcmp(b.data(), "FCM1", 4) != 0) return;
  const std::uint32_t n = be32(b, 4);
  if (n < 1 || n > 32 || 8 + std::size_t(n) * 24 > b.size()) return;
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::size_t r = 8 + std::size_t(i) * 24;
    CombatPreview::Track t;
    char name[17] = {};
    std::memcpy(name, b.data() + r, 16);
    t.name = name;
    t.n = b[r + 16] << 8 | b[r + 17];
    t.last = b[r + 18] << 8 | b[r + 19];
    const std::uint32_t at = be32(b, r + 20);
    if (t.n < 2 || at + std::size_t(t.n) * 40 > b.size()) continue;
    for (int k = 0; k < t.n * 10; ++k) t.v.push_back(bef(b, at + std::size_t(k) * 4));
    out.push_back(std::move(t));
  }
}

// a vector of Leon's frame into the preview's world (root: his x, z, heading on that frame)
std::array<float, 3> leonToWorld(const float v[3], const std::array<float, 3> &root, bool place) {
  const float c = std::cos(root[2]), s = std::sin(root[2]);
  return {c * v[0] + s * v[2] + (place ? root[0] : 0.f), v[1], -s * v[0] + c * v[2] + (place ? root[1] : 0.f)};
}

void pushLine(std::vector<float> &out, const std::array<float, 3> &a, const std::array<float, 3> &b,
              const std::array<float, 4> &c) {
  out.insert(out.end(), {a[0], a[1], a[2], c[0], c[1], c[2], c[3], b[0], b[1], b[2], c[0], c[1], c[2], c[3]});
}

// a camera's frustum (its place, a short pyramid towards where it looks, 16:9)
void frustum(std::vector<float> &out, const std::array<float, 3> &eye, const std::array<float, 3> &look,
             const std::array<float, 3> &up0, float fovDeg, const std::array<float, 4> &col) {
  std::array<float, 3> f = look;
  float l = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
  if (l < 1e-5f) return;
  for (auto &v : f) v /= l;
  std::array<float, 3> r{f[1] * up0[2] - f[2] * up0[1], f[2] * up0[0] - f[0] * up0[2], f[0] * up0[1] - f[1] * up0[0]};
  l = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
  if (l < 1e-5f) r = {1, 0, 0}, l = 1;
  for (auto &v : r) v /= l;
  const std::array<float, 3> u{r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
  const float d = 260.f, hh = d * std::tan(fovDeg * 0.0087266f), hw = hh * 16.f / 9.f;
  std::array<float, 3> c[4];
  for (int k = 0; k < 4; ++k) {
    const float sx = (k == 0 || k == 3) ? -hw : hw, sy = k < 2 ? hh : -hh;
    for (std::size_t q = 0; q < 3; ++q) c[k][q] = eye[q] + f[q] * d + r[q] * sx + u[q] * sy;
  }
  for (int k = 0; k < 4; ++k) {
    pushLine(out, eye, c[k], col);
    pushLine(out, c[k], c[(k + 1) % 4], col);
  }
}

bool pickMotion(Viewer &v, unsigned entry, std::string *why) {
  const std::string tail = " #" + std::to_string(entry);
  for (int k = 0; k < v.motionCount(); ++k) {
    const std::string &n = v.motionName(k);
    if (n.size() >= tail.size() && n.compare(n.size() - tail.size(), tail.size(), tail) == 0) return v.setMotion(k, why);
  }
  if (why) *why = "its motion is not in the file";
  return false;
}

}  // namespace

std::string CombatPreview::open(Viewer &leon, const std::string &finish, const std::string &fincam,
                                const std::string &ganado, unsigned bin, int tpl, int head,
                                std::vector<std::string> *rows) {
  if (!leon.hasModel()) return "load Leon first";
  std::string why = readPairs(readAll(finish), pairs_);
  if (!why.empty()) return why;
  Archive a;
  if (!a.open(finish, &why, "finish.dat")) return why;
  auto partner = std::make_unique<Viewer>();
  Archive g;
  if (!g.open(ganado, &why, "em10.drs") || !partner->loadModel(g, bin, tpl, &why)) return "the Ganado: " + why;
  bool added = false;
  if (head >= 0) partner->togglePiece(g, unsigned(head), -1, &added, &why);  // no head: he plays without
  leon.clearMotions();
  leon.addMotions(a, &why);
  leon.setInPlace(false);
  partner->clearMotions();
  partner->addMotions(a, &why);
  partner->setInPlace(false);
  partner_ = std::move(partner);
  upload_ = true;
  readTracks(fincam.empty() ? std::vector<std::uint8_t>{} : readAll(fincam), tracks_);
  re4combat::defaults(&tune_);
  on_ = true;
  pair_ = -1;
  path_.clear();
  if (rows) {
    rows->clear();
    for (std::size_t i = 0; i < pairs_.size(); ++i)
      rows->push_back(std::to_string(i) + "\t" + pairs_[i].name + "\t" + std::to_string(pairs_[i].kind) + "\t" +
                      std::to_string(pairs_[i].leonEnd) + "\t" + (trackOf(pairs_[i].name) ? "1" : "0"));
  }
  return "";
}

std::string CombatPreview::select(Viewer &leon, int i) {
  if (!on_ || !partner_ || i < 0 || std::size_t(i) >= pairs_.size()) return "no such pair";
  std::string why;
  if (!pickMotion(leon, pairs_[std::size_t(i)].leon, &why)) return "Leon: " + why;
  if (!pickMotion(*partner_, pairs_[std::size_t(i)].enemy, &why)) return "the Ganado: " + why;
  pair_ = i;
  leonPath(leon);
  return "";
}

void CombatPreview::tune(const std::string &cfg) { re4combat::parse(cfg.c_str(), cfg.size(), &tune_); }

void CombatPreview::view(int view, int shot, int side) {
  view_ = view;
  shot_ = std::clamp(shot, 0, int(re4combat::kShots) - 1);
  side_ = side < 0 ? -1 : 1;
}

void CombatPreview::close(Viewer &leon) {
  if (!on_) return;
  on_ = false;
  pair_ = -1;
  partner_.reset();
  path_.clear();
  leon.setInPlace(true);
}

const CombatPreview::Track *CombatPreview::trackOf(const std::string &name) const {
  for (const auto &t : tracks_)
    if (t.name == name) return &t;
  return nullptr;
}

void CombatPreview::tunedPair(const Pair &p, float &x, float &z, float &heading) const {
  float ang = p.ang;
  x = p.x, z = p.z, heading = p.heading;
  re4combat::tunePair(re4combat::pairOf(&tune_, p.name.c_str()), &x, &z, &ang, &heading);
}

bool CombatPreview::pairStart(float &x, float &z, float &heading) const {
  if (pair_ < 0) return false;
  tunedPair(pairs_[std::size_t(pair_)], x, z, heading);
  return true;
}

// the finisher's camera at `frame` in the preview's world (the pair's start at the origin, Leon facing +z)
bool CombatPreview::trackCamera(const Track &t, float frame, std::array<float, 3> &eye, std::array<float, 3> &look,
                                std::array<float, 3> &up, float &fov) const {
  if (path_.empty() || t.v.size() < std::size_t(t.n) * 10) return false;
  frame = std::clamp(frame, 0.f, float(t.n - 1));
  const int i = int(frame), j = std::min(i + 1, t.n - 1);
  const float k = frame - float(i);
  float v[10];
  for (int q = 0; q < 10; ++q) {
    const float a = t.v[std::size_t(i * 10 + q)], b = t.v[std::size_t(j * 10 + q)];
    v[q] = a + (b - a) * k;
  }
  float pos[3] = {v[0], v[1], v[2]}, lk[3] = {v[3], v[4], v[5]};
  fov = v[9];
  re4combat::tuneCam(re4combat::camOf(&tune_, t.name.c_str()), kPivot, pos, lk, &fov);
  const auto &root = path_[std::min(path_.size() - 1, std::size_t(std::max(0.f, frame + 0.5f)))];
  const float u[3] = {v[6], v[7], v[8]};
  eye = leonToWorld(pos, root, true);
  look = leonToWorld(lk, root, false);
  up = leonToWorld(u, root, false);
  return true;
}

// the action shot at `frame` of `last` (runtime/finisher_cam.cpp kickCamera, anchored at the pair's start)
void CombatPreview::shotCamera(float frame, float last, std::array<float, 3> &eye, std::array<float, 3> &target,
                               float &fov) const {
  float x = 0, z = 900.f, h = 0;
  if (pair_ >= 0) tunedPair(pairs_[std::size_t(pair_)], x, z, h);
  const float mid[3] = {x * 0.5f, 1150.f, z * 0.5f};
  const float fl = std::sqrt(x * x + z * z);
  float fwd[3] = {0, 0, 1};
  if (fl > 100.f) fwd[0] = x / fl, fwd[2] = z / fl;
  const float side[3] = {fwd[2] * float(side_), 0.f, -fwd[0] * float(side_)};
  const re4combat::Shot &s = tune_.shots[shot_];
  const float t = last > 0 ? std::clamp(frame / last, 0.f, 1.f) : 0.f;
  float out[3];
  re4combat::shotPlace(s, mid, fwd, side, t, frame, last, out);
  eye = {out[0], out[1], out[2]};
  target = {mid[0], mid[1], mid[2]};
  fov = kGameFov * re4combat::shotZoom(s, frame, last);
}

bool CombatPreview::cameraAt(int view, float frame, float last, std::array<float, 3> &eye,
                             std::array<float, 3> &target, std::array<float, 3> &up, float &fov) const {
  if (pair_ < 0) return false;
  up = {0, 1, 0};
  if (view == 2) {
    shotCamera(frame, last, eye, target, fov);
    return true;
  }
  const Track *t = trackOf(pairs_[std::size_t(pair_)].name);
  std::array<float, 3> look;
  if (!t || !trackCamera(*t, frame, eye, look, up, fov)) return false;
  target = {eye[0] + look[0] * 1000.f, eye[1] + look[1] * 1000.f, eye[2] + look[2] * 1000.f};
  return true;
}

// Leon's root on each frame of the pair: his hips' travel on the floor and their heading against the first frame
// (the game moves his place and heading by the motion's root; the hips stand in for it here)
void CombatPreview::leonPath(Viewer &leon) {
  path_.clear();
  if (!leon.hasModel() || leon.motion() < 0 || !leon.bindJoints() || leon.bindJoints()->empty()) return;
  const auto bind = (*leon.bindJoints())[0].center;
  const int last = int(leon.motionLength());
  float yaw0 = 0;
  for (int f = 0; f <= last; ++f) {
    std::array<float, 3> r{0, 0, 0};
    leon.poseEdited(float(f), [&](std::vector<Matrix34> &b) {
      if (b.empty()) return;
      const float yaw = std::atan2(b[0][2], b[0][10]);
      if (f == 0) yaw0 = yaw;
      float d = yaw - yaw0;
      while (d > 3.1415927f) d -= 6.2831853f;
      while (d < -3.1415927f) d += 6.2831853f;
      r = {b[0][3] - bind[0], b[0][11] - bind[2], d};
    });
    path_.push_back(r);
  }
}

const Viewer *CombatPreview::prepare(Viewer &leon, float frame, GlView &gl, Camera &camera, ViewOptions &options) {
  if (!active()) return nullptr;
  if (upload_) {
    gl.uploadPartner(*partner_);
    upload_ = false;
  }
  // the Ganado where the pack (and its tuning) puts him: his motion's root from (x, z), turned by his heading
  float x, z, h;
  tunedPair(pairs_[std::size_t(pair_)], x, z, h);
  const float ch = std::cos(h), sh = std::sin(h);
  partner_->poseEdited(frame, [&](std::vector<Matrix34> &bones) {
    for (auto &b : bones) {
      Matrix34 o{};
      const float R[3][3] = {{ch, 0.f, sh}, {0.f, 1.f, 0.f}, {-sh, 0.f, ch}};
      for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 4; ++c)
          o[std::size_t(r * 4 + c)] = R[r][0] * b[std::size_t(c)] + R[r][1] * b[std::size_t(4 + c)] +
                                      R[r][2] * b[std::size_t(8 + c)];
      o[3] += x;
      o[11] += z;
      b = o;
    }
  });
  const float last = leon.motionLength();
  std::array<float, 3> eye, target, up;
  float fov = kGameFov;
  if (view_ != 0 && cameraAt(view_, frame, last, eye, target, up, fov)) {
    camera.fixed = true;
    camera.eye = eye;
    camera.target = target;
    camera.up = up;
    camera.fovy = fov * 0.017453293f;
    return partner_.get();
  }
  // the free view: the finisher camera's path (orange) and where it stands now (white); the action shot (blue)
  if (const Track *t = trackOf(pairs_[std::size_t(pair_)].name)) {
    std::array<float, 3> prev{}, look;
    for (int f = 0; f <= t->last && f < t->n; ++f) {
      if (!trackCamera(*t, float(f), eye, look, up, fov)) break;
      if (f) pushLine(options.extraLines, prev, eye, {1.f, 0.6f, 0.15f, 1});
      prev = eye;
    }
    if (trackCamera(*t, frame, eye, look, up, fov)) frustum(options.extraLines, eye, look, up, fov, {1, 1, 1, 1});
  }
  std::array<float, 3> prev{};
  for (int k = 0; k <= 24; ++k) {
    shotCamera(last * float(k) / 24.f, last, eye, target, fov);
    if (k) pushLine(options.extraLines, prev, eye, {0.35f, 0.8f, 1.f, 1});
    prev = eye;
  }
  shotCamera(frame, last, eye, target, fov);
  frustum(options.extraLines, eye, {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]}, {0, 1, 0}, fov,
          {0.6f, 0.9f, 1.f, 1});
  return partner_.get();
}

}  // namespace re4::studio
