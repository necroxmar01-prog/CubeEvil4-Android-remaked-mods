// Host check of the Studio's animation editor (cpp/studio_motion_edit.cpp): a motion archive read and written again
// unchanged, then an edit and a speed change written to files for tools/test_studio_motion_edit.py.
// g++ -O2 -std=c++17 -Iapp/src/main/cpp -o /tmp/motion_edit_check tools/test_studio_motion_edit.cpp app/src/main/cpp/studio_motion_edit.cpp
#include "studio_motion_edit.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>

using namespace re4::studio::motionedit;

static Bytes readAll(const char *p) {
  std::ifstream i(p, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(i), {});
}
static void writeAll(const std::string &p, const Bytes &b) {
  std::ofstream o(p, std::ios::binary);
  o.write(reinterpret_cast<const char *>(b.data()), std::streamsize(b.size()));
}

int main(int argc, char **argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: %s move.dat outdir\n", argv[0]);
    return 2;
  }
  const Bytes in = readAll(argv[1]);
  const std::string out = argv[2];
  Editor e;
  std::string why;
  if (!e.open(in, &why)) {
    std::fprintf(stderr, "open: %s\n", why.c_str());
    return 1;
  }
  int bad = 0;
  if (e.save() != in) {
    std::fprintf(stderr, "FAIL: written unchanged differs\n");
    ++bad;
  }
  // every motion written as key type 0 from its floats evaluates like the original (one frame in four)
  for (const auto &c : e.clips()) {
    std::printf("#%u code %d frames %d %s\n", c.entry, c.code, c.frames, c.name.c_str());
  }
  const auto clips = e.clips();
  const unsigned walk = clips.size() > 1 ? clips[1].entry : clips[0].entry;
  const float d[3] = {0.0f, 0.5f, -0.25f};
  if (!e.adjust(walk, 3, false, d, 5, 15, 4, &why)) {
    std::fprintf(stderr, "adjust: %s\n", why.c_str());
    return 1;
  }
  writeAll(out + "/edit.dat", e.save());
  const float up[3] = {0.0f, -120.0f, 0.0f};
  if (!e.adjust(walk, 0, true, up, 0, 1000, 0, &why)) {
    std::fprintf(stderr, "adjust pos: %s\n", why.c_str());
    ++bad;
  }
  e.undo();
  if (e.save() != readAll((out + "/edit.dat").c_str())) {
    std::fprintf(stderr, "FAIL: undo\n");
    ++bad;
  }
  e.undo();
  if (e.save() != in) {
    std::fprintf(stderr, "FAIL: second undo is not the original\n");
    ++bad;
  }
  if (!e.retime(walk, 1.25f, &why)) {
    std::fprintf(stderr, "retime: %s\n", why.c_str());
    ++bad;
  }
  writeAll(out + "/speed.dat", e.save());
  e.undo();
  if (!e.trim(walk, 4, 28, &why)) {
    std::fprintf(stderr, "trim: %s\n", why.c_str());
    ++bad;
  }
  writeAll(out + "/trim.dat", e.save());
  e.undo();
  // rearranged frames: the length each change gives, the joins without a jump, undo back to the original
  auto lastOf = [&](unsigned entry) {
    for (const auto &c : e.clips())
      if (c.entry == entry) return c.frames;
    return -1;
  };
  const int len0 = lastOf(walk);
  auto worstTurn = [&](int len) {
    Motion now;
    ParseMotion(e.clipBytes(walk), now, nullptr);
    float worst = 0.0f;
    for (const auto &j : now.joints) {
      if (j.target() != 1 || j.type() == 15) continue;
      for (const auto &a : j.axes)
        for (int f = 0; f < len; ++f)
          worst = std::max(worst, std::fabs(Evaluate(a, float(f + 1), len) - Evaluate(a, float(f), len)));
    }
    return worst;
  };
  const float worst0 = worstTurn(len0);
  std::printf("the clip's own largest turn from one frame to the next: %.3f rad\n", worst0);
  const char *names[3] = {"delete", "repeat", "reverse"};
  const int expect[3] = {len0 - 10, len0 + 10, len0};
  for (int op = 0; op < 3; ++op) {
    if (!e.splice(walk, Editor::Splice(op), 6, 16, 2, &why)) {
      std::fprintf(stderr, "%s: %s\n", names[op], why.c_str());
      ++bad;
      continue;
    }
    const int len = lastOf(walk);
    std::printf("%s: %d frames (was %d)\n", names[op], len, len0);
    if (len != expect[op]) {
      std::fprintf(stderr, "FAIL: %s gives %d frames, not %d\n", names[op], len, expect[op]);
      ++bad;
    }
    const float worst = worstTurn(len);
    std::printf("  largest turn from one frame to the next: %.3f rad\n", worst);
    if (worst > std::max(1.0f, worst0 * 3.0f)) {
      std::fprintf(stderr, "FAIL: %s jumps %.3f rad at a join\n", names[op], worst);
      ++bad;
    }
    writeAll(out + "/" + names[op] + ".dat", e.save());
    e.undo();
  }
  if (e.save() != in) {
    std::fprintf(stderr, "FAIL: undo after the splices is not the original\n");
    ++bad;
  }
  std::printf("edited entry %u; %s\n", walk, bad ? "FAILED" : "ok");
  return bad ? 1 : 0;
}
