// CubeEvil4 Studio's Combat tab on the host (EGL pbuffer, GLES 3; app/src/main/cpp/studio_combat.h): Leon and the
// Ganado of a pack's finish.dat posed as a pair, drawn in the free view (the cameras' paths), through the finisher's
// camera and through the action shot, written as PPMs; and the tuning's arithmetic checked against the game's
// (whole/runtime/combat_cfg.h): the Ganado moved by [pair], the camera by [camera].
// Usage: studio_combat_check LEON.drs EM10.drs FINISH.dat FINCAM.dat|- PAIR FRAME OUT_PREFIX
#include "studio_combat.h"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

using namespace re4::studio;
static const int W = 960, H = 540;
static void check(bool ok, const std::string &what) {
  if (!ok) throw std::runtime_error(what);
}

static void save(const std::string &path) {
  std::vector<unsigned char> px(std::size_t(W) * H * 4);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
  FILE *f = std::fopen(path.c_str(), "wb");
  check(f != nullptr, "cannot write " + path);
  std::fprintf(f, "P6\n%d %d\n255\n", W, H);
  for (int y = H - 1; y >= 0; --y)
    for (int x = 0; x < W; ++x) std::fwrite(&px[(std::size_t(y) * W + std::size_t(x)) * 4], 1, 3, f);
  std::fclose(f);
}

int main(int argc, char **argv) {
  try {
    check(argc == 8, "usage: studio_combat_check LEON.drs EM10.drs FINISH.dat FINCAM.dat|- PAIR FRAME OUT_PREFIX");
    setenv("EGL_PLATFORM", "surfaceless", 1);
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major, minor, n;
    check(eglInitialize(d, &major, &minor) && eglBindAPI(EGL_OPENGL_ES_API), "EGL");
    const EGLint attrs[]{EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8,
                         EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE};
    EGLConfig config;
    check(eglChooseConfig(d, attrs, &config, 1, &n) && n, "EGL config");
    const EGLint size[]{EGL_WIDTH, W, EGL_HEIGHT, H, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(d, config, size);
    const EGLint ctx[]{EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext context = eglCreateContext(d, config, EGL_NO_CONTEXT, ctx);
    check(eglMakeCurrent(d, surface, surface, context), "EGL context");

    Archive leonArc;
    std::string why;
    check(leonArc.open(argv[1], &why, "pl00.drs"), "Leon: " + why);
    Viewer leon;
    check(leon.loadParts(leonArc, GameParts("pl00.drs", leonArc), &why), "Leon: " + why);
    CombatPreview combat;
    std::vector<std::string> rows;
    why = combat.open(leon, argv[3], argv[4] == std::string("-") ? "" : argv[4], argv[2], 440, 441, 442, &rows);
    check(why.empty(), "open: " + why);
    for (const auto &r : rows) std::printf("pair: %s\n", r.c_str());
    const int pair = std::atoi(argv[5]);
    why = combat.select(leon, pair);
    check(why.empty(), "select: " + why);
    const float frame = float(std::atof(argv[6]));
    int bad = 0;

    // the tuning: the Ganado 200 mm further and 100 mm to Leon's left, turned 30 degrees; its start moves so
    float x0, z0, h0, x1, z1, h1;
    check(combat.pairStart(x0, z0, h0), "no pair");
    const std::string &row = rows.at(std::size_t(pair));
    const std::size_t tab1 = row.find('\t'), tab2 = row.find('\t', tab1 + 1);
    const std::string name = row.substr(tab1 + 1, tab2 - tab1 - 1);
    combat.tune("[pair " + name + "]\napart = 200\nside = 100\nturn = 30\n[camera " + name + "]\ndistance = 150\n");
    combat.pairStart(x1, z1, h1);
    const float d0 = std::sqrt(x0 * x0 + z0 * z0), d1 = std::sqrt(x1 * x1 + z1 * z1);
    const float wantD = std::sqrt((d0 + 200.f) * (d0 + 200.f) + 100.f * 100.f);
    std::printf("%s: the Ganado at %.0f, %.0f (%.0f mm, heading %.0f deg); tuned %.0f, %.0f (%.0f mm, want %.0f), "
                "heading %.0f deg\n", name.c_str(), x0, z0, d0, h0 * 57.29578f, x1, z1, d1, wantD, h1 * 57.29578f);
    bad |= std::fabs(d1 - wantD) > 1.f || std::fabs((h1 - h0) * 57.29578f - 30.f) > 0.1f ? 1 : 0;
    combat.tune("");

    GlView gl;
    check(gl.create(&why), "GL: " + why);
    gl.upload(leon);
    const char *names[3] = {"free", "finisher", "shot"};
    for (int view = 0; view < 3; ++view) {
      combat.view(view, 2, 1);
      leon.pose(frame);
      Camera c;
      c.yaw = 0.9f, c.pitch = 0.3f, c.distance = 4200.f, c.target = {x0 * 0.5f, 900.f, z0 * 0.5f};
      ViewOptions o;
      const Viewer *partner = combat.prepare(leon, frame, gl, c, o);
      check(partner != nullptr, "no Ganado drawn");
      if (view == 1 && !c.fixed) {
        std::printf("finisher camera: none for this pair\n");
        continue;
      }
      std::array<float, 3> eye, target, up;
      float fov;
      if (view && combat.cameraAt(view, frame, leon.motionLength(), eye, target, up, fov))
        std::printf("%s camera: at %.0f %.0f %.0f looking at %.0f %.0f %.0f, fov %.1f\n", names[view], eye[0], eye[1],
                    eye[2], target[0], target[1], target[2], fov);
      if (view == 0) std::printf("free view: %zu path lines\n", o.extraLines.size() / 14);
      gl.draw(leon, W, H, c, o, partner);
      save(std::string(argv[7]) + "_" + names[view] + ".ppm");
    }
    // the camera tuned further: further from the pivot than untuned
    combat.view(1, 0, 1);
    std::array<float, 3> e0, t0, u0, e1, t1, u1;
    float f0, f1;
    if (combat.cameraAt(1, frame, leon.motionLength(), e0, t0, u0, f0)) {
      combat.tune("[camera " + name + "]\ndistance = 150\nfov = 10\n");
      combat.cameraAt(1, frame, leon.motionLength(), e1, t1, u1, f1);
      const float a = std::hypot(e0[0], e0[2] - 560.f), b = std::hypot(e1[0], e1[2] - 560.f);
      std::printf("finisher camera tuned: %.0f -> %.0f mm out, fov %.1f -> %.1f\n", a, b, f0, f1);
      bad |= std::fabs(f1 - f0 - 10.f) > 0.01f ? 2 : 0;
    }
    std::printf("studio combat check: %s\n", bad ? "FAILED" : "ok");
    return bad ? 1 : 0;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "studio_combat_check: %s\n", e.what());
    return 2;
  }
}
