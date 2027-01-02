// CubeEvil4 Studio's model editor on the host: room given back, pictures halved, heads of other outfits
// (cpp/studio_head.inc). Without arguments on archives made here (balls on a made-up skeleton, no game data); with
// files the same functions on them:
//   studio_head_check
//   studio_head_check head TARGET SOURCE OUT [TARGET_NAME SOURCE_NAME]
//   studio_head_check remove ARCHIVE OUT ENTRY TPL C,C...      studio_head_check tidy ARCHIVE OUT
//   studio_head_check half ARCHIVE OUT TPL IMAGE               studio_head_check sizes ARCHIVE
// (the converter's own source: the archives are made with its builders)
#include "studio_convert.cpp"
#include <sstream>
using namespace re4::studio::convert;

static int bad = 0;
using Set = std::set<unsigned>;
static const Set kNone0{0}, kOne1{1}, kTwo2{2};
#define CHECK(x, ...) do { if (!(x)) { ++bad; std::printf("FAILED line %d: %s ", __LINE__, #x); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static void setf(Bytes &b, std::size_t p, float f) { std::uint32_t u; std::memcpy(&u, &f, 4); set32(b, p, u); }

struct Skel { float headY; int bones; };
// bones 0 root, 1 hips .. 2 chest, 3 neck, 4 head, 5..25 under the chest, 26.. under the head (hair)
static Bytes skeletonBody(const Skel &s) {
  Bytes b(0x60 + std::size_t(s.bones) * 16 + 0x40, 0);
  set32(b, 0, 0x60), b[0x19] = std::uint8_t(s.bones), b[0x1B] = 1;
  const std::size_t parts = 0x60 + std::size_t(s.bones) * 16;
  set32(b, 0x1C, std::uint32_t(parts)), b[parts + 0xC] = 0;
  for (int i = 0; i < s.bones; ++i) {
    const std::size_t r = 0x60 + std::size_t(i) * 16;
    b[r] = std::uint8_t(i), b[r + 1] = i == 0 ? 0xFF : std::uint8_t(i <= 4 ? i - 1 : i < 26 ? 2 : 4);
    const float y = i == 1 ? 1000.f : i == 2 ? 300.f : i == 3 ? s.headY - 1400.f : i == 4 ? 100.f : i < 26 ? -10.f : 60.f;
    setf(b, r + 8, i == 0 ? 0.f : y);
  }
  return b;
}
static void ball(ReadBack &rb, unsigned colour, V3 c, double r, const Weight &w, int n = 12) {
  auto at = [&](int i, int j) { const double a = M_PI * i / n, h = 2 * M_PI * j / n; return V3{std::sin(a) * std::cos(h), std::cos(a), std::sin(a) * std::sin(h)}; };
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j)
      for (int half = 0; half < 2; ++half) {
        const V3 q[3] = {at(i, j), half ? at(i + 1, j + 1) : at(i + 1, j), half ? at(i, j + 1) : at(i + 1, j + 1)};
        std::array<unsigned, 3> t{};
        for (int k = 0; k < 3; ++k) {
          t[std::size_t(k)] = unsigned(rb.P.size());
          rb.P.push_back(c + q[k] * r), rb.N.push_back(q[k]), rb.uv.push_back({double(i) / n, double(j) / n}), rb.W.push_back(w);
        }
        rb.byMat[colour].push_back(t);
      }
}
static std::pair<Bytes, Bytes> picture(int side, int r, int g, int b, bool mips) {
  Rgba img;
  img.w = img.h = side, img.px.assign(std::size_t(side) * side * 4, 255);
  for (std::size_t q = 0; q < img.px.size(); q += 4) img.px[q] = std::uint8_t(r), img.px[q + 1] = std::uint8_t(g), img.px[q + 2] = std::uint8_t(b);
  Bytes hd(0x24, 0), data;
  hd[0] = std::uint8_t(side >> 8), hd[1] = std::uint8_t(side), hd[2] = hd[0], hd[3] = hd[1];
  set32(hd, 4, 0xE), set32(hd, 0xC, 1), set32(hd, 0x10, 1), set32(hd, 0x14, mips ? 5 : 1), set32(hd, 0x18, 1);
  int levels = 0;
  for (int s = side; s >= 8; s /= 2) {
    const Bytes l = encodeLevel(0xE, s == side ? img : resize(img, s, s));
    data.insert(data.end(), l.begin(), l.end()), ++levels;
    if (!mips) break;
  }
  hd[0x22] = std::uint8_t(levels - 1);
  return {hd, data};
}
static Bytes archiveOf(const std::map<int, Bytes> &e, int n) {
  std::vector<Bytes> entries(static_cast<std::size_t>(n));
  std::vector<std::array<std::uint8_t, 4>> types(static_cast<std::size_t>(n), std::array<std::uint8_t, 4>{});
  for (const auto &[i, b] : e) {
    entries[std::size_t(i)] = b;
    const bool tpl = be32(b, 0) == 0x0020AF30;
    types[std::size_t(i)] = {std::uint8_t(tpl ? 'T' : 'B'), std::uint8_t(tpl ? 'P' : 'I'), std::uint8_t(tpl ? 'L' : 'N'), 0};
  }
  const Bytes body = buildBody(entries, types);
  Bytes out(0x400, 0);
  set32(out, 0x20, 0), set32(out, 0x24, std::uint32_t(body.size())), set32(out, 0x2C, 0x400), set32(out, 0x40, 0xFFFFFFFFu);
  out.insert(out.end(), body.begin(), body.end());
  while (out.size() % 32) out.push_back(0);
  return out;
}
// a face: 30 shapes, each moving the corners above the middle of the ball `from` .. by k tenths of a millimetre
static void talk(ReadBack &rb, std::size_t from, double y) {
  rb.shapes.resize(30);
  for (std::size_t v = from; v < rb.P.size(); ++v)
    if (rb.P[v].y > y)
      for (std::size_t k = 0; k < 30; ++k) rb.shapes[k][unsigned(v)] = V3{0, 0.5 + 0.25 * double(k), -1};
}
// per shape: the corners it moves and the sum of how far
static std::vector<std::pair<std::size_t, double>> moves(const Bytes &data, std::size_t m) {
  std::vector<std::pair<std::size_t, double>> out;
  ReadBack rb;
  readBack(Archive(data, true).entry(m), nullptr, false, rb);
  std::set<unsigned> used;
  for (const auto &[c, l] : rb.byMat) for (const auto &t : l) used.insert(t.begin(), t.end());
  for (const auto &sh : rb.shapes) {
    out.push_back({0, 0});
    for (const auto &[v, d] : sh) if (used.count(v)) ++out.back().first, out.back().second += len(d);
  }
  return out;
}
static bool alike(const std::vector<std::pair<std::size_t, double>> &a, const std::vector<std::pair<std::size_t, double>> &b) {
  if (a.size() != b.size() || a.empty()) return false;
  for (std::size_t k = 0; k < a.size(); ++k)
    if (a[k].first != b[k].first || std::fabs(a[k].second - b[k].second) > 0.02 * (1 + a[k].second)) return false;
  return true;
}
static V3 headOf(const Skel &s) { return {0, double(s.headY), 0}; }

