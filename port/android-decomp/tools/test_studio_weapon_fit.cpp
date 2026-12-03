// CubeEvil4 Studio's weapon fit on the host (AdjustWeapon, cpp/studio_convert.cpp): a weapon archive's models moved,
// turned and sized in the hand, the extents of its first model before and after.
//   studio_weapon_fit WEPxx.drs OUT FORWARD UP SIDE PITCH YAW ROLL SIZE%
// g++ -O2 -std=c++17 -Iapp/src/main/cpp -o /tmp/studio_weapon_fit tools/test_studio_weapon_fit.cpp
//   app/src/main/cpp/studio_convert.cpp app/src/main/cpp/texture.cpp app/src/main/cpp/third_party/meshoptimizer/*.cpp -lz
#include "studio_convert.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
using namespace re4::studio::convert;
static Bytes slurp(const std::string &p) {
  std::ifstream in(p, std::ios::binary);
  return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
int main(int argc, char **argv) {
  if (argc < 10) {
    std::fprintf(stderr, "usage: studio_weapon_fit WEPxx.drs OUT FORWARD UP SIDE PITCH YAW ROLL SIZE%%\n");
    return 2;
  }
  WeaponFit f;
  for (int k = 0; k < 3; ++k) f.move[k] = std::atof(argv[3 + k]), f.turn[k] = std::atof(argv[6 + k]);
  f.scale = std::atof(argv[9]) / 100.0;
  std::string name = argv[1];
  if (auto slash = name.find_last_of("/\\"); slash != std::string::npos) name = name.substr(slash + 1);
  Bytes out;
  std::string log, why;
  std::vector<std::size_t> models;
  const bool ok = AdjustWeapon(slurp(argv[1]), name, f, out, log, &models, &why);
  std::fputs(log.c_str(), stdout);
  if (!ok) {
    std::fprintf(stderr, "failed: %s\n", why.c_str());
    return 1;
  }
  std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char *>(out.data()), long(out.size()));
  std::printf("models:");
  for (auto m : models) std::printf(" %zu", m);
  std::printf("\n");
  return 0;
}
