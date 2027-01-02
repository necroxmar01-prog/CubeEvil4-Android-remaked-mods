// CubeEvil4 Studio's shape sliders and layers on the host (cpp/studio_pieces.cpp ShapeAdjust, ShapePositions,
// ApplyLayers):
//   studio_shape_check ARCHIVE OUT MODEL,MODEL arms forearms shoulders width chest waist legs [thick [COLOUR,COLOUR]]
//     [smooth [length [hips [calves [pecs [glutes]]]]]] (COLOUR "": all); also checks that the live view (ShapePositions) is what is written
//   studio_shape_check --layers ARCHIVE OUT LEVEL:MODEL:COLOUR,... [grow(0/1) gap reach]
//   studio_shape_check --regions ARCHIVE MODEL   (each part: 0 body, 1 head, 2 hands)
//   studio_shape_check --place ARCHIVE OUT MODEL COLOUR mx my mz sx sy sz turnY(degrees)
#include "studio_pieces.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
using namespace re4::studio::pieces;
static Bytes slurp(const std::string &p) {
  std::ifstream in(p, std::ios::binary);
  return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
static unsigned be32(const Bytes &b, std::size_t o) {
  return unsigned(b[o]) << 24 | unsigned(b[o + 1]) << 16 | unsigned(b[o + 2]) << 8 | b[o + 3];
}
static Bytes entry(const Bytes &a, unsigned i) {  // the archive's entry i (as in test_studio_pieces.cpp)
  const std::size_t body = be32(a, 0x2C);
  const std::uint32_t n = be32(a, body);
  std::size_t rel = be32(a, body + 4), len = be32(a, 0x24);
  if (rel < 16 + std::size_t(n) * 8 || rel >= len || rel % 32) rel = len;
  const std::size_t s = be32(a, body + 16 + i * 4), t = i + 1 < n ? be32(a, body + 16 + (i + 1) * 4) : rel;
  if (!s || t <= s) return {};
  return Bytes(a.begin() + long(body + s), a.begin() + long(body + t));
}
int main(int argc, char **argv) {
  std::string log, why;
  Bytes out;
  if (argc >= 5 && !std::strcmp(argv[1], "--layers")) {
    std::vector<Layer> ls;
    std::stringstream ss(argv[4]);
    for (std::string x; std::getline(ss, x, ',');) {
      unsigned l = 0, m = 0, c = 0;
      std::sscanf(x.c_str(), "%u:%u:%u", &l, &m, &c);
      ls.push_back({m, c, int(l)});
    }
    const bool grow = argc > 5 ? std::atoi(argv[5]) != 0 : true;
    const double gap = argc > 6 ? std::atof(argv[6]) : 4, reach = argc > 7 ? std::atof(argv[7]) : 40;
    if (!ApplyLayers(slurp(argv[2]), ls, grow, gap, reach, out, log, &why)) {
      std::printf("failed: %s\n", why.c_str());
      return 1;
    }
    std::printf("%s", log.c_str());
    std::ofstream(argv[3], std::ios::binary).write(reinterpret_cast<const char *>(out.data()), long(out.size()));
    return 0;
  }
  if (argc >= 4 && !std::strcmp(argv[1], "--regions")) {
    for (const auto &[c, r] : PartRegions(entry(slurp(argv[2]), unsigned(std::atoi(argv[3])))))
      std::printf("colour %u: %s\n", c, r == 1 ? "head" : r == 2 ? "hands" : "body");
    return 0;
  }
  if (argc >= 4 && !std::strcmp(argv[1], "--places")) {
    static const char *kPlace[] = {"?", "head", "hands", "torso", "arms", "hips", "legs", "feet"};
    for (const auto &[c, r] : PartPlaces(entry(slurp(argv[2]), unsigned(std::atoi(argv[3])))))
      std::printf("colour %u: %s\n", c, kPlace[r]);
    return 0;
  }
  if (argc >= 13 && !std::strcmp(argv[1], "--place")) {
    Shape s;
    for (int k = 0; k < 3; ++k) s.move[std::size_t(k)] = std::atof(argv[6 + k]), s.size[std::size_t(k)] = std::atof(argv[9 + k]);
    const double a = std::atof(argv[12]) * 3.14159265358979 / 180;
    s.turn = {std::cos(a), 0, std::sin(a), 0, 1, 0, -std::sin(a), 0, std::cos(a)};
    const unsigned m = unsigned(std::atoi(argv[4]));
    const std::set<unsigned> only{unsigned(std::atoi(argv[5]))};
    const Bytes in = slurp(argv[2]);
    if (!ShapeAdjust(in, {m}, s, out, log, &why, only)) {
      std::printf("failed: %s\n", why.c_str());
      return 1;
    }
    const auto v0 = ViewOf(entry(in, m)), v1 = ViewOf(entry(out, m));
    const auto c0 = PartsCentre(v0, only), c1 = PartsCentre(v1, only);
    std::printf("%scentre %.1f %.1f %.1f -> %.1f %.1f %.1f\n", log.c_str(), c0[0], c0[1], c0[2], c1[0], c1[1], c1[2]);
    std::ofstream(argv[3], std::ios::binary).write(reinterpret_cast<const char *>(out.data()), long(out.size()));
    return 0;
  }
  if (argc < 11) {
    std::fprintf(stderr, "usage: studio_shape_check ARCHIVE OUT MODELS arms forearms shoulders width chest waist legs "
                         "[thick [COLOURS]]\n       studio_shape_check --layers ARCHIVE OUT M:C,M:C... [depth reach]\n");
    return 2;
  }
  std::vector<unsigned> models;
  std::stringstream ss(argv[3]);
  for (std::string x; std::getline(ss, x, ',');) models.push_back(unsigned(std::atoi(x.c_str())));
  Shape s;
  s.arms = std::atof(argv[4]), s.forearms = std::atof(argv[5]), s.shoulders = std::atof(argv[6]),
  s.width = std::atof(argv[7]), s.chest = std::atof(argv[8]), s.waist = std::atof(argv[9]), s.legs = std::atof(argv[10]);
  if (argc > 11) s.thick = std::atof(argv[11]);
  if (argc > 13) s.smooth = std::atoi(argv[13]);
  if (argc > 14) s.length = std::atof(argv[14]);
  if (argc > 15) s.hips = std::atof(argv[15]);
  if (argc > 16) s.calves = std::atof(argv[16]);
  if (argc > 17) s.pecs = std::atof(argv[17]);
  if (argc > 18) s.glutes = std::atof(argv[18]);
  std::set<unsigned> only;
  if (argc > 12) {
    std::stringstream cs(argv[12]);
    for (std::string x; std::getline(cs, x, ',');) only.insert(unsigned(std::atoi(x.c_str())));
  }
  const Bytes in = slurp(argv[1]);
  if (!ShapeAdjust(in, models, s, out, log, &why, only)) {
    std::printf("failed: %s\n", why.c_str());
    return 1;
  }
  std::printf("%s", log.c_str());
  // the live view against what was written: the same up to the file's rounding
  for (unsigned m : models) {
    const Bytes after = entry(out, m);
    const SkinnedModelView v0 = ViewOf(entry(in, m)), v1 = ViewOf(after);
    const auto live = ShapePositions(v0, s, only);
    if (live.empty()) continue;
    const double step = std::ldexp(1.0, -int(after.at(0x28)));
    double worst = 0;
    std::size_t moved = 0;
    for (std::size_t i = 0; i < live.size(); ++i) {
      double d = 0, mv = 0;
      for (int k = 0; k < 3; ++k) {
        d = std::max(d, double(std::fabs(live[i][std::size_t(k)] - v1.positions[i][std::size_t(k)])));
        mv = std::max(mv, double(std::fabs(v0.positions[i][std::size_t(k)] - v1.positions[i][std::size_t(k)])));
      }
      worst = std::max(worst, d);
      if (mv > step) ++moved;
    }
    std::printf("model %u: live view against the file: worst %.3f (one step %.3f), %zu of %zu positions moved\n", m,
                worst, step, moved, live.size());
    if (worst > step * 0.51 + 0.01) {
      std::printf("FAILED: the live view is not what is written\n");
      return 1;
    }
  }
  std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char *>(out.data()), long(out.size()));
  return 0;
}