// Leon's kind: body 0 (shirt 0, trousers 1), head 2, hair 5, face 4, clothes 6; `onBody`: a converted skin, the head on the body
static Bytes leon(const Skel &s, int tone, bool onBody) {
  const Bytes sk = skeletonBody(s);
  std::map<int, Bytes> e;
  ReadBack body, head, hair, face, wear;
  ball(body, 0, {0, 1300, 0}, 200, {{2, 100}}), ball(body, 1, {0, 800, 0}, 180, {{1, 100}});
  const V3 h = headOf(s);
  if (onBody) {
    const std::size_t at = body.P.size();
    ball(body, 2, h + V3{0, 60, 0}, 100, {{4, 100}}, 14);
    talk(body, at, h.y + 60);
    ball(body, 2, h - V3{0, 60, 0}, 50, {{3, 70}, {4, 30}}, 8);   // the neck's skin, the same picture
    ball(body, 0, h - V3{0, 90, 0}, 70, {{3, 100}}, 8);           // a collar: the shirt's picture
  }
  const std::vector<std::pair<Bytes, Bytes>> clothes = {picture(256, tone, 0, 0, true), picture(128, 0, tone, 0, true), picture(256, 200, 150, tone, true)};
  const std::vector<std::pair<Bytes, Bytes>> heads = {picture(128, 220, 180, tone, true), picture(64, 90, 60, tone, false), picture(64, 20, 20, tone, false)};
  e[0] = modelOf(sk, body, 3), e[1] = buildTplFrom(clothes), e[3] = buildTplFrom(heads);
  ball(head, 0, h + V3{0, 60, 0}, 100, {{4, 100}}), ball(hair, 1, h + V3{0, 120, 0}, 80, {{30, 60}, {4, 40}}), ball(face, 2, h + V3{0, 60, 90}, 12, {{4, 100}}, 6);
  ball(wear, 2, {0, 1250, 0}, 230, {{2, 100}});
  e[2] = modelOf(sk, head, 3), e[5] = modelOf(sk, hair, 3), e[4] = modelOf(sk, face, 3), e[6] = modelOf(sk, wear, 3);
  if (onBody) for (int i : {2, 4, 5}) e[i] = emptyModel(e[i], 3, true);
  return archiveOf(e, 24);
}
// Ashley's kind (pl01): body 0, head 2 (palette 7), face 3 (palette 5), hair with the skirt 4, all on a smaller skeleton
static Bytes ashley(const Skel &s, int tone, bool withArms = false) {
  const Bytes sk = skeletonBody(s);
  std::map<int, Bytes> e;
  ReadBack body, head, face, hair, wear;
  const V3 h = headOf(s);
  ball(body, 0, {0, 1200, 0}, 180, {{2, 100}});
  ball(head, 0, h + V3{0, 50, 0}, 90, {{4, 100}}), ball(face, 0, h + V3{0, 50, 80}, 20, {{4, 100}}, 6);
  ball(hair, 1, h + V3{0, 90, 0}, 95, {{28, 50}, {4, 50}}), ball(hair, 2, {0, 850, 0}, 200, {{1, 100}});
  ball(wear, 0, {0, 1210, 0}, 190, {{2, 100}});
  if (withArms) {  // as the community's skins: the talking head in one model with the clothes, her own folded
    const std::size_t at = wear.P.size();
    ball(wear, 1, h + V3{0, 50, 0}, 90, {{4, 100}}, 14);
    talk(wear, at, h.y + 50);
  }
  e[0] = modelOf(sk, body, 3), e[2] = modelOf(sk, head, 1), e[3] = modelOf(sk, face, 1), e[4] = modelOf(sk, hair, 3), e[6] = modelOf(sk, wear, 3);
  e[1] = buildTplFrom({picture(128, tone, tone, 0, true), picture(128, 240, 220, tone, true), picture(128, 0, 90, tone, true)});
  e[5] = buildTplFrom({picture(64, tone, 9, 9, false)}), e[7] = buildTplFrom({picture(128, 230, 190, tone, true)});
  if (withArms) e[2] = emptyModel(e[2], 1, true), e[3] = emptyModel(e[3], 1, true);
  return archiveOf(e, 24);
}
// every drawing model reads back, its pictures are in its palette, its weights on bones it has
static std::map<std::size_t, std::size_t> sound(const Bytes &data, const std::map<std::size_t, std::size_t> &tplOf, const char *what) {
  std::map<std::size_t, std::size_t> tris;
  const Archive a(data, true);
  for (const auto &[m, t] : tplOf) {
    const Bytes b = a.entry(m);
    if (b.size() < 0x60) continue;
    ReadBack rb;
    readBack(b, nullptr, false, rb);
    const auto images = tplImages(a.entry(t));
    std::size_t n = 0;
    for (const auto &[c, l] : rb.byMat) {
      if (l.empty()) continue;
      n += l.size();
      CHECK(c < images.size(), "%s: model %zu draws picture %u of %zu", what, m, c, images.size());
      if (c < images.size()) CHECK(re4::DecodeTpl(a.entry(t), c).width > 8, "%s: model %zu draws an emptied picture %u", what, m, c);
    }
    for (const auto &w : rb.W) for (const auto &[bone, r] : w) CHECK(bone < int(b[0x19]), "%s: bone %d", what, bone);
    tris[m] = n;
  }
  return tris;
}
static V3 middle(const Bytes &data, std::size_t m) {
  const Archive a(data, true);
  ReadBack rb;
  readBack(a.entry(m), nullptr, false, rb);
  V3 s{};
  double n = 0;
  for (const auto &[c, l] : rb.byMat) for (const auto &t : l) for (unsigned v : t) s = s + rb.P[v], n += 1;
  return n ? s * (1 / n) : s;
}
static const std::map<std::size_t, std::size_t> kLeonTpl = {{0, 1}, {6, 1}, {2, 3}, {4, 3}, {5, 3}}, kAshTpl = {{0, 1}, {4, 1}, {6, 1}, {2, 7}, {3, 5}};

