// A weapon's model into another weapon's archive on the host (WeaponTake, cpp/studio_convert.cpp):
//   studio_weapon_take DISC_WEPMM.drs MOD_WEPNN.drs OUT.drs
// g++ -O2 -std=c++17 -Iapp/src/main/cpp -o /tmp/studio_weapon_take tools/test_studio_weapon_take.cpp
//   app/src/main/cpp/studio_convert.cpp app/src/main/cpp/texture.cpp app/src/main/cpp/third_party/meshoptimizer/*.cpp -lz
#include "studio_convert.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
using namespace re4::studio::convert;
static Bytes slurp(const std::string &p) {
  std::ifstream in(p, std::ios::binary);
  return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
int main(int argc, char **argv) {
  if (argc < 4) {
    std::fprintf(stderr, "usage: studio_weapon_take DISC_WEPMM.drs MOD_WEPNN.drs OUT.drs\n");
    return 2;
  }
  std::string name = argv[1], log, why;
  if (auto slash = name.find_last_of("/\\"); slash != std::string::npos) name = name.substr(slash + 1);
  Bytes out;
  const bool ok = WeaponTake(slurp(argv[1]), name, slurp(argv[2]), out, log, &why);
  std::fputs(log.c_str(), stdout);
  if (!ok) {
    std::fprintf(stderr, "failed: %s\n", why.c_str());
    return 1;
  }
  std::ofstream(argv[3], std::ios::binary).write(reinterpret_cast<const char *>(out.data()), long(out.size()));
  return 0;
}
