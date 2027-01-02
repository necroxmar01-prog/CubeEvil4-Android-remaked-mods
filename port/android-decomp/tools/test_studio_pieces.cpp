// CubeEvil4 Studio's model editor pieces on the host (cpp/studio_convert.cpp PieceHide / PieceTake):
//   studio_pieces_check list ARCHIVE                         (its models and their parts by colour texture)
//   studio_pieces_check hide ARCHIVE OUT ENTRY C,C...        (those parts of the model emptied)
//   studio_pieces_check split ARCHIVE OUT ENTRY COLOUR TPL    (the piece taken apart into its separate surfaces)
//   studio_pieces_check paint ARCHIVE OUT TPL IMAGE
//   studio_pieces_check take TARGET SOURCE OUT SRC_ENTRY SRC_TPL INTO INTO_TPL [C,C...]
//   studio_pieces_check add  TARGET SOURCE OUT SRC_ENTRY SRC_TPL INTO INTO_TPL [C,C...]   (added to what is there)
//   studio_pieces_check arms TARGET SOURCE OUT SRC_ENTRY SRC_TPL INTO INTO_TPL [C,C...]   (only the piece's arms added)
//   studio_pieces_check cut  ARCHIVE OUT ENTRY FROM [C,C...]   (the arms beyond FROM cut: 0 shoulder, 1 elbow, 2 wrist)
//   studio_pieces_check neck ARCHIVE OUT ENTRY FROM [C,C...]   (only the neck kept: 0 chest, 1 neck, 2 head)
//   studio_pieces_check bullets ARCHIVE OUT INTO INTO_TPL COUNT SPACING HEIGHT SIZE
//   studio_pieces_check tshirt ARCHIVE OUT SRC_ENTRY SRC_COLOUR SRC_TPL INTO INTO_TPL VDEPTH
//                       [SKIN_ARCHIVE SKIN_ENTRY SKIN_TPL SKIN_COLOUR]   (the neck and V from that skin)
#include "studio_convert.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
using namespace re4::studio::convert;
static Bytes slurp(const std::string &p) {
  std::ifstream in(p, std::ios::binary);
  return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
static std::uint32_t be32(const Bytes &b, std::size_t p) {
  return std::uint32_t(b[p]) << 24 | std::uint32_t(b[p + 1]) << 16 | std::uint32_t(b[p + 2]) << 8 | b[p + 3];
}
// an entry of a disc archive as the viewer reads it
static Bytes entryOf(const Bytes &a, unsigned i) {
  const std::size_t body = be32(a, 0x2C);
  const std::uint32_t n = be32(a, body);
  std::size_t rel = be32(a, body + 4), len = be32(a, 0x24);
  if (rel < 16 + std::size_t(n) * 8 || rel >= len || rel % 32) rel = len;
  const std::size_t s = be32(a, body + 16 + i * 4), t = i + 1 < n ? be32(a, body + 16 + (i + 1) * 4) : rel;
  if (!s || t <= s) return {};
  return Bytes(a.begin() + long(body + s), a.begin() + long(body + t));
}
static std::set<unsigned> list(const char *s) {
  std::set<unsigned> out;
  std::stringstream ss(s);
  for (std::string x; std::getline(ss, x, ',');) out.insert(unsigned(std::atoi(x.c_str())));
  return out;
}
static int save(const char *path, bool ok, const Bytes &out, const std::string &log, const std::string &why) {
  if (!ok) {
    std::printf("failed: %s\n", why.c_str());
    return 1;
  }
  std::printf("%s%s: %zu bytes\n", log.c_str(), path, out.size());
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char *>(out.data()), long(out.size()));
  return 0;
}
int main(int argc, char **argv) {
  if (argc >= 3 && !std::strcmp(argv[1], "list")) {
    const Bytes a = slurp(argv[2]);
    const std::size_t body = be32(a, 0x2C);
    const std::uint32_t n = be32(a, body);
    for (std::uint32_t i = 0; i < n; ++i) {
      if (std::memcmp(&a[body + 16 + n * 4 + i * 4], "BIN", 3)) continue;
      const std::size_t at = be32(a, body + 16 + i * 4), stop = i + 1 < n ? be32(a, body + 16 + (i + 1) * 4) : at;
      if (!at || stop <= at) continue;
      const Bytes m(a.begin() + long(body + at), a.begin() + long(body + stop));
      std::printf("entry %u (%u bones):", i, unsigned(m.size() > 0x19 ? m[0x19] : 0));
      for (const auto &[c, k] : ModelColours(m)) std::printf(" %u×%u", c, k);
      std::printf("\n");
    }
    return 0;
  }
  Bytes out;
  std::string log, why;
  if (argc >= 6 && !std::strcmp(argv[1], "hide"))
    return save(argv[3], PieceHide(slurp(argv[2]), unsigned(std::atoi(argv[4])), list(argv[5]), out, log, &why), out,
                log, why);
  if (argc >= 7 && !std::strcmp(argv[1], "split"))
    return save(argv[3], PieceSplit(slurp(argv[2]), unsigned(std::atoi(argv[4])), unsigned(std::atoi(argv[5])),
                                    unsigned(std::atoi(argv[6])), out, log, &why), out, log, why);
  if (argc >= 6 && !std::strcmp(argv[1], "paint")) {  // that picture turned a third round the colours
    PaintEdit e;
    e.tpl = unsigned(std::atoi(argv[4])), e.image = unsigned(std::atoi(argv[5])), e.hue = 120;
    return save(argv[3], PaintSave(slurp(argv[2]), {e}, out, log, &why), out, log, why);
  }
  if (argc >= 9 && !std::strcmp(argv[1], "take")) {
    const Bytes src = slurp(argv[3]);
    return save(argv[4], PieceTake(slurp(argv[2]), entryOf(src, unsigned(std::atoi(argv[5]))),
                                   entryOf(src, unsigned(std::atoi(argv[6]))),
                                   argc > 9 ? list(argv[9]) : std::set<unsigned>{}, unsigned(std::atoi(argv[7])),
                                   unsigned(std::atoi(argv[8])), out, log, &why),
                out, log, why);
  }
  if (argc >= 9 && !std::strcmp(argv[1], "add")) {
    const Bytes src = slurp(argv[3]);
    return save(argv[4], PieceAdd(slurp(argv[2]), entryOf(src, unsigned(std::atoi(argv[5]))),
                                  entryOf(src, unsigned(std::atoi(argv[6]))),
                                  argc > 9 ? list(argv[9]) : std::set<unsigned>{}, unsigned(std::atoi(argv[7])),
                                  unsigned(std::atoi(argv[8])), out, log, &why),
                out, log, why);
  }
  if (argc >= 9 && !std::strcmp(argv[1], "arms")) {
    const Bytes src = slurp(argv[3]);
    return save(argv[4], PieceAdd(slurp(argv[2]), entryOf(src, unsigned(std::atoi(argv[5]))),
                                  entryOf(src, unsigned(std::atoi(argv[6]))),
                                  argc > 9 ? list(argv[9]) : std::set<unsigned>{}, unsigned(std::atoi(argv[7])),
                                  unsigned(std::atoi(argv[8])), out, log, &why, true),
                out, log, why);
  }
  if (argc >= 6 && !std::strcmp(argv[1], "cut"))
    return save(argv[3], PieceCut(slurp(argv[2]), unsigned(std::atoi(argv[4])), argc > 6 ? list(argv[6]) : std::set<unsigned>{},
                                  std::atof(argv[5]), out, log, &why),
                out, log, why);
  if (argc >= 6 && !std::strcmp(argv[1], "neck"))
    return save(argv[3], PieceNeck(slurp(argv[2]), unsigned(std::atoi(argv[4])), argc > 6 ? list(argv[6]) : std::set<unsigned>{},
                                   std::atof(argv[5]), out, log, &why),
                out, log, why);
  if (argc >= 10 && !std::strcmp(argv[1], "bullets"))
    return save(argv[3], AccessoryBullets(slurp(argv[2]), unsigned(std::atoi(argv[4])), unsigned(std::atoi(argv[5])),
                                          std::atoi(argv[6]), std::atof(argv[7]), std::atof(argv[8]), std::atof(argv[9]),
                                          out, log, &why),
                out, log, why);
  if (argc >= 10 && !std::strcmp(argv[1], "tshirt"))
  {
    Bytes skin, skinPal;
    int skinColour = -1;
    if (argc >= 14) {
      const Bytes k = slurp(argv[10]);
      skin = entryOf(k, unsigned(std::atoi(argv[11]))), skinPal = entryOf(k, unsigned(std::atoi(argv[12])));
      skinColour = std::atoi(argv[13]);
    }
    return save(argv[3], TShirtFrom(slurp(argv[2]), unsigned(std::atoi(argv[4])), unsigned(std::atoi(argv[5])),
                                    std::atoi(argv[6]), unsigned(std::atoi(argv[7])), unsigned(std::atoi(argv[8])),
                                    std::atof(argv[9]), out, log, &why, skin, skinPal, skinColour),
                out, log, why);
  }
  std::fprintf(stderr, "usage: see the head of tools/test_studio_pieces.cpp\n");
  return 2;
}
