// CubeEvil4 Studio's "keep under" on the host (cpp/studio_pieces.cpp PushUnder):
//   studio_under_check ARCHIVE OUT INNER COVER [DEPTH REACH] [INNER_COLOURS] [COVER_COLOURS]   (colours: C,C or -)
#include "studio_pieces.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
using namespace re4::studio::pieces;
static Bytes slurp(const std::string &p) {
  std::ifstream in(p, std::ios::binary);
  return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
static std::set<unsigned> list(const char *s) {
  std::set<unsigned> out;
  if (!s || s[0] == '-') return out;
  std::stringstream ss(s);
  for (std::string x; std::getline(ss, x, ',');) out.insert(unsigned(std::atoi(x.c_str())));
  return out;
}
int main(int argc, char **argv) {
  if (argc < 5) {
    std::fprintf(stderr, "usage: studio_under_check ARCHIVE OUT INNER COVER [DEPTH REACH] [INNER_COLOURS] [COVER_COLOURS]\n");
    return 2;
  }
  Bytes out;
  std::string log, why;
  const bool ok = PushUnder(slurp(argv[1]), unsigned(std::atoi(argv[3])), list(argc > 7 ? argv[7] : nullptr),
                            unsigned(std::atoi(argv[4])), list(argc > 8 ? argv[8] : nullptr),
                            argc > 5 ? std::atof(argv[5]) : 6.0, argc > 6 ? std::atof(argv[6]) : 40.0, out, log, &why);
  if (!ok) {
    std::printf("failed: %s\n", why.c_str());
    return 1;
  }
  std::printf("%s", log.c_str());
  std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char *>(out.data()), long(out.size()));
  return 0;
}
