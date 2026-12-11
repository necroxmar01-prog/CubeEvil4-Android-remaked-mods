// CubeEvil4 Studio's shape sliders on the host (cpp/studio_pieces.cpp ShapeAdjust):
//   studio_shape_check ARCHIVE OUT MODEL,MODEL arms forearms shoulders width chest waist legs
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
int main(int argc, char **argv) {
  if (argc < 11) {
    std::fprintf(stderr, "usage: studio_shape_check ARCHIVE OUT MODELS arms forearms shoulders width chest waist legs\n");
    return 2;
  }
  std::vector<unsigned> models;
  std::stringstream ss(argv[3]);
  for (std::string x; std::getline(ss, x, ',');) models.push_back(unsigned(std::atoi(x.c_str())));
  Shape s;
  s.arms = std::atof(argv[4]), s.forearms = std::atof(argv[5]), s.shoulders = std::atof(argv[6]),
  s.width = std::atof(argv[7]), s.chest = std::atof(argv[8]), s.waist = std::atof(argv[9]), s.legs = std::atof(argv[10]);
  Bytes out;
  std::string log, why;
  if (!ShapeAdjust(slurp(argv[1]), models, s, out, log, &why)) {
    std::printf("failed: %s\n", why.c_str());
    return 1;
  }
  std::printf("%s", log.c_str());
  std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char *>(out.data()), long(out.size()));
  return 0;
}
