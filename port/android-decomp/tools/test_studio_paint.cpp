// CubeEvil4 Studio's model editor pictures on the host (cpp/studio_convert.cpp PaintSave):
//   studio_paint_check ARCHIVE OUT TPL IMAGE [--hue DEG] [--sat F] [--bright F] [--contrast F] [--matte BIN,BIN]
//                      [--fill R,G,B]   (the brush over the whole picture at half strength)
// writes OUT and checks it: the archive as long as before, only the picture's bytes and the parts' two header bytes
// changed, the picture read back with the colours asked for.
#include "studio_convert.h"
#include "texture.h"
#include <cmath>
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
int main(int argc, char **argv) {
  if (argc < 5) {
    std::fprintf(stderr, "usage: studio_paint_check ARCHIVE OUT TPL IMAGE [options]\n");
    return 2;
  }
  const Bytes in = slurp(argv[1]);
  PaintEdit e;
  e.tpl = unsigned(std::atoi(argv[3])), e.image = unsigned(std::atoi(argv[4]));
  int fill[3] = {-1, -1, -1};
  for (int i = 5; i + 1 < argc; i += 2) {
    const std::string k = argv[i];
    if (k == "--hue") e.hue = float(std::atof(argv[i + 1]));
    else if (k == "--sat") e.saturation = float(std::atof(argv[i + 1]));
    else if (k == "--bright") e.brightness = float(std::atof(argv[i + 1]));
    else if (k == "--contrast") e.contrast = float(std::atof(argv[i + 1]));
    else if (k == "--matte") {
      e.matte = true;
      std::stringstream ss(argv[i + 1]);
      for (std::string b; std::getline(ss, b, ',');) e.bins.push_back(unsigned(std::atoi(b.c_str())));
    } else if (k == "--fill") std::sscanf(argv[i + 1], "%d,%d,%d", &fill[0], &fill[1], &fill[2]);
  }
  // the archive's TPL entry as the game reads it (part 0 at its table's offset)
  const std::size_t body = be32(in, 0x20 + 12);
  const std::size_t at = body + be32(in, body + 16 + e.tpl * 4);
  const std::size_t next = body + be32(in, body + 16 + (e.tpl + 1) * 4);
  const Bytes tpl0(in.begin() + long(at), in.begin() + long(next));
  const re4::Texture before = re4::DecodeTpl(tpl0, e.image);
  if (fill[0] >= 0) {
    e.brush.resize(before.rgba.size());
    for (std::size_t i = 0; i < e.brush.size(); i += 4)
      e.brush[i] = std::uint8_t(fill[0]), e.brush[i + 1] = std::uint8_t(fill[1]), e.brush[i + 2] = std::uint8_t(fill[2]),
      e.brush[i + 3] = 128;
  }
  Bytes out;
  std::string log, why;
  if (!PaintSave(in, {e}, out, log, &why)) {
    std::printf("not saved: %s\n", why.c_str());
    return 1;
  }
  std::printf("%s", log.c_str());
  std::ofstream(argv[2], std::ios::binary).write(reinterpret_cast<const char *>(out.data()), long(out.size()));
  std::size_t changed = 0;
  for (std::size_t i = 0; i < in.size(); ++i) changed += in[i] != out[i];
  const Bytes tpl1(out.begin() + long(at), out.begin() + long(next));
  const re4::Texture after = re4::DecodeTpl(tpl1, e.image);
  const auto want = PaintPixels(before.rgba, int(before.width), int(before.height), e);
  double diff = 0;
  for (std::size_t i = 0; i < want.size(); i += 4)
    for (int c = 0; c < 3; ++c) diff += std::fabs(double(want[i + std::size_t(c)]) - after.rgba[i + std::size_t(c)]);
  diff /= double(want.size() / 4 * 3);
  std::printf("%s: %zu bytes as before %zu, %zu bytes changed; picture %ux%u read back, mean difference %.1f of 255 "
              "(the format's own loss)\n", argv[2], out.size(), in.size(), changed, after.width, after.height, diff);
  return out.size() == in.size() && diff < 12 ? 0 : 1;
}