static Bytes slurp(const std::string &p) { std::ifstream in(p, std::ios::binary); return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); }
static int save(const char *p, bool ok, const Bytes &out, const std::string &log, const std::string &why) {
  std::printf("%s%s\n", log.c_str(), ok ? "" : why.c_str());
  if (ok) std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char *>(out.data()), long(out.size()));
  return ok ? 0 : 1;
}

int main(int argc, char **argv) {
  Bytes out;
  std::string log, why;
  const std::string cmd = argc > 1 ? argv[1] : "";
  if (cmd == "head" && argc >= 5) { const bool ok = HeadTake(slurp(argv[2]), argc > 5 ? argv[5] : argv[2], slurp(argv[3]), argc > 6 ? argv[6] : argv[3], out, log, &why); return save(argv[4], ok, out, log, why); }
  if (cmd == "onto" && argc >= 7) { const bool ok = OutfitOnto(slurp(argv[2]), argv[5], slurp(argv[3]), argv[6], out, log, &why); return save(argv[4], ok, out, log, why); }
  if (cmd == "legs2" && argc >= 5) { const bool ok = LegWeights(slurp(argv[2]), argv[4], out, log, &why); return save(argv[3], ok, out, log, why); }
  if (cmd == "tidy" && argc >= 4) { const bool ok = Tidy(slurp(argv[2]), argv[2], out, log, &why); return save(argv[3], ok, out, log, why); }
  if (cmd == "half" && argc >= 6) { const bool ok = PictureHalf(slurp(argv[2]), unsigned(atoi(argv[4])), unsigned(atoi(argv[5])), out, log, &why); return save(argv[3], ok, out, log, why); }
  if (cmd == "remove" && argc >= 7) {
    std::set<unsigned> c;
    std::stringstream ss(argv[6]);
    for (std::string x; std::getline(ss, x, ',');) c.insert(unsigned(atoi(x.c_str())));
    const bool ok = PieceRemove(slurp(argv[2]), argv[2], unsigned(atoi(argv[4])), unsigned(atoi(argv[5])), c, out, log, &why);
    return save(argv[3], ok, out, log, why);
  }
  if (cmd == "legs" && argc >= 8) { const bool ok = PieceLegs(slurp(argv[2]), unsigned(atoi(argv[4])), {unsigned(atoi(argv[5]))}, atof(argv[6]), atof(argv[7]), out, log, &why); return save(argv[3], ok, out, log, why); }
  if (cmd == "sizes" && argc >= 3) { for (const auto &s : SizeList(slurp(argv[2]))) std::printf("%zu entry %u image %d %ux%u\n", s.bytes, s.entry, s.image, s.width, s.height); return 0; }

  const Skel L{1660, 117}, L2{1660, 119}, A{1500, 100};
  const Bytes a = leon(L, 40, false), b = leon(L2, 90, false), skin = leon(L, 140, true), ash = ashley(A, 70), ash2 = ashley(A, 170);
  sound(a, kLeonTpl, "made"), sound(skin, kLeonTpl, "made skin"), sound(ash, kAshTpl, "made ashley");

  // a part taken off: its room back, the picture another model draws stays
  CHECK(PieceRemove(a, "pl00.drs", 0, 1, kOne1, out, log, &why), "%s", why.c_str());
  { const auto t = sound(out, kLeonTpl, "remove"); CHECK(t.at(0) == 288, "%zu", t.at(0)); const Archive x(out, true);
    CHECK(re4::DecodeTpl(x.entry(1), 1).width == 8, "its picture kept"); CHECK(re4::DecodeTpl(x.entry(1), 2).width == 256, "another's gone");
    CHECK(DataBytes(out) + 128 * 128 / 2 < DataBytes(a), "%zu of %zu", DataBytes(out), DataBytes(a));
    CHECK(x.entry(0).size() < Archive(a, true).entry(0).size(), "the corners stayed"); }
  // the whole of a model taken off, then a piece put there
  Bytes none, put;
  CHECK(PieceRemove(a, "pl00.drs", 6, 1, kTwo2, none, log, &why), "%s", why.c_str());
  CHECK(sound(none, kLeonTpl, "remove all").at(6) == 0, "still draws");
  { const Archive s(b, true); CHECK(PieceAdd(none, s.entry(6), s.entry(1), kTwo2, 6, 1, put, log, &why), "%s", why.c_str()); CHECK(sound(put, kLeonTpl, "put").at(6) == 288, "n"); }
  // parts emptied before (the Studio until now) cleared by Tidy; twice is once
  Bytes hid, tidy, again;
  CHECK(PieceHide(a, 0, kOne1, hid, log, &why) && Tidy(hid, "pl00.drs", tidy, log, &why) && Tidy(tidy, "pl00.drs", again, log, &why), "%s", why.c_str());
  CHECK(DataBytes(hid) == DataBytes(a) && DataBytes(tidy) < DataBytes(a) && again.size() == tidy.size(), "%zu %zu %zu", DataBytes(hid), DataBytes(tidy), again.size());
  CHECK(Tidy(a, "pl00.drs", out, log, &why) && out.size() <= a.size(), "n");
  sound(out, kLeonTpl, "tidy");
  // pictures halved: by the next level, by drawing it anew, down to the smallest
  CHECK(PictureHalf(a, 1, 0, out, log, &why), "%s", why.c_str());
  { const re4::Texture t = re4::DecodeTpl(Archive(out, true).entry(1), 0); CHECK(t.width == 128 && t.height == 128 && std::abs(int(t.rgba[0]) - 40) < 9, "%u %d", t.width, t.rgba[0]); CHECK(DataBytes(out) + 256 * 256 / 2 == DataBytes(a), "%zu", DataBytes(a) - DataBytes(out)); }
  CHECK(PictureHalf(a, 3, 1, out, log, &why) && (re4::DecodeTpl(Archive(out, true).entry(3), 1).width == 32) && PictureHalf(out, 3, 1, put, log, &why) && !PictureHalf(put, 3, 1, out, log, &why), "%s", why.c_str());
  CHECK(!SizeList(a).empty() && SizeList(a)[0].bytes >= SizeList(a).back().bytes, "n");

  // Leon's head from another Leon outfit: the models as they are
  log.clear();
  log.clear();
  CHECK(HeadTake(a, "pl00.drs", b, "pl08.drs", out, log, &why), "%s", why.c_str());
  { const Archive x(out, true), y(b, true), z(a, true); for (std::size_t i : std::vector<std::size_t>{2, 3, 4, 5}) CHECK(x.entry(i) == y.entry(i), "entry %zu", i); for (std::size_t i : std::vector<std::size_t>{0, 1, 6}) CHECK(x.entry(i) == z.entry(i), "entry %zu", i); CHECK(log.rfind("still", 0) != 0, "n"); sound(out, kLeonTpl, "leon to leon"); }
  // from a converted skin whose head is on its body, and onto one
  log.clear();
  log.clear();
  CHECK(HeadTake(a, "pl00.drs", skin, "pl00.drs", out, log, &why), "%s", why.c_str());
  { const auto t = sound(out, kLeonTpl, "skin to leon"); CHECK(t.at(0) == 576 && t.at(2) == 392 + 128 && t.at(4) == 0 && t.at(5) == 0, "%zu %zu", t.at(0), t.at(2)); CHECK(alike(moves(out, 2), moves(skin, 0)) && log.rfind("still", 0) != 0, "the face"); }
  log.clear();
  CHECK(HeadTake(skin, "pl00.drs", a, "pl00.drs", out, log, &why), "%s", why.c_str());
  { const auto t = sound(out, kLeonTpl, "leon to skin"), was = sound(skin, kLeonTpl, "skin"); CHECK(t.at(0) + 392 == was.at(0), "%zu of %zu", t.at(0), was.at(0)); CHECK(t.at(2) == 288 && t.at(5) == 288, "n"); }
  log.clear();
  CHECK(HeadTake(skin, "pl00.drs", leon(L, 200, true), "pl08.drs", out, log, &why), "%s", why.c_str());
  { const auto t = sound(out, kLeonTpl, "skin to skin"); CHECK(t.at(2) > 300, "n"); }
  // another character: onto this neck, this skeleton
  log.clear();
  CHECK(HeadTake(a, "pl00.drs", ash, "pl01.drs", out, log, &why), "%s", why.c_str());
  { const auto t = sound(out, kLeonTpl, "ashley to leon"); CHECK(t.at(2) == 288 + 72 && t.at(5) == 288, "%zu", t.at(2)); CHECK(std::fabs(middle(out, 2).y - 1660 - 50) < 25, "%f", middle(out, 2).y); CHECK(t.at(0) == 576, "n"); }
  log.clear();
  CHECK(HeadTake(ash, "pl01.drs", a, "pl00.drs", out, log, &why), "%s", why.c_str());
  { const auto t = sound(out, kAshTpl, "leon to ashley"); CHECK(t.at(4) == 576, "no hair beside the skirt: %zu", t.at(4)); CHECK(t.at(2) == 288 + 72, "%zu", t.at(2)); CHECK(std::fabs(middle(out, 2).y - 1500 - 60) < 30, "%f", middle(out, 2).y); }
  // Ashley's own kind: face models as they are, the hair changed beside the skirt
  log.clear();
  CHECK(HeadTake(ash, "pl01.drs", ash2, "pl05.drs", out, log, &why), "%s", why.c_str());
  { const auto t = sound(out, kAshTpl, "ashley to ashley"); CHECK(t.at(4) == 576, "%zu", t.at(4)); const Archive x(out, true), y(ash2, true); CHECK(x.entry(2) == y.entry(2) && x.entry(7) == y.entry(7), "n"); }
  // the community's Ashley: her talking head beside the clothes, her hair beside the skirt
  const Bytes alt = ashley(A, 120, true);
  log.clear();
  CHECK(HeadTake(ash, "pl01.drs", alt, "pl01.drs", out, log, &why), "%s", why.c_str());
  { const auto t = sound(out, kAshTpl, "alt to ashley"); CHECK(t.at(6) == 288 + 392 && t.at(4) == 576 && t.at(2) == 0 && t.at(3) == 0, "%zu %zu", t.at(6), t.at(4)); CHECK(alike(moves(out, 6), moves(alt, 6)), "the face"); CHECK(log.rfind("still", 0) != 0, "n"); }
  log.clear();
  CHECK(HeadTake(a, "pl00.drs", alt, "pl01.drs", out, log, &why), "%s", why.c_str());
  { const auto t = sound(out, kLeonTpl, "alt to leon"); CHECK(t.at(2) == 392 && t.at(5) == 288, "%zu %zu", t.at(2), t.at(5)); CHECK(alike(moves(out, 2), moves(alt, 6)), "the face"); }
  log.clear();
  CHECK(HeadTake(alt, "pl01.drs", ash, "pl01.drs", out, log, &why), "%s", why.c_str());
  { const auto t = sound(out, kAshTpl, "ashley to alt"); CHECK(t.at(6) == 288 && t.at(2) == 288, "%zu", t.at(6)); CHECK(moves(out, 6).empty(), "the clothes still carry a face"); }
  // a part of a talking model taken off or cut: the face stays alive
  CHECK(PieceRemove(alt, "pl01.drs", 6, 1, kNone0, out, log, &why) && alike(moves(out, 6), moves(alt, 6)), "%s", why.c_str());
  // a piece of another character (her clothes) on Leon's bones, and back to alike skeletons untouched
  { const Archive x(ash, true), y(a, true); bool moved = false;
    const Bytes fit = OntoSkeleton(x.entry(4), x.entry(0), y.entry(0), &moved);
    CHECK(moved && fit[0x19] == 117, "n");
    CHECK(PieceAdd(a, fit, x.entry(1), kTwo2, 6, 1, out, log, &why), "%s", why.c_str());
    CHECK(sound(out, kLeonTpl, "ashley's skirt on leon").at(6) == 576, "n");
    CHECK(OntoSkeleton(y.entry(6), y.entry(0), Archive(b, true).entry(0), &moved) == y.entry(6) && !moved, "n"); }
  // more corners than 16 bits count (a dense piece beside a talking head): all of it there, the face as before
  { ReadBack big; ball(big, 0, {0, 1250, 0}, 240, {{2, 100}}, 120); const Bytes dense = modelOf(skeletonBody(A), big, 1);
    const Bytes pal = buildTplFrom({picture(64, 9, 99, 9, false)});
    CHECK(PieceAdd(alt, dense, pal, kNone0, 6, 1, out, log, &why), "%s", why.c_str());
    CHECK(sound(out, kAshTpl, "dense").at(6) == 288 + 392 + 28800, "%zu", sound(out, kAshTpl, "dense").at(6));
    CHECK(alike(moves(out, 6), moves(alt, 6)), "the face");
    Bytes more; CHECK(!PieceAdd(out, dense, pal, kNone0, 6, 1, more, log, &why) && why.find("corners") != std::string::npos, "%s", why.c_str()); }
  // the whole outfit in the character's other archives: Ashley's second kind numbers hers apart
  {
    std::map<int, Bytes> e;
    const Archive d(ashley(A, 33), true);
    for (const auto &[to, from] : std::map<int, std::size_t>{{0, 0}, {1, 1}, {2, 2}, {3, 3}, {4, 7}, {5, 4}, {6, 6}, {7, 5}}) e[to] = d.entry(from);
    const Bytes partner = archiveOf(e, 24);
    const std::map<std::size_t, std::size_t> kPartner = {{0, 1}, {5, 1}, {6, 1}, {2, 4}, {3, 7}};
    log.clear();
    CHECK(OutfitOnto(alt, "pl01.drs", partner, "pl11.drs", out, log, &why), "%s", why.c_str());
    { const Archive x(out, true), y(alt, true);
      for (const auto &[to, from] : std::map<std::size_t, std::size_t>{{0, 0}, {1, 1}, {2, 2}, {3, 3}, {4, 7}, {5, 4}, {6, 6}, {7, 5}}) CHECK(x.entry(to) == y.entry(from), "entry %zu", to);
      CHECK(alike(moves(out, 6), moves(alt, 6)), "the face"); }
    Bytes back;
    CHECK(OutfitOnto(out, "pl11.drs", ash, "pl01.drs", back, log, &why) && Archive(back, true).entry(4) == Archive(alt, true).entry(4), "%s", why.c_str());
    // a body with more bones (the second outfit): built on them, the face as it was
    const Skel A2{1500, 112};
    CHECK(OutfitOnto(alt, "pl01.drs", ashley(A2, 20), "pl05.drs", out, log, &why), "%s", why.c_str());
    { const auto t = sound(out, kAshTpl, "onto more bones"), was = sound(alt, kAshTpl, "alt"); CHECK(t == was, "n"); CHECK(Archive(out, true).entry(0)[0x19] == 112, "n"); CHECK(alike(moves(out, 6), moves(alt, 6)), "the face"); }
    CHECK(OutfitOnto(ashley(A2, 20), "pl05.drs", ash, "pl01.drs", out, log, &why) && Archive(out, true).entry(4)[0x19] == 100, "%s", why.c_str());
    CHECK(OutfitOnto(skin, "pl00.drs", b, "pl08.drs", out, log, &why), "%s", why.c_str());
    { const auto t = sound(out, kLeonTpl, "leon onto pl08"); CHECK(t == sound(skin, kLeonTpl, "skin"), "n"); }
    CHECK(!OutfitOnto(ash, "pl01.drs", a, "pl00.drs", out, log, &why) && why.find("another character") != std::string::npos, "%s", why.c_str());
  }
  // skin hung on the hips down to the knee: onto the thigh; a second time nothing (the made skeleton with legs put on)
  {
    Bytes legs = Archive(ash, true).entry(0);
    auto bone = [&](int i, int parent, float x, float y) { const std::size_t r = 0x60 + std::size_t(i) * 16; legs[r + 1] = std::uint8_t(parent), setf(legs, r + 4, x), setf(legs, r + 8, y), setf(legs, r + 12, 0.f); };
    bone(17, 1, 0, 0), bone(18, 17, -80, -130), bone(19, 18, 0, -420), bone(20, 19, 0, -420), bone(21, 20, 0, -20);
    bone(22, 17, 80, -130), bone(23, 22, 0, -420), bone(24, 23, 0, -420), bone(25, 24, 0, -20);
    const auto bones = discSkeleton(legs);
    const V3 h = bones.at(18).at, n = bones.at(19).at, at{h.x, (h.y + n.y) * 0.5, h.z};
    ReadBack rb;
    ball(rb, 0, at, 40, {{17, 100}}), ball(rb, 0, {0, 1250, 0}, 100, {{2, 100}});
    auto e = allEntries(Archive(ash, true));
    e[0] = modelOf(legs, rb, 3);
    const Bytes torn = rebuilt(Archive(ash, true), e);
    CHECK(LegWeights(torn, "pl01.drs", out, log, &why), "%s", why.c_str());
    ReadBack now;
    readBack(Archive(out, true).entry(0), nullptr, false, now);
    std::size_t thigh = 0, hips = 0, chest = 0;
    for (std::size_t v = 0; v < now.P.size(); ++v)
      for (const auto &[b2, r] : now.W[v]) len(now.P[v] - at) < 45 ? (thigh += b2 == 18 && r >= 90, hips += b2 != 18) : chest += b2 != 2;
    CHECK(thigh > 20 && hips == 0 && chest == 0, "%zu on the thigh, %zu not, %zu of the chest", thigh, hips, chest);
    CHECK(sound(out, kAshTpl, "legs").at(0) == 576, "n");
    Bytes again;
    CHECK(LegWeights(out, "pl01.drs", again, log, &why) && again == out, "a second time");
  }
  // taken again and again it does not grow
  Bytes once = a, twice;
  log.clear();
  CHECK(HeadTake(a, "pl00.drs", skin, "pl00.drs", once, log, &why) && HeadTake(once, "pl00.drs", skin, "pl00.drs", twice, log, &why), "%s", why.c_str());
  CHECK(twice.size() < once.size() + 2048, "%zu after %zu", twice.size(), once.size());
  CHECK(!HeadTake(Bytes(64, 0), "x", a, "pl00.drs", out, log, &why), "n");
  std::printf(bad ? "%d checks failed\n" : "studio_head_check: all passed\n", bad);
  return bad != 0;
}
