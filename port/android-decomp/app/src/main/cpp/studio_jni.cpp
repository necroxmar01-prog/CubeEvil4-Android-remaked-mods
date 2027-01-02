// CubeEvil4 Studio: the Java side (StudioBridge / StudioActivity) and the viewer (studio_model.cpp, studio_gl.cpp).
// The UI thread opens archives, loads models and picks animations; the GL thread poses and draws. One lock for both.
#include "studio_convert.h"
#include "studio_gl.h"
#include "studio_motion_edit.h"
#include "studio_combat.h"
#include "studio_pieces.h"
#include "../../../../../whole/runtime/fists_cfg.h"
#include "../../../../../whole/runtime/follow_cam_cfg.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <dirent.h>
#include <fstream>
#include <sys/stat.h>
#include <android/log.h>
#include <jni.h>
#include <map>
#include <mutex>

namespace {

using namespace re4::studio;

std::mutex gLock;
Archive gArchive;      // the archive of the models list
Viewer gViewer;
GlView gView;
bool gViewReady = false;
bool gUpload = false;  // a new model: its textures and uvs to the GPU
std::string gError;
motionedit::Editor gEdit;  // the Edit tab's animations (studio_motion_edit.cpp)
// the editor's handles in the view: the clip (-1 none), the chosen part, the gizmo (0 none, 1 move, 2 turn); the last
// draw's camera and size (the touches are measured against it)
int gOverlayEntry = -1, gOverlayPart = -1, gOverlayMode = 0;
float gOverlayFrame = 0;
Camera gLastCamera;
int gLastWidth = 1, gLastHeight = 1;
ViewOptions gLastOptions;
// a drag on the gizmo shown live (editDragLive): its axis and amount (mm or radians)
bool gDragOn = false;
int gDragAxis = 0;
float gDragAmount = 0;
// the model editor's gizmo on a layer (0 none, 1 move, 2 turn, 3 size) and where it stands (shapePreview)
int gPieceMode = 0;
bool gPieceHandleOn = false;
std::array<float, 3> gPieceHandle{0, 0, 0};
bool gPreviewReady = false;  // the viewer's clips are the edited archive's (editPreview's fast way)
CombatPreview gCombat;      // the Combat tab (studio_combat.h)
// the Combat tab's "Camera": the remake's follow camera (whole/runtime/follow_cam_cfg.h, as the game's patch 0967
// shapes it) for Leon at the origin facing +z; seen through it or drawn
bool gFollowOn = false, gFollowThrough = true;
re4cam::Ofs gFollow{};
int gFistPart = -1, gFistKind = 0;
float gFistReach = -1.f, gFistHit = 0.f;

// the fists' hit mark into the lines (see fistsMark)
void fistsLines(const Viewer &viewer, float frame, std::vector<float> &out) {
  const auto &j = viewer.joints();
  if (gFistPart < 0 || std::size_t(gFistPart) >= j.size() || j.size() <= 2 || viewer.motion() < 0) return;
  re4fists::Strike st{};
  st.kind = gFistKind;
  st.reach = gFistReach;
  const float chest[3] = {j[2][0], j[2][1], j[2][2]};
  const float limb[3] = {j[std::size_t(gFistPart)][0], j[std::size_t(gFistPart)][1], j[std::size_t(gFistPart)][2]};
  const re4fists::Shape sh = re4fists::shapeOf(st, gFistPart, chest, limb);
  const bool now = std::fabs(frame - gFistHit) <= 1.f;
  const std::array<float, 4> col = now ? std::array<float, 4>{1.f, 0.15f, 0.1f, 1.f}
                                       : std::array<float, 4>{1.f, 0.55f, 0.45f, 0.35f};
  auto line = [&](const float *a, const float *b) {
    out.insert(out.end(), {a[0], a[1], a[2], col[0], col[1], col[2], col[3], b[0], b[1], b[2], col[0], col[1], col[2],
                           col[3]});
  };
  if (!sh.kick) {
    line(sh.a, sh.b);
    for (int ax = 0; ax < 3; ++ax) {  // a small cross where it ends
      float p0[3] = {sh.b[0], sh.b[1], sh.b[2]}, p1[3] = {sh.b[0], sh.b[1], sh.b[2]};
      p0[ax] -= 40.f;
      p1[ax] += 40.f;
      line(p0, p1);
    }
    return;
  }
  const int n = 24;
  for (int ring = 0; ring < 3; ++ring) {
    for (int k = 0; k < n; ++k) {
      const float t0 = 6.2831853f * float(k) / n, t1 = 6.2831853f * float(k + 1) / n;
      float a[3] = {sh.a[0], sh.a[1], sh.a[2]}, b[3] = {sh.a[0], sh.a[1], sh.a[2]};
      const int u = ring == 2 ? 1 : 0, v = ring == 0 ? 1 : 2;
      a[u] += sh.radius * std::cos(t0);
      a[v] += sh.radius * std::sin(t0);
      b[u] += sh.radius * std::cos(t1);
      b[v] += sh.radius * std::sin(t1);
      line(a, b);
    }
  }
}

motionedit::Skeleton skeletonOf(const Viewer &v) {
  motionedit::Skeleton s;
  if (const auto *joints = v.bindJoints())
    for (const auto &j : *joints) {
      s.parent.push_back(j.parent == 255 ? -1 : int(j.parent));
      s.bind.push_back(j.center);
    }
  return s;
}

// the handles: the parts the clip turns (and the root when it moves), not those on top of their parent (twists)
void overlayOf(ViewOptions &o) {
  if (gOverlayEntry < 0 || !gViewer.hasModel()) return;
  const auto &j = gViewer.joints();
  const auto &par = gViewer.parents();
  auto parts = gEdit.parts(unsigned(gOverlayEntry), false);
  for (int p : gEdit.parts(unsigned(gOverlayEntry), true))
    if (p == 0) parts.insert(parts.begin(), 0);
  for (int p : parts) {
    if (std::size_t(p) >= j.size()) continue;
    if (p && par[std::size_t(p)] < j.size()) {
      const auto &a = j[std::size_t(p)], &b = j[par[std::size_t(p)]];
      const float d = std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
      if (d < 15.f) continue;
    }
    if (!o.handleParts.empty() && o.handleParts.back() == p) continue;
    o.handles.push_back(j[std::size_t(p)]);
    o.handleParts.push_back(p);
  }
  o.selected = gOverlayPart;
  o.gizmo = gOverlayPart >= 0 ? gOverlayMode : 0;
  if (o.gizmo == 2) {
    std::array<std::array<float, 3>, 3> axes;
    if (gEdit.turnAxes(unsigned(gOverlayEntry), gOverlayFrame, skeletonOf(gViewer), gOverlayPart, axes)) {
      for (auto &a : axes) {
        const float l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
        if (l > 1e-6f) for (auto &v : a) v /= l;
      }
      o.gizmoAxes = axes;
    }
  }
}

std::string text(JNIEnv *env, jstring s) {
  if (!s) return {};
  const char *c = env->GetStringUTFChars(s, nullptr);
  std::string out = c ? c : "";
  if (c) env->ReleaseStringUTFChars(s, c);
  return out;
}

jobjectArray strings(JNIEnv *env, const std::vector<std::string> &list) {
  jobjectArray out = env->NewObjectArray(jsize(list.size()), env->FindClass("java/lang/String"), nullptr);
  for (std::size_t i = 0; i < list.size(); ++i) {
    jstring s = env->NewStringUTF(list[i].c_str());
    env->SetObjectArrayElement(out, jsize(i), s);
    env->DeleteLocalRef(s);
  }
  return out;
}

void log(const std::string &what) { __android_log_print(ANDROID_LOG_INFO, "RE4Studio", "%s", what.c_str()); }

// The model editor (Edit › Model, DevJunior 10.12.2026): the edits of the open archive's pictures by (TPL entry,
// image) and their pictures as the archive has them; the viewer's textures follow every change
std::map<std::pair<int, unsigned>, convert::PaintEdit> gPaint;
std::map<std::pair<int, unsigned>, re4::Texture> gPaintOrig;

const re4::Texture *paintOriginal(int tpl, unsigned image) {
  const auto key = std::make_pair(tpl, image);
  auto it = gPaintOrig.find(key);
  if (it == gPaintOrig.end()) {
    re4::Texture t;
    try {
      t = re4::DecodeTpl(gArchive.entry(unsigned(tpl)), image);
    } catch (const std::exception &) {
    }
    it = gPaintOrig.emplace(key, std::move(t)).first;
  }
  return it->second.rgba.empty() ? nullptr : &it->second;
}

// the picture as edited (the archive's own when not)
std::vector<std::uint8_t> paintNow(int tpl, unsigned image, unsigned &w, unsigned &h) {
  const re4::Texture *t = paintOriginal(tpl, image);
  if (!t) return {};
  w = t->width, h = t->height;
  const auto it = gPaint.find({tpl, image});
  if (it == gPaint.end() || !it->second.changes()) return t->rgba;
  return convert::PaintPixels(t->rgba, int(w), int(h), it->second);
}

// the viewer's textures of one picture made again (all of them with `tpl` < 0)
void paintShow(int tpl = -1, unsigned image = 0) {
  std::vector<std::pair<int, unsigned>> keys;
  if (tpl >= 0) keys.push_back({tpl, image});
  else for (const auto &[k, e] : gPaint) keys.push_back(k);
  for (const auto &[t, i] : keys) {
    unsigned w = 0, h = 0;
    const auto px = paintNow(t, i, w, h);
    if (px.empty()) continue;
    for (int index : gViewer.texturesOf(gArchive.path(), t, i)) gViewer.setTexturePixels(index, px);
  }
  gUpload = true;
}

// the game's own part for a BIN of the open archive (its palette and name), if it is one
PartSpec specFor(unsigned bin) {
  for (const auto &p : GameParts(gArchive.name(), gArchive))
    if (p.bin == bin) return p;
  return {bin, -1, ""};
}

}  // namespace

#define STUDIO(name) Java_com_ast_re4decomp_StudioBridge_##name

extern "C" {

// "" or why the archive cannot be shown
JNIEXPORT jstring JNICALL STUDIO(openArchive)(JNIEnv *env, jclass, jstring path, jstring name) {
  std::lock_guard<std::mutex> lock(gLock);
  std::string why;
  const bool ok = gArchive.open(text(env, path), &why, text(env, name));
  gPaint.clear(), gPaintOrig.clear();
  log("archive " + text(env, path) + (ok ? ": " + std::to_string(gArchive.entries().size()) + " entries" : ": " + why));
  return env->NewStringUTF(ok ? "" : why.c_str());
}

// the archive's entries: "index\tkind\tbytes"
JNIEXPORT jobjectArray JNICALL STUDIO(entries)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  std::vector<std::string> out;
  for (const auto &e : gArchive.entries())
    out.push_back(std::to_string(e.index) + "\t" + e.kind + "\t" + std::to_string(e.bytes));
  return strings(env, out);
}

JNIEXPORT jstring JNICALL STUDIO(loadModel)(JNIEnv *env, jclass, jint bin, jint tpl) {
  std::lock_guard<std::mutex> lock(gLock);
  std::string why;
  const auto spec = specFor(unsigned(bin));
  const bool ok = gViewer.loadModel(gArchive, unsigned(bin), tpl >= 0 ? tpl : spec.tpl, &why);
  if (ok) {
    gViewer.clearMotions();
    gViewer.addMotions(gArchive, nullptr);  // the model's own archive's animations first
    gUpload = true;
    paintShow();
  }
  log("model #" + std::to_string(bin) + (ok ? ": " + std::to_string(gViewer.triangles()) + " triangles" : ": " + why));
  return env->NewStringUTF(ok ? "" : why.c_str());
}

// the whole model as the game puts it together (the archive's character: GameParts), else its first model; "" or why
JNIEXPORT jstring JNICALL STUDIO(loadComplete)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  std::string why;
  auto specs = GameParts(gArchive.name(), gArchive);
  if (specs.empty()) {
    const auto bins = gArchive.of("BIN");
    if (bins.empty()) return env->NewStringUTF("this archive holds no models");
    specs.push_back({bins[0], -1, "Model #" + std::to_string(bins[0])});
  }
  const bool ok = gViewer.loadParts(gArchive, specs, &why);
  if (ok) {
    gViewer.clearMotions();
    gViewer.addMotions(gArchive, nullptr);
    gUpload = true;
    paintShow();
  }
  log("complete model of " + gArchive.name() + (ok ? ": " + std::to_string(gViewer.pieces().size()) + " pieces, " +
      std::to_string(gViewer.triangles()) + " triangles" : ": " + why));
  return env->NewStringUTF(ok ? "" : why.c_str());
}

// the pieces shown: "entry\tname" (the main model first)
JNIEXPORT jobjectArray JNICALL STUDIO(parts)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  std::vector<std::string> out;
  const auto entries = gViewer.pieceEntries();
  const auto names = gViewer.pieces();
  for (std::size_t i = 0; i < entries.size() && i < names.size(); ++i)
    out.push_back(std::to_string(entries[i]) + "\t" + names[i]);
  return strings(env, out);
}

// the names the game gives the open archive's models: "entry\tname" (none for an archive it does not know)
JNIEXPORT jobjectArray JNICALL STUDIO(partNames)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  std::vector<std::string> out;
  for (const auto &p : GameParts(gArchive.name(), gArchive)) out.push_back(std::to_string(p.bin) + "\t" + p.label);
  return strings(env, out);
}

// the piece drawn tinted (its place in parts()), -1 none
JNIEXPORT void JNICALL STUDIO(highlight)(JNIEnv *, jclass, jint piece) {
  std::lock_guard<std::mutex> lock(gLock);
  gViewer.setHighlight(piece);
}

// "added", "removed" or why not
JNIEXPORT jstring JNICALL STUDIO(togglePiece)(JNIEnv *env, jclass, jint bin) {
  std::lock_guard<std::mutex> lock(gLock);
  std::string why;
  bool added = false;
  const auto spec = specFor(unsigned(bin));
  const bool ok = gViewer.togglePiece(gArchive, unsigned(bin), spec.tpl, &added, &why, spec.label);
  if (ok) gUpload = true, paintShow();
  return env->NewStringUTF(ok ? (added ? "added" : "removed") : why.c_str());
}

// the animations of another archive (a disc archive or a mod pack's .dat) in place of the list: how many, -1 none
JNIEXPORT jint JNICALL STUDIO(useMotions)(JNIEnv *env, jclass, jstring path, jstring name) {
  std::lock_guard<std::mutex> lock(gLock);
  Archive a;
  std::string why;
  if (!a.open(text(env, path), &why, text(env, name))) {
    gError = why;
    return -1;
  }
  gViewer.clearMotions();
  gPreviewReady = false;
  const int n = gViewer.addMotions(a, &why);
  if (!n) gError = why;
  return n ? n : -1;
}

// ---- the converter (studio_convert.cpp): UHD skins of the PC release
namespace {
bool readAll(const std::string &path, convert::Bytes &out) { return ReadWhole(path, out, 512u * 1024 * 1024); }
bool writeAll(const std::string &path, const convert::Bytes &data) {
  std::ofstream o(path, std::ios::binary | std::ios::trunc);
  return o && o.write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size()));
}
}  // namespace

// An .lfs file of the PC release unpacked to `out`: "" or why not
JNIEXPORT jstring JNICALL STUDIO(unpackLfs)(JNIEnv *env, jclass, jstring in, jstring out) {
  convert::Bytes data;
  if (!readAll(text(env, in), data)) return env->NewStringUTF("cannot be read");
  try {
    const auto unpacked = convert::IsLfs(data) ? convert::UnpackLfs(data) : data;
    if (!writeAll(text(env, out), unpacked)) return env->NewStringUTF("cannot be written");
  } catch (const std::exception &e) {
    return env->NewStringUTF(e.what());
  }
  return env->NewStringUTF("");
}

// A PC skin (`pc`: em/plXX.udas or .udas.lfs) into the disc's archive (`gc`, its name `gcName`), the textures from the
// .pack files `packs`, written to `out`: "ok\n" + the report, or "error\n" + why (+ the report so far)
JNIEXPORT jstring JNICALL STUDIO(convertSkin)(JNIEnv *env, jclass, jstring gc, jstring gcName, jstring pc,
                                             jobjectArray packs, jint tex, jstring out) {
  convert::Bytes g, p, result;
  if (!readAll(text(env, gc), g)) return env->NewStringUTF("error\nthe disc's archive cannot be read");
  if (!readAll(text(env, pc), p)) return env->NewStringUTF("error\nthe mod's archive cannot be read");
  convert::Packs pk;
  const jsize n = packs ? env->GetArrayLength(packs) : 0;
  for (jsize i = 0; i < n; ++i) {
    auto s = static_cast<jstring>(env->GetObjectArrayElement(packs, i));
    pk.add(text(env, s));
    env->DeleteLocalRef(s);
  }
  convert::Options o;
  if (tex >= 8) o.tex = tex;
  std::string log, why;
  if (!convert::ConvertSkin(g, text(env, gcName), p, pk, o, result, log, &why))
    return env->NewStringUTF(("error\n" + why + "\n" + log).c_str());
  if (!writeAll(text(env, out), result)) return env->NewStringUTF("error\nthe result cannot be written");
  __android_log_print(ANDROID_LOG_INFO, "RE4Studio", "converted %s: %zu bytes", text(env, gcName).c_str(), result.size());
  return env->NewStringUTF(("ok\n" + log).c_str());
}

// A GTA San Andreas ped skin (`dff`, its textures `txd`: "" none) on Leon's archive of the disc (`gc`, its name
// `gcName`), written to `out`: "ok\n" + the report, or "error\n" + why (+ the report so far)
JNIEXPORT jstring JNICALL STUDIO(convertDff)(JNIEnv *env, jclass, jstring gc, jstring gcName, jstring dff, jstring txd,
                                            jint tex, jboolean keepHead, jboolean fitLeon, jstring out) {
  convert::Bytes g, d, t, result;
  if (!readAll(text(env, gc), g)) return env->NewStringUTF("error\nthe disc's archive cannot be read");
  if (!readAll(text(env, dff), d)) return env->NewStringUTF("error\nthe .dff cannot be read");
  const std::string txdPath = text(env, txd);
  if (!txdPath.empty() && !readAll(txdPath, t)) return env->NewStringUTF("error\nthe .txd cannot be read");
  convert::Options o;
  if (tex >= 8) o.tex = tex;
  o.keepHead = keepHead;
  (void) fitLeon;  // GTA skins keep their own build (DevJunior, 20.11.2026: theirs looked best)
  std::string log, why;
  if (!convert::ConvertDff(g, text(env, gcName), d, t, o, result, log, &why))
    return env->NewStringUTF(("error\n" + why + "\n" + log).c_str());
  if (!writeAll(text(env, out), result)) return env->NewStringUTF("error\nthe result cannot be written");
  return env->NewStringUTF(("ok\n" + log).c_str());
}

// the pictures (.png, .tga, .jpg) in the folder of `path`, by their lower-case names
static std::map<std::string, convert::Bytes> picturesBeside(const std::string &path) {
  std::map<std::string, convert::Bytes> files;
  const std::string dir = path.substr(0, path.find_last_of('/'));
  if (DIR *d = opendir(dir.c_str())) {
    while (dirent *e = readdir(d)) {
      std::string low = e->d_name;
      for (auto &c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
      const auto dot = low.find_last_of('.');
      const std::string ext = dot == std::string::npos ? "" : low.substr(dot);
      if (ext != ".png" && ext != ".tga" && ext != ".jpg" && ext != ".jpeg") continue;
      convert::Bytes b;
      if (readAll(dir + "/" + e->d_name, b)) files[low] = std::move(b);
    }
    closedir(d);
  }
  return files;
}

// A rigged model (`model`: a binary .fbx, or XNALara's generic_item.mesh when `xps`; its pictures in its folder) on the
// character's archive of the disc (`gc`, its name `gcName`) as a GTA skin, written to `out`: "ok\n" + the report, or
// "error\n" + why
static jstring convertRig(JNIEnv *env, jstring gc, jstring gcName, jstring model, jint tex, jboolean keepHead, jstring out,
                          bool xps, jobjectArray show = nullptr, jobjectArray hide = nullptr, jint shoulders = 0,
                          jstring hands = nullptr) {
  convert::Bytes g, f, result;
  if (!readAll(text(env, gc), g)) return env->NewStringUTF("error\nthe disc's archive cannot be read");
  const std::string path = text(env, model);
  if (!readAll(path, f)) return env->NewStringUTF("error\nthe model cannot be read");
  const auto files = picturesBeside(path);
  convert::Options o;
  if (tex >= 8) o.tex = tex;
  o.keepHead = keepHead;
  for (auto [list, into] : {std::pair<jobjectArray, std::set<std::string> *>{show, &o.xpsShow}, {hide, &o.xpsHide}})
    for (jsize i = 0; list && i < env->GetArrayLength(list); ++i) {
      auto *s = static_cast<jstring>(env->GetObjectArrayElement(list, i));
      into->insert(text(env, s));
      env->DeleteLocalRef(s);
    }
  // (10.12.2026) the shoulders higher (mm); the hands: "" the model's own, "-" Leon's of this outfit, else the archive
  // of Leon's outfit whose hands to take
  o.shoulderLift = shoulders;
  if (hands) {
    const std::string h = text(env, hands);
    o.leonHands = !h.empty();
    if (h.size() > 1 && !readAll(h, o.handsFrom)) o.handsFrom.clear();
  }
  std::string log, why;
  const bool ok = xps ? convert::ConvertXps(g, text(env, gcName), f, files, o, result, log, &why)
                      : convert::ConvertFbx(g, text(env, gcName), f, files, o, result, log, &why);
  if (!ok) return env->NewStringUTF(("error\n" + why + "\n" + log).c_str());
  if (!writeAll(text(env, out), result)) return env->NewStringUTF("error\nthe result cannot be written");
  return env->NewStringUTF(("ok\n" + log).c_str());
}

JNIEXPORT jstring JNICALL STUDIO(convertFbx)(JNIEnv *env, jclass, jstring gc, jstring gcName, jstring fbx, jint tex,
                                            jboolean keepHead, jint shoulders, jstring hands, jstring out) {
  return convertRig(env, gc, gcName, fbx, tex, keepHead, out, false, nullptr, nullptr, shoulders, hands);
}

JNIEXPORT jstring JNICALL STUDIO(convertXps)(JNIEnv *env, jclass, jstring gc, jstring gcName, jstring mesh, jint tex,
                                            jboolean keepHead, jobjectArray show, jobjectArray hide, jint shoulders,
                                            jstring hands, jstring out) {
  return convertRig(env, gc, gcName, mesh, tex, keepHead, out, true, show, hide, shoulders, hands);
}

// (DevJunior, 10.12.2026, Dante with and without his coat) an XNALara model's optional items: "+group|option" shown by
// default, "-group|option" hidden
JNIEXPORT jobjectArray JNICALL STUDIO(xpsOptions)(JNIEnv *env, jclass, jstring mesh) {
  convert::Bytes b;
  if (!readAll(text(env, mesh), b)) return strings(env, {});
  return strings(env, convert::XpsOptions(b));
}

// the RE4 Remake mod's files below `dir` (natives/STM/... inside): their path after "natives/stm/" in lower case;
// only meshes, materials and textures
static void readReFolder(const std::string &dir, const std::string &rel, std::map<std::string, convert::Bytes> &files,
                         bool meshesOnly = false) {
  DIR *d = opendir(dir.c_str());
  if (!d) return;
  while (dirent *e = readdir(d)) {
    const std::string name = e->d_name;
    if (name == "." || name == "..") continue;
    const std::string path = dir + "/" + name;
    std::string low = rel.empty() ? name : rel + "/" + name;
    for (auto &c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
    struct stat st {};
    if (stat(path.c_str(), &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) {
      readReFolder(path, low, files, meshesOnly);
      continue;
    }
    const auto at = low.find("natives/stm/");
    if (at == std::string::npos) continue;
    if (meshesOnly && low.find("_face_albd.tex.") != std::string::npos) {
      files[low.substr(at + 12)];  // its name only: the face's colour variants for the lists (ReModCostumes)
      continue;
    }
    if (low.find(".mesh.") == std::string::npos && low.find(".mdf2.") == std::string::npos &&
        (meshesOnly || low.find(".tex.") == std::string::npos))
      continue;
    convert::Bytes b;
    if (readAll(path, b)) files[low.substr(at + 12)] = std::move(b);
  }
  closedir(d);
}

// An RE4 Remake mod (its folders `dirs`: the base, then a variant laid over it) on Leon's archive of the disc
// (`gc`, its name `gcName`), written to `out`: "ok\n" + the report, or "error\n" + why (+ the report so far)
JNIEXPORT jstring JNICALL STUDIO(convertReMod)(JNIEnv *env, jclass, jstring gc, jstring gcName, jobjectArray dirs,
                                              jint tex, jboolean keepHead, jboolean fitLeon, jobjectArray hide,
                                              jstring out) {
  convert::Bytes g, result;
  if (!readAll(text(env, gc), g)) return env->NewStringUTF("error\nthe disc's archive cannot be read");
  std::map<std::string, convert::Bytes> files;
  for (jsize i = 0; i < env->GetArrayLength(dirs); ++i) {
    auto *s = static_cast<jstring>(env->GetObjectArrayElement(dirs, i));
    readReFolder(text(env, s), "", files);
    env->DeleteLocalRef(s);
  }
  convert::Options o;
  if (tex >= 8) o.tex = tex;
  o.keepHead = keepHead;
  o.fitBody = fitLeon ? 0.6 : 0.0;
  o.trunkToHead = fitLeon;  // with the slimmer build: the GTA skins' smaller trunk and head
  // (16.12.2026) the pieces left out ("<mesh file>[|<material>]", reParts)
  // and the costume ("@costume=cha001") and colour variant ("@variant=b") picked
  for (jsize i = 0; hide && i < env->GetArrayLength(hide); ++i) {
    auto *s = static_cast<jstring>(env->GetObjectArrayElement(hide, i));
    const std::string h = text(env, s);
    if (h.rfind("@costume=", 0) == 0) o.reCostume = h.substr(9);
    else if (h.rfind("@variant=", 0) == 0) o.reVariant = h.substr(9);
    else if (h.rfind("@only=", 0) == 0) o.reOnly.insert(h.substr(6));
    else o.reHide.insert(h);
    env->DeleteLocalRef(s);
  }
  std::string log, why;
  if (!convert::ConvertReMod(g, text(env, gcName), files, o, result, log, &why))
    return env->NewStringUTF(("error\n" + why + "\n" + log).c_str());
  if (!writeAll(text(env, out), result)) return env->NewStringUTF("error\nthe result cannot be written");
  return env->NewStringUTF(("ok\n" + log).c_str());
}

// (DevJunior, 16.12.2026: "trae partes que no puedo desactivar desde ese momento para evitar errores") an RE4 Remake
// outfit's pieces for the archive `gcName` (pl00 Leon, pl01 Ashley ...): "<mesh file>|<material>|<triangles>" each
JNIEXPORT jobjectArray JNICALL STUDIO(reParts)(JNIEnv *env, jclass, jobjectArray dirs, jstring gcName,
                                              jstring costume) {
  std::map<std::string, convert::Bytes> files;
  for (jsize i = 0; i < env->GetArrayLength(dirs); ++i) {
    auto *s = static_cast<jstring>(env->GetObjectArrayElement(dirs, i));
    readReFolder(text(env, s), "", files, true);  // the pictures are not needed for the list
    env->DeleteLocalRef(s);
  }
  return strings(env, convert::ReModPieces(text(env, gcName), files, text(env, costume)));
}

// the same pieces with a small picture each, written to `out` ("" or why not): their number, then per piece its name's
// length and name, triangles, width, height (big-endian) and the picture as ARGB
JNIEXPORT jstring JNICALL STUDIO(reLooks)(JNIEnv *env, jclass, jobjectArray dirs, jstring gcName, jstring costume,
                                          jstring variant, jint side, jstring out) {
  std::map<std::string, convert::Bytes> files;
  for (jsize i = 0; i < env->GetArrayLength(dirs); ++i) {
    auto *s = static_cast<jstring>(env->GetObjectArrayElement(dirs, i));
    readReFolder(text(env, s), "", files);
    env->DeleteLocalRef(s);
  }
  convert::Bytes data;
  auto put = [&](std::uint32_t v) {
    for (int k = 24; k >= 0; k -= 8) data.push_back(std::uint8_t(v >> k));
  };
  try {
    const auto looks = convert::ReModLooks(text(env, gcName), files, text(env, costume), text(env, variant), side);
    put(std::uint32_t(looks.size()));
    for (const auto &l : looks) {
      put(std::uint32_t(l.piece.size()));
      data.insert(data.end(), l.piece.begin(), l.piece.end());
      put(std::uint32_t(l.triangles)), put(std::uint32_t(l.width)), put(std::uint32_t(l.height));
      for (std::size_t q = 0; q + 3 < l.rgba.size(); q += 4)
        put(0xFF000000u | std::uint32_t(l.rgba[q]) << 16 | std::uint32_t(l.rgba[q + 1]) << 8 | l.rgba[q + 2]);
    }
  } catch (const std::exception &x) {
    return env->NewStringUTF(x.what());
  }
  return env->NewStringUTF(writeAll(text(env, out), data) ? "" : "cannot be written");
}

// (16.12.2026) an RE4 Remake mod's costumes and colour variants: "<chaNNN>|<meshes>|<letters>" (ReModCostumes)
JNIEXPORT jobjectArray JNICALL STUDIO(reCostumes)(JNIEnv *env, jclass, jobjectArray dirs) {
  std::map<std::string, convert::Bytes> files;
  for (jsize i = 0; i < env->GetArrayLength(dirs); ++i) {
    auto *s = static_cast<jstring>(env->GetObjectArrayElement(dirs, i));
    readReFolder(text(env, s), "", files, true);
    env->DeleteLocalRef(s);
  }
  return strings(env, convert::ReModCostumes(files));
}

// (Mods, 09.12.2026) the main colours of an RE4 Remake outfit (its folders `dirs`: the base, then a variant): up to
// `n` as "#RRGGBB,..." ("" none), for the Studio's list
JNIEXPORT jstring JNICALL STUDIO(reColours)(JNIEnv *env, jclass, jobjectArray dirs, jint n) {
  std::map<std::string, convert::Bytes> files;
  for (jsize i = 0; i < env->GetArrayLength(dirs); ++i) {
    auto *s = static_cast<jstring>(env->GetObjectArrayElement(dirs, i));
    readReFolder(text(env, s), "", files);
    env->DeleteLocalRef(s);
  }
  try {
    return env->NewStringUTF(convert::ReModColours(files, n).c_str());
  } catch (const std::exception &) {
    return env->NewStringUTF("");
  }
}

// An RE4 Remake weapon mod (its folders `dirs`, the weapon `wp`: wp4000 ...; "" the first) into the disc's weapon
// archive (`gc`, em/wepNN.drs), written to `out`: "ok\n" + the report, or "error\n" + why
JNIEXPORT jstring JNICALL STUDIO(convertReWeapon)(JNIEnv *env, jclass, jstring gc, jstring gcName, jobjectArray dirs,
                                                 jstring wp, jint tex, jstring out) {
  convert::Bytes g, result;
  if (!readAll(text(env, gc), g)) return env->NewStringUTF("error\nthe disc's archive cannot be read");
  std::map<std::string, convert::Bytes> files;
  for (jsize i = 0; i < env->GetArrayLength(dirs); ++i) {
    auto *s = static_cast<jstring>(env->GetObjectArrayElement(dirs, i));
    readReFolder(text(env, s), "", files);
    env->DeleteLocalRef(s);
  }
  convert::Options o;
  if (tex >= 8) o.tex = tex;
  std::string log, why;
  if (!convert::ConvertReWeapon(g, text(env, gcName), files, text(env, wp), o, result, log, &why))
    return env->NewStringUTF(("error\n" + why + "\n" + log).c_str());
  if (!writeAll(text(env, out), result)) return env->NewStringUTF("error\nthe result cannot be written");
  return env->NewStringUTF(("ok\n" + log).c_str());
}

// The disc's weapon archive (wep04 ...) an RE4 Remake weapon replaces (its folder wp4000 ...); "" none known
JNIEXPORT jstring JNICALL STUDIO(reWeaponTarget)(JNIEnv *env, jclass, jstring wp) {
  return env->NewStringUTF(convert::ReWeaponTarget(text(env, wp)));
}

// A mod's weapon into another weapon's archive (the game's Mods page, CoreActivity; convert::WeaponTake): "" or why not
JNIEXPORT jstring JNICALL STUDIO(weaponTake)(JNIEnv *env, jclass, jstring disc, jstring name, jstring source, jstring out) {
  convert::Bytes d, s, result;
  if (!readAll(text(env, disc), d)) return env->NewStringUTF("the disc's weapon cannot be read");
  if (!readAll(text(env, source), s)) return env->NewStringUTF("the mod's weapon cannot be read");
  std::string log, why;
  if (!convert::WeaponTake(d, text(env, name), s, result, log, &why)) return env->NewStringUTF(why.c_str());
  if (!writeAll(text(env, out), result)) return env->NewStringUTF("the result cannot be written");
  __android_log_print(ANDROID_LOG_INFO, "RE4Studio", "%s", log.c_str());
  return env->NewStringUTF("");
}

// A weapon's models moved, turned and sized in the hand (Edit tab, Weapons; convert::AdjustWeapon): v = forward, up,
// side (mm), pitch, yaw, roll (degrees), size (1 = as it is); "ok\nENTRY,ENTRY\nLOG" (its models' entries) or
// "error\nWHY"
JNIEXPORT jstring JNICALL STUDIO(weaponFit)(JNIEnv *env, jclass, jstring src, jstring name, jstring out, jfloatArray v) {
  convert::Bytes g, result;
  if (!readAll(text(env, src), g)) return env->NewStringUTF("error\nthe weapon's archive cannot be read");
  convert::WeaponFit f;
  if (env->GetArrayLength(v) >= 7) {
    jfloat k[7];
    env->GetFloatArrayRegion(v, 0, 7, k);
    for (int i = 0; i < 3; ++i) f.move[i] = k[i], f.turn[i] = k[3 + i];
    f.scale = k[6];
  }
  std::string log, why;
  std::vector<std::size_t> models;
  if (!convert::AdjustWeapon(g, text(env, name), f, result, log, &models, &why))
    return env->NewStringUTF(("error\n" + why).c_str());
  if (!writeAll(text(env, out), result)) return env->NewStringUTF("error\nthe result cannot be written");
  std::string list;
  for (auto m : models) list += (list.empty() ? "" : ",") + std::to_string(m);
  return env->NewStringUTF(("ok\n" + list + "\n" + log).c_str());
}

// ---- the animation editor (Edit tab; studio_motion_edit.cpp)
// a motion archive's body (move.dat, finish.dat ...) to edit: "" or why not
JNIEXPORT jstring JNICALL STUDIO(editOpen)(JNIEnv *env, jclass, jstring path) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes data;
  std::string why;
  if (!ReadWhole(text(env, path), data, 16u * 1024 * 1024)) return env->NewStringUTF("cannot be read");
  gPreviewReady = false;
  return env->NewStringUTF(gEdit.open(data, &why) ? "" : why.c_str());
}

// (DevJunior, 13.12.2026) a weapon's draw, aim and fire poses (its archive at `path`, wepNN = `weapon`) added to the open
// move.dat: "n" how many, "!why" not
JNIEXPORT jstring JNICALL STUDIO(editAddWeaponPoses)(JNIEnv *env, jclass, jstring path, jint weapon) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes data;
  std::string why;
  if (!ReadWhole(text(env, path), data, 16u * 1024 * 1024)) return env->NewStringUTF("!the weapon's file cannot be read");
  const int n = gEdit.addWeaponPoses(weapon, data, &why);
  return env->NewStringUTF(n < 0 ? ("!" + why).c_str() : std::to_string(n).c_str());
}

// its animations: "entry|last frame|move.dat code (-1 none)|name"
JNIEXPORT jobjectArray JNICALL STUDIO(editClips)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  std::vector<std::string> out;
  for (const auto &c : gEdit.clips())
    out.push_back(std::to_string(c.entry) + "|" + std::to_string(c.frames) + "|" + std::to_string(c.code) + "|" + c.name);
  return strings(env, out);
}

// the bones with a rotation (pos false) or a position track in the animation
JNIEXPORT jintArray JNICALL STUDIO(editParts)(JNIEnv *env, jclass, jint entry, jboolean pos) {
  std::lock_guard<std::mutex> lock(gLock);
  const auto p = gEdit.parts(unsigned(entry), pos);
  jintArray out = env->NewIntArray(jsize(p.size()));
  if (!p.empty()) env->SetIntArrayRegion(out, 0, jsize(p.size()), p.data());
  return out;
}

// turns a bone (radians) or moves it (mm) from frame f0 to f1, easing over `fade` frames (after f1 over `fadeOut`
// when >= 0: a key pose): "" or why not
JNIEXPORT jstring JNICALL STUDIO(editAdjust)(JNIEnv *env, jclass, jint entry, jint part, jboolean pos, jfloat x,
                                             jfloat y, jfloat z, jint f0, jint f1, jint fade, jint fadeOut) {
  std::lock_guard<std::mutex> lock(gLock);
  const float d[3] = {x, y, z};
  std::string why;
  const bool ok = gEdit.adjust(unsigned(entry), part, pos, d, f0, f1, fade, &why, fadeOut);
  return env->NewStringUTF(ok ? "" : why.c_str());
}

// (DevJunior, 13.12.2026: the hand kept waving) the pose of `part` at frame `key` held over f0..f1 (a hand or foot
// against its shoulder or hip, by IK): "" done, "!..." done but out of reach, else why not
JNIEXPORT jstring JNICALL STUDIO(editHold)(JNIEnv *env, jclass, jint entry, jint part, jint key, jint f0, jint f1,
                                           jint fade, jint fadeOut) {
  std::lock_guard<std::mutex> lock(gLock);
  if (!gViewer.bindJoints()) return env->NewStringUTF("load a model first (Models tab)");
  const motionedit::Skeleton s = skeletonOf(gViewer);
  std::string why;
  if (!gEdit.hold(unsigned(entry), s, part, key, f0, f1, fade, &why, fadeOut)) return env->NewStringUTF(why.c_str());
  if (gEdit.lastReachMiss() > 5.0f) {
    char line[96];
    std::snprintf(line, sizeof(line), "!out of reach: up to %.0f mm short", double(gEdit.lastReachMiss()));
    return env->NewStringUTF(line);
  }
  return env->NewStringUTF("");
}

// IK: the hand or foot `end` (0 right hand, 1 left hand, 2 right foot, 3 left foot) moved by x, y, z mm (model space)
// over frames f0..f1 on the model's skeleton: "" done, "!..." done but out of reach, else why not
JNIEXPORT jstring JNICALL STUDIO(editReach)(JNIEnv *env, jclass, jint entry, jint end, jfloat x, jfloat y, jfloat z,
                                            jint f0, jint f1, jint fade, jint fadeOut) {
  std::lock_guard<std::mutex> lock(gLock);
  if (!gViewer.bindJoints()) return env->NewStringUTF("load a model first (Models tab)");
  const motionedit::Skeleton s = skeletonOf(gViewer);
  const float d[3] = {x, y, z};
  std::string why;
  if (!gEdit.reach(unsigned(entry), s, end, d, f0, f1, fade, &why, fadeOut)) return env->NewStringUTF(why.c_str());
  if (gEdit.lastReachMiss() > 5.0f) {
    char line[96];
    std::snprintf(line, sizeof(line), "!out of reach: up to %.0f mm short", double(gEdit.lastReachMiss()));
    return env->NewStringUTF(line);
  }
  return env->NewStringUTF("");
}

// cut: keeps frames f0..f1 of the animation ("" or why not)
JNIEXPORT jstring JNICALL STUDIO(editTrim)(JNIEnv *env, jclass, jint entry, jint f0, jint f1) {
  std::lock_guard<std::mutex> lock(gLock);
  std::string why;
  return env->NewStringUTF(gEdit.trim(unsigned(entry), f0, f1, &why) ? "" : why.c_str());
}

// op 0 delete frames f0..f1, 1 repeat them, 2 play them backwards (Editor::splice)
JNIEXPORT jstring JNICALL STUDIO(editSplice)(JNIEnv *env, jclass, jint entry, jint op, jint f0, jint f1, jint fade) {
  std::lock_guard<std::mutex> lock(gLock);
  std::string why;
  return env->NewStringUTF(
      gEdit.splice(unsigned(entry), re4::studio::motionedit::Editor::Splice(op), f0, f1, fade, &why) ? "" : why.c_str());
}

JNIEXPORT jstring JNICALL STUDIO(editSpeed)(JNIEnv *env, jclass, jint entry, jfloat speed) {
  std::lock_guard<std::mutex> lock(gLock);
  std::string why;
  return env->NewStringUTF(gEdit.retime(unsigned(entry), speed, &why) ? "" : why.c_str());
}

// how many steps can be undone after this one (-1: nothing was undone)
JNIEXPORT jint JNICALL STUDIO(editUndo)(JNIEnv *, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  return gEdit.undo() ? gEdit.undoCount() : -1;
}

// the edited archive written to `path` ("" or why not)
JNIEXPORT jstring JNICALL STUDIO(editSave)(JNIEnv *env, jclass, jstring path) {
  std::lock_guard<std::mutex> lock(gLock);
  if (!gEdit.isOpen()) return env->NewStringUTF("nothing open");
  std::ofstream o(text(env, path), std::ios::binary | std::ios::trunc);
  const auto b = gEdit.save();
  if (!o || !o.write(reinterpret_cast<const char *>(b.data()), std::streamsize(b.size()))) return env->NewStringUTF("cannot be written");
  return env->NewStringUTF("");
}

// the edited archive written to `path` and the animation `entry` of it on the model: "" or why not
JNIEXPORT jstring JNICALL STUDIO(editPreview)(JNIEnv *env, jclass, jstring path, jint entry) {
  std::lock_guard<std::mutex> lock(gLock);
  if (!gEdit.isOpen()) return env->NewStringUTF("nothing open");
  const std::string tail0 = " #" + std::to_string(entry);
  if (gPreviewReady) {
    // the viewer holds this archive's clips: only the edited one again (no file, no whole archive)
    for (int i = 0; i < gViewer.motionCount(); ++i) {
      const std::string n = gViewer.motionName(i);
      if (n.compare(0, 8, "edit.dat") != 0 || n.size() < tail0.size() ||
          n.compare(n.size() - tail0.size(), tail0.size(), tail0) != 0)
        continue;
      gViewer.replaceMotion(i, gEdit.clipBytes(unsigned(entry)));
      std::string why;
      if (gViewer.motion() != i && !gViewer.setMotion(i, &why)) return env->NewStringUTF(why.empty() ? "it does not fit" : why.c_str());
      return env->NewStringUTF("");
    }
  }
  const std::string file = text(env, path);
  {
    std::ofstream o(file, std::ios::binary | std::ios::trunc);
    const auto b = gEdit.save();
    if (!o || !o.write(reinterpret_cast<const char *>(b.data()), std::streamsize(b.size())))
      return env->NewStringUTF("cannot be written");
  }
  Archive a;
  std::string why;
  if (!a.open(file, &why, "edit.dat")) return env->NewStringUTF(why.c_str());
  gViewer.clearMotions();
  gViewer.addMotions(a, &why);
  gPreviewReady = true;
  const std::string tail = " #" + std::to_string(entry);
  for (int i = 0; i < gViewer.motionCount(); ++i) {
    const std::string n = gViewer.motionName(i);
    if (n.size() >= tail.size() && n.compare(n.size() - tail.size(), tail.size(), tail) == 0) {
      if (!gViewer.setMotion(i, &why)) return env->NewStringUTF(why.empty() ? "it does not fit this skeleton" : why.c_str());
      return env->NewStringUTF("");
    }
  }
  return env->NewStringUTF("the animation is not in the written file");
}

// the editor's handles in the view: the clip (-1 off), the chosen part (-1 none), the gizmo (1 move, 2 turn)
JNIEXPORT void JNICALL STUDIO(editOverlay)(JNIEnv *, jclass, jint entry, jint part, jint mode) {
  std::lock_guard<std::mutex> lock(gLock);
  gOverlayEntry = entry;
  gOverlayPart = part;
  gOverlayMode = mode;
}

// a touch (pixels in the view) against the last draw: 100 + axis on the gizmo, a handle's part, -1 nothing
JNIEXPORT jint JNICALL STUDIO(editPick)(JNIEnv *, jclass, jfloat x, jfloat y) {
  std::lock_guard<std::mutex> lock(gLock);
  const auto &o = gLastOptions;
  const auto &vp = gView.viewProjection();
  const float reach2 = 64.f * 64.f;  // a finger's width on a phone
  if (o.gizmo && o.selected >= 0) {
    for (std::size_t i = 0; i < o.handleParts.size(); ++i) {
      if (o.handleParts[i] != o.selected) continue;
      const auto &c = o.handles[i];
      const float g = GizmoSize(gLastCamera.distance);
      int best = -1;
      float bestD = reach2;
      for (int a = 0; a < 3; ++a) {
        const auto &ax = o.gizmoAxes[std::size_t(a)];
        // points along the arrow (move) or around the ring (turn)
        for (int k = 0; k <= 24; ++k) {
          std::array<float, 3> p;
          if (o.gizmo == 1 || o.gizmo == 3) {
            const float t = float(k) / 24.f;
            for (int q = 0; q < 3; ++q) p[std::size_t(q)] = c[std::size_t(q)] + ax[std::size_t(q)] * g * t;
            if (k < 6) continue;  // not at the joint itself (that picks the joint)
          } else {
            const auto &b0 = o.gizmoAxes[std::size_t((a + 1) % 3)], &b1 = o.gizmoAxes[std::size_t((a + 2) % 3)];
            const float t = 6.2831853f * float(k) / 24.f;
            for (int q = 0; q < 3; ++q)
              p[std::size_t(q)] = c[std::size_t(q)] + g * (std::cos(t) * b0[std::size_t(q)] + std::sin(t) * b1[std::size_t(q)]);
            // only the ring's half toward the viewer is drawn (and taken)
            const float cp = std::cos(gLastCamera.pitch);
            const std::array<float, 3> eye{gLastCamera.target[0] + gLastCamera.distance * cp * std::sin(gLastCamera.yaw),
                                           gLastCamera.target[1] + gLastCamera.distance * std::sin(gLastCamera.pitch),
                                           gLastCamera.target[2] + gLastCamera.distance * cp * std::cos(gLastCamera.yaw)};
            float facing = 0;
            for (int q = 0; q < 3; ++q)
              facing += (p[std::size_t(q)] - c[std::size_t(q)]) * (eye[std::size_t(q)] - c[std::size_t(q)]);
            if (facing < 0) continue;
          }
          float sp[2];
          if (!ToScreen(vp, gLastWidth, gLastHeight, p, sp)) continue;
          const float d = (sp[0] - x) * (sp[0] - x) + (sp[1] - y) * (sp[1] - y);
          if (d < bestD) bestD = d, best = a;
        }
      }
      if (best >= 0) return 100 + best;
    }
  }
  int best = -1;
  float bestD = reach2;
  for (std::size_t i = 0; i < o.handles.size(); ++i) {
    float sp[2];
    if (!ToScreen(vp, gLastWidth, gLastHeight, o.handles[i], sp)) continue;
    const float d = (sp[0] - x) * (sp[0] - x) + (sp[1] - y) * (sp[1] - y);
    if (d < bestD) bestD = d, best = o.handleParts[i];
  }
  return best;
}

// how far a drag on gizmo axis `axis` from (x0, y0) to (x1, y1) moves (mm, move) or turns (radians, turn)
JNIEXPORT jfloat JNICALL STUDIO(editDrag)(JNIEnv *, jclass, jint axis, jfloat x0, jfloat y0, jfloat x1, jfloat y1) {
  std::lock_guard<std::mutex> lock(gLock);
  const auto &o = gLastOptions;
  if (axis < 0 || axis > 2 || !o.gizmo) return 0;
  const auto &vp = gView.viewProjection();
  std::array<float, 3> c{};
  for (std::size_t i = 0; i < o.handleParts.size(); ++i)
    if (o.handleParts[i] == o.selected) c = o.handles[i];
  const auto &ax = o.gizmoAxes[std::size_t(axis)];
  const float g = GizmoSize(gLastCamera.distance);
  float sc[2], st[2];
  const std::array<float, 3> tip{c[0] + ax[0] * g, c[1] + ax[1] * g, c[2] + ax[2] * g};
  if (!ToScreen(vp, gLastWidth, gLastHeight, c, sc) || !ToScreen(vp, gLastWidth, gLastHeight, tip, st)) return 0;
  if (o.gizmo == 1 || o.gizmo == 3) {
    const float sx = st[0] - sc[0], sy = st[1] - sc[1], l2 = sx * sx + sy * sy;
    if (l2 < 4.f) return 0;  // the arrow points at the camera
    return ((x1 - x0) * sx + (y1 - y0) * sy) / l2 * g;
  }
  // turn: the angle swept around the joint on the screen, its sense by whether the axis points at the camera
  const float ax0 = x0 - sc[0], ay0 = y0 - sc[1], ax1 = x1 - sc[0], ay1 = y1 - sc[1];
  const float swept = std::atan2(ax0 * ay1 - ay0 * ax1, ax0 * ax1 + ay0 * ay1);
  const float cp = std::cos(gLastCamera.pitch);
  const std::array<float, 3> toEye{cp * std::sin(gLastCamera.yaw), std::sin(gLastCamera.pitch), cp * std::cos(gLastCamera.yaw)};
  const float facing = ax[0] * toEye[0] + ax[1] * toEye[1] + ax[2] * toEye[2];
  return facing >= 0 ? swept : -swept;
}

// a drag on the gizmo shown live (axis, mm or radians) and its end
JNIEXPORT void JNICALL STUDIO(editDragLive)(JNIEnv *, jclass, jint axis, jfloat amount) {
  std::lock_guard<std::mutex> lock(gLock);
  gDragOn = axis >= 0 && axis <= 3;  // 3: the size gizmo's middle cube
  gDragAxis = gDragOn ? axis : 0;
  gDragAmount = amount;
}

// a weapon in the hand for the weapon animations: the model `bin` (palette `tpl`, -1 its own) of a weapon archive on
// the right hand (part 10: the weapon model is made in its space); an empty path takes it away. "" or why not
JNIEXPORT jstring JNICALL STUDIO(editWeapon)(JNIEnv *env, jclass, jstring path, jstring name, jint bin, jint tpl) {
  std::lock_guard<std::mutex> lock(gLock);
  const std::string p = text(env, path);
  if (p.empty()) {
    if (gViewer.hasWeapon()) {
      gViewer.detachWeapon();
      gUpload = true;
    }
    return env->NewStringUTF("");
  }
  Archive a;
  std::string why;
  if (!a.open(p, &why, text(env, name))) return env->NewStringUTF(why.c_str());
  if (!gViewer.attachWeapon(a, unsigned(bin), tpl, 10, &why)) return env->NewStringUTF(why.c_str());
  gUpload = true;
  return env->NewStringUTF("");
}

// ---- the Combat tab (studio_combat.h)
// a pack's finish.dat (its fincam.dat, "" none) with the Ganado (an em10.drs's model `bin`, palette `tpl`) next to
// the Leon on the viewer (a head `head` on the Ganado, -1 none): "i\tname\tkind\tlast\tcamera(0/1)" per pair, or one
// line "!why"
JNIEXPORT jobjectArray JNICALL STUDIO(combatOpen)(JNIEnv *env, jclass, jstring finish, jstring fincam, jstring ganado,
                                                   jint bin, jint tpl, jint head) {
  std::lock_guard<std::mutex> lock(gLock);
  std::vector<std::string> rows;
  const std::string why = gCombat.open(gViewer, text(env, finish), text(env, fincam), text(env, ganado),
                                       unsigned(bin), tpl, head, &rows);
  if (!why.empty()) return strings(env, {"!" + why});
  gPreviewReady = false;  // the viewer's animations are the finishers' now
  log("combat: " + text(env, finish) + ": " + std::to_string(rows.size()) + " pairs");
  return strings(env, rows);
}

// the pair `i` on both models: "" or why not
JNIEXPORT jstring JNICALL STUDIO(combatSelect)(JNIEnv *env, jclass, jint i) {
  std::lock_guard<std::mutex> lock(gLock);
  return env->NewStringUTF(gCombat.select(gViewer, i).c_str());
}

// the tuning (melee/combat.cfg's text) the preview uses
JNIEXPORT void JNICALL STUDIO(combatTune)(JNIEnv *env, jclass, jstring cfg) {
  std::lock_guard<std::mutex> lock(gLock);
  gCombat.tune(text(env, cfg));
}

JNIEXPORT void JNICALL STUDIO(combatView)(JNIEnv *, jclass, jint view, jint shot, jint side) {
  std::lock_guard<std::mutex> lock(gLock);
  gCombat.view(view, shot, side);
}

JNIEXPORT void JNICALL STUDIO(combatClose)(JNIEnv *, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  gCombat.close(gViewer);
}

// ---- Edit › Model: the outfit's pictures

// the file the open archive was read from
JNIEXPORT jstring JNICALL STUDIO(archivePath)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  return env->NewStringUTF(gArchive.path().c_str());
}

// the pictures the shown outfit draws: "tpl\timage\twidth\theight\tpieces\tedited" (pieces: their names, ", ")
JNIEXPORT jobjectArray JNICALL STUDIO(paintList)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  std::map<std::pair<int, unsigned>, std::string> by;
  for (const auto &p : gViewer.pieceTextures()) {
    if (p.path != gArchive.path()) continue;
    for (unsigned i : p.used) {
      auto &names = by[{p.tpl, i}];
      const std::string label = p.label.empty() ? "#" + std::to_string(p.bin) : p.label;
      if (names.find(label) == std::string::npos) names += (names.empty() ? "" : ", ") + label;
    }
  }
  std::vector<std::string> out;
  for (const auto &[k, names] : by) {
    const re4::Texture *t = paintOriginal(k.first, k.second);
    if (!t || t->width * t->height <= 64) continue;  // the 8x8 grey of a model folded away (thinTpl)
    const auto it = gPaint.find(k);
    out.push_back(std::to_string(k.first) + "\t" + std::to_string(k.second) + "\t" + std::to_string(t->width) + "\t" +
                  std::to_string(t->height) + "\t" + names + "\t" +
                  (it != gPaint.end() && it->second.changes() ? "1" : "0"));
  }
  return strings(env, out);
}

// the picture as it is now, ARGB for a Bitmap: [width, height, pixels...] at most `side` on its longer side
JNIEXPORT jintArray JNICALL STUDIO(paintPixels)(JNIEnv *env, jclass, jint tpl, jint image, jint side) {
  std::lock_guard<std::mutex> lock(gLock);
  unsigned w = 0, h = 0;
  const auto px = paintNow(tpl, unsigned(image), w, h);
  if (px.empty()) return env->NewIntArray(0);
  unsigned ow = w, oh = h;
  if (side > 0 && std::max(w, h) > unsigned(side)) {
    const double k = double(side) / double(std::max(w, h));
    ow = std::max(1u, unsigned(w * k)), oh = std::max(1u, unsigned(h * k));
  }
  std::vector<jint> out(2 + std::size_t(ow) * oh);
  out[0] = jint(ow), out[1] = jint(oh);
  for (unsigned y = 0; y < oh; ++y)
    for (unsigned x = 0; x < ow; ++x) {
      const std::size_t q = (std::size_t(y * h / oh) * w + std::size_t(x * w / ow)) * 4;
      out[2 + std::size_t(y) * ow + x] =
          jint(std::uint32_t(px[q + 3]) << 24 | std::uint32_t(px[q]) << 16 | std::uint32_t(px[q + 1]) << 8 | px[q + 2]);
    }
  jintArray a = env->NewIntArray(jsize(out.size()));
  env->SetIntArrayRegion(a, 0, jsize(out.size()), out.data());
  return a;
}

// colours (hue in degrees; saturation, brightness and contrast as factors) and shine off of one picture
JNIEXPORT void JNICALL STUDIO(paintColour)(JNIEnv *, jclass, jint tpl, jint image, jfloat hue, jfloat sat,
                                           jfloat bright, jfloat contrast, jboolean matte) {
  std::lock_guard<std::mutex> lock(gLock);
  auto &e = gPaint[{tpl, unsigned(image)}];
  e.tpl = unsigned(tpl), e.image = unsigned(image);
  e.hue = hue, e.saturation = sat, e.brightness = bright, e.contrast = contrast, e.matte = matte;
  paintShow(tpl, unsigned(image));
}

// ARGB pixels to put in its place (any size, scaled to the picture's), or null: its own again
JNIEXPORT void JNICALL STUDIO(paintReplace)(JNIEnv *env, jclass, jint tpl, jint image, jintArray argb, jint w, jint h) {
  std::lock_guard<std::mutex> lock(gLock);
  auto &e = gPaint[{tpl, unsigned(image)}];
  e.tpl = unsigned(tpl), e.image = unsigned(image);
  e.replace.clear(), e.replaceWidth = e.replaceHeight = 0;
  if (argb && w > 0 && h > 0 && env->GetArrayLength(argb) >= w * h) {
    std::vector<jint> px(std::size_t(w) * std::size_t(h));
    env->GetIntArrayRegion(argb, 0, jsize(px.size()), px.data());
    e.replace.resize(px.size() * 4);
    for (std::size_t i = 0; i < px.size(); ++i) {
      const std::uint32_t c = std::uint32_t(px[i]);
      e.replace[i * 4] = std::uint8_t(c >> 16), e.replace[i * 4 + 1] = std::uint8_t(c >> 8),
      e.replace[i * 4 + 2] = std::uint8_t(c), e.replace[i * 4 + 3] = std::uint8_t(c >> 24);
    }
    e.replaceWidth = w, e.replaceHeight = h;
  }
  paintShow(tpl, unsigned(image));
}

// the brush's layer at the picture's size (ARGB; alpha: how much of its colour), or null: none
JNIEXPORT void JNICALL STUDIO(paintBrush)(JNIEnv *env, jclass, jint tpl, jint image, jintArray argb) {
  std::lock_guard<std::mutex> lock(gLock);
  auto &e = gPaint[{tpl, unsigned(image)}];
  e.tpl = unsigned(tpl), e.image = unsigned(image);
  e.brush.clear();
  const re4::Texture *t = paintOriginal(tpl, unsigned(image));
  if (argb && t && std::size_t(env->GetArrayLength(argb)) == std::size_t(t->width) * t->height) {
    std::vector<jint> px(std::size_t(t->width) * t->height);
    env->GetIntArrayRegion(argb, 0, jsize(px.size()), px.data());
    e.brush.resize(px.size() * 4);
    bool any = false;
    for (std::size_t i = 0; i < px.size(); ++i) {
      const std::uint32_t c = std::uint32_t(px[i]);
      e.brush[i * 4] = std::uint8_t(c >> 16), e.brush[i * 4 + 1] = std::uint8_t(c >> 8),
      e.brush[i * 4 + 2] = std::uint8_t(c), e.brush[i * 4 + 3] = std::uint8_t(c >> 24);
      any = any || (c >> 24) != 0;
    }
    if (!any) e.brush.clear();
  }
  paintShow(tpl, unsigned(image));
}

// one picture as the archive has it again
JNIEXPORT void JNICALL STUDIO(paintReset)(JNIEnv *, jclass, jint tpl, jint image) {
  std::lock_guard<std::mutex> lock(gLock);
  gPaint.erase({tpl, unsigned(image)});
  paintShow(tpl, unsigned(image));
}

// the edits' settings of one picture: [hue, saturation, brightness, contrast, matte, has picture, has brush]
JNIEXPORT jfloatArray JNICALL STUDIO(paintGet)(JNIEnv *env, jclass, jint tpl, jint image) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::PaintEdit e;
  const auto it = gPaint.find({tpl, unsigned(image)});
  if (it != gPaint.end()) e = it->second;
  const float v[7] = {e.hue, e.saturation, e.brightness, e.contrast, e.matte ? 1.f : 0.f, e.replace.empty() ? 0.f : 1.f,
                      e.brush.empty() ? 0.f : 1.f};
  jfloatArray a = env->NewFloatArray(7);
  env->SetFloatArrayRegion(a, 0, 7, v);
  return a;
}

// the open archive with every edit written into `out`: "ok\n" + the report, or why not
JNIEXPORT jstring JNICALL STUDIO(paintSave)(JNIEnv *env, jclass, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in;
  if (!ReadWhole(gArchive.path(), in, 64u * 1024 * 1024)) return env->NewStringUTF("the archive cannot be read again");
  std::vector<convert::PaintEdit> edits;
  // the models drawn with each palette (their parts lose the shine with "Shine off")
  std::map<int, std::vector<unsigned>> binsOf;
  for (const auto &p : gViewer.pieceTextures())
    if (p.path == gArchive.path()) binsOf[p.tpl].push_back(p.bin);
  for (const auto &[k, e] : gPaint) {
    if (!e.changes()) continue;
    convert::PaintEdit x = e;
    x.bins = binsOf[k.first];
    edits.push_back(std::move(x));
  }
  convert::Bytes data;
  std::string report, why;
  if (!convert::PaintSave(in, edits, data, report, &why)) return env->NewStringUTF(why.c_str());
  std::ofstream f(text(env, out), std::ios::binary);
  f.write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size()));
  if (!f) return env->NewStringUTF("cannot be written");
  log("model editor: " + report);
  return env->NewStringUTF(("ok\n" + report).c_str());
}

// ---- Edit › Model › Pieces: parts taken off, pieces of other outfits put on (studio_convert.cpp PieceHide / PieceTake)

static Archive gSource;  // the outfit pieces are taken from

static jobjectArray piecesOf(JNIEnv *env, const Archive &a, bool shownOnly) {
  std::vector<std::string> out;
  auto add = [&](unsigned bin, int tpl, const std::string &label) {
    const auto m = a.entry(bin);
    std::map<unsigned, int> regions, places;
    try {
      regions = pieces::PartRegions(m);
      places = pieces::PartPlaces(m);
    } catch (const std::exception &) {
    }
    for (const auto &[c, n] : convert::ModelColours(m))
      out.push_back(std::to_string(bin) + "\t" + label + "\t" + std::to_string(tpl) + "\t" + std::to_string(c) + "\t" +
                    std::to_string(n) + "\t" + std::to_string(regions.count(c) ? regions[c] : 0) + "\t" +
                    std::to_string(places.count(c) ? places[c] : 0));
  };
  if (shownOnly) {
    for (const auto &p : gViewer.pieceTextures())
      if (p.path == a.path()) add(p.bin, p.tpl, p.label.empty() ? "#" + std::to_string(p.bin) : p.label);
  } else {
    auto specs = GameParts(a.name(), a);
    if (specs.empty())
      for (unsigned b : a.of("BIN")) specs.push_back({b, -1, "Model #" + std::to_string(b)});
    for (const auto &sp : specs) add(sp.bin, sp.tpl >= 0 ? sp.tpl : a.paletteFor(sp.bin), sp.label);
  }
  return strings(env, out);
}

// the shown outfit's models and their parts: "entry\tpiece\ttpl\tcolour\tparts\tregion" (region: 0 the body, 1 the
// head, 2 the hands; pieces::PartRegions) + "\tplace" (pieces::PartPlaces)
JNIEXPORT jobjectArray JNICALL STUDIO(pieceParts)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  return piecesOf(env, gArchive, true);
}

// the places of the outfit a piece can go to (its models the game draws): "entry\tname\ttpl"
JNIEXPORT jobjectArray JNICALL STUDIO(pieceSlots)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  std::vector<std::string> out;
  for (const auto &p : GameParts(gArchive.name(), gArchive))
    out.push_back(std::to_string(p.bin) + "\t" + p.label + "\t" +
                  std::to_string(p.tpl >= 0 ? p.tpl : gArchive.paletteFor(p.bin)));
  return strings(env, out);
}

// another outfit to take pieces from: its models and parts as pieceParts, or one line "!why"
JNIEXPORT jobjectArray JNICALL STUDIO(sourceOpen)(JNIEnv *env, jclass, jstring path, jstring name) {
  std::lock_guard<std::mutex> lock(gLock);
  std::string why;
  // opened aside first (DevJunior, 12.12.2026: "the piece taken is not a model (0 bytes)": a source that could not be
  // read emptied the one open while the panel still listed its parts; the next Put on read nothing)
  Archive next;
  if (!next.open(text(env, path), &why, text(env, name))) return strings(env, {"!" + why});
  gSource = std::move(next);
  return piecesOf(env, gSource, false);
}

// a picture of that outfit, as paintPixels
JNIEXPORT jintArray JNICALL STUDIO(sourcePixels)(JNIEnv *env, jclass, jint tpl, jint image, jint side) {
  std::lock_guard<std::mutex> lock(gLock);
  re4::Texture t;
  try {
    t = re4::DecodeTpl(gSource.entry(unsigned(tpl)), unsigned(image));
  } catch (const std::exception &) {
  }
  if (t.rgba.empty() || !t.width || !t.height) return env->NewIntArray(0);
  unsigned w = t.width, h = t.height, ow = w, oh = h;
  if (side > 0 && std::max(w, h) > unsigned(side)) {
    const double k = double(side) / double(std::max(w, h));
    ow = std::max(1u, unsigned(w * k)), oh = std::max(1u, unsigned(h * k));
  }
  std::vector<jint> out(2 + std::size_t(ow) * oh);
  out[0] = jint(ow), out[1] = jint(oh);
  for (unsigned y = 0; y < oh; ++y)
    for (unsigned x = 0; x < ow; ++x) {
      const std::size_t q = (std::size_t(y * h / oh) * w + std::size_t(x * w / ow)) * 4;
      out[2 + std::size_t(y) * ow + x] = jint(std::uint32_t(t.rgba[q + 3]) << 24 | std::uint32_t(t.rgba[q]) << 16 |
                                              std::uint32_t(t.rgba[q + 1]) << 8 | t.rgba[q + 2]);
    }
  jintArray a = env->NewIntArray(jsize(out.size()));
  env->SetIntArrayRegion(a, 0, jsize(out.size()), out.data());
  return a;
}

// the open archive's bytes with the pictures' edits written in (the pieces' changes start from them)
static bool currentBytes(convert::Bytes &data, std::string &report, std::string &why) {
  convert::Bytes in;
  if (!ReadWhole(gArchive.path(), in, 64u * 1024 * 1024)) {
    why = "the archive cannot be read again";
    return false;
  }
  std::vector<convert::PaintEdit> edits;
  std::map<int, std::vector<unsigned>> binsOf;
  for (const auto &p : gViewer.pieceTextures())
    if (p.path == gArchive.path()) binsOf[p.tpl].push_back(p.bin);
  for (const auto &[k, e] : gPaint)
    if (e.changes()) {
      convert::PaintEdit x = e;
      x.bins = binsOf[k.first];
      edits.push_back(std::move(x));
    }
  if (edits.empty()) {
    data = std::move(in);
    return true;
  }
  return convert::PaintSave(in, edits, data, report, &why);
}

static jstring writeResult(JNIEnv *env, jstring out, bool ok, const convert::Bytes &data, const std::string &report,
                           const std::string &why) {
  if (!ok) return env->NewStringUTF(why.c_str());
  std::ofstream f(text(env, out), std::ios::binary);
  f.write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size()));
  if (!f) return env->NewStringUTF("cannot be written");
  log("model editor: " + report);
  return env->NewStringUTF(("ok\n" + report + std::to_string(data.size()) + " bytes\n").c_str());
}

// the shown outfit's model `entry` without its parts of these colours, written to `out`: "ok\n" + report, or why
JNIEXPORT jstring JNICALL STUDIO(pieceHide)(JNIEnv *env, jclass, jint entry, jintArray colours, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  std::set<unsigned> cs;
  if (colours) {
    std::vector<jint> v(std::size_t(env->GetArrayLength(colours)));
    env->GetIntArrayRegion(colours, 0, jsize(v.size()), v.data());
    for (jint c : v) cs.insert(unsigned(c));
  }
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) && convert::PieceHide(in, unsigned(entry), cs, data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// as pieceHide, and the room those parts took given back (`tpl` the palette they draw with)
JNIEXPORT jstring JNICALL STUDIO(pieceRemove)(JNIEnv *env, jclass, jint entry, jint tpl, jintArray colours, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  std::set<unsigned> cs;
  if (colours) {
    std::vector<jint> v(std::size_t(env->GetArrayLength(colours)));
    env->GetIntArrayRegion(colours, 0, jsize(v.size()), v.data());
    for (jint c : v) cs.insert(unsigned(c));
  }
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) &&
            convert::PieceRemove(in, gArchive.name(), unsigned(entry), unsigned(tpl), cs, data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// the shown outfit without what nothing in it draws, written to `out`
JNIEXPORT jstring JNICALL STUDIO(tidy)(JNIEnv *env, jclass, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) && convert::Tidy(in, gArchive.name(), data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// the shown outfit with one picture half as wide and as high, written to `out`
JNIEXPORT jstring JNICALL STUDIO(pictureHalf)(JNIEnv *env, jclass, jint tpl, jint image, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) &&
            convert::PictureHalf(in, unsigned(tpl), unsigned(image), data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// what takes the room in the shown outfit: first "bytes used\tthe most the game loads", then the largest models and
// pictures, "bytes\tentry\timage (-1 a model)\twidth\theight\tname"
JNIEXPORT jobjectArray JNICALL STUDIO(sizeList)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  std::vector<std::string> out;
  convert::Bytes in;
  if (!ReadWhole(gArchive.path(), in, 64u * 1024 * 1024)) return strings(env, out);
  out.push_back(std::to_string(convert::DataBytes(in)) + "\t" + std::to_string(convert::kPlayerMax));
  std::map<unsigned, std::string> names;
  for (const auto &p : GameParts(gArchive.name(), gArchive)) {
    names[p.bin] = p.label;
    if (p.tpl >= 0) {
      auto &n = names[unsigned(p.tpl)];
      if (n.find(p.label) == std::string::npos) n += (n.empty() ? "" : ", ") + std::string(p.label);
    }
  }
  try {
    for (const auto &s : convert::SizeList(in)) {
      if (out.size() > 24) break;
      out.push_back(std::to_string(s.bytes) + "\t" + std::to_string(s.entry) + "\t" + std::to_string(s.image) + "\t" +
                    std::to_string(s.width) + "\t" + std::to_string(s.height) + "\t" +
                    (names.count(s.entry) ? names[s.entry] : "#" + std::to_string(s.entry)));
    }
  } catch (const std::exception &) {
  }
  return strings(env, out);
}

// the source's head (head, face and hair) on the shown outfit in place of its own, written to `out`
JNIEXPORT jstring JNICALL STUDIO(headTake)(JNIEnv *env, jclass, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in, src, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why);
  if (ok && !ReadWhole(gSource.path(), src, 64u * 1024 * 1024)) ok = false, why = "the source cannot be read again";
  ok = ok && convert::HeadTake(in, gArchive.name(), src, gSource.name(), data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// the shown outfit's hips, thighs and knees hung anew on their bones, written to `out`
JNIEXPORT jstring JNICALL STUDIO(legWeights)(JNIEnv *env, jclass, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) && convert::LegWeights(in, gArchive.name(), data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// the shown outfit in the place of another archive of the same character (`base` its file, `baseName` pl11.drs ...), written to `out`
JNIEXPORT jstring JNICALL STUDIO(outfitOnto)(JNIEnv *env, jclass, jstring base, jstring baseName, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in, other, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why);
  if (ok && !ReadWhole(text(env, base), other, 64u * 1024 * 1024)) ok = false, why = "the disc's file cannot be read";
  ok = ok && convert::OutfitOnto(in, gArchive.name(), other, text(env, baseName), data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// the shown outfit's piece (model `entry`, colour picture `colour`, palette `tpl`) taken apart into the garments that
// only share its picture, written to `out`: "ok\n" + report, or why ("one-piece": nothing to take apart)
JNIEXPORT jstring JNICALL STUDIO(pieceSplit)(JNIEnv *env, jclass, jint entry, jint colour, jint tpl, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) &&
            convert::PieceSplit(in, unsigned(entry), unsigned(colour), unsigned(tpl), data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// the source's model `srcEntry` (palette `srcTpl`; its parts of these colours, all when empty) as the shown outfit's
// entry `into` (palette `intoTpl`) — added to what it draws when `add` — written to `out`: "ok\n" + report, or why
JNIEXPORT jstring JNICALL STUDIO(pieceTake)(JNIEnv *env, jclass, jint srcEntry, jint srcTpl, jintArray colours,
                                            jint into, jint intoTpl, jboolean add, jboolean arms, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  std::set<unsigned> cs;
  if (colours) {
    std::vector<jint> v(std::size_t(env->GetArrayLength(colours)));
    env->GetIntArrayRegion(colours, 0, jsize(v.size()), v.data());
    for (jint c : v) cs.insert(unsigned(c));
  }
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why);
  // the piece and its palette as the list of its parts read them
  convert::Bytes model = gSource.entry(unsigned(srcEntry));
  const convert::Bytes palette = gSource.entry(unsigned(srcTpl));
  // (01.01.2027) a piece of another character: onto this one's bones
  if (ok && !model.empty() && model.size() > 0x19 && gSource.entry(0).size() > 0x19 && model[0x19] >= gSource.entry(0)[0x19]) {
    try {
      bool moved = false;
      model = convert::OntoSkeleton(model, gSource.entry(0), gArchive.entry(0), &moved);
      if (moved) report += "the piece fitted to this character's bones\n";
    } catch (const std::exception &x) {
      ok = false, why = x.what();
    }
  }
  if (ok && model.empty()) ok = false, why = "the source is no longer open (pick the outfit to take from again)";
  ok = ok && (add || arms ? convert::PieceAdd(in, model, palette, cs, unsigned(into), unsigned(intoTpl), data, report,
                                             &why, arms)
                 : convert::PieceTake(in, model, palette, cs, unsigned(into), unsigned(intoTpl), data, report, &why));
  return writeResult(env, out, ok, data, report, why);
}

// Leon's eight hands and their palette from the source (gSource) into the shown outfit, written to `out`
JNIEXPORT jstring JNICALL STUDIO(handsTake)(JNIEnv *env, jclass, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in, data;
  std::string report, why;
  convert::Bytes src;
  bool ok = currentBytes(in, report, why);
  if (ok && !ReadWhole(gSource.path(), src, 64u * 1024 * 1024)) ok = false, why = "the source cannot be read again";
  ok = ok && convert::HandsTake(in, src, data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// the shown outfit with the hands of its own body cut off at the wrists (the game's eight hands stay), to `out`
JNIEXPORT jstring JNICALL STUDIO(handsCut)(JNIEnv *env, jclass, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) && convert::HandsCut(in, data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// the shown outfit without Leon's eight hand models (the body's own hands stay), written to `out`
JNIEXPORT jstring JNICALL STUDIO(handsHide)(JNIEnv *env, jclass, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) && convert::HandsHide(in, data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// the shown outfit's model `inner` kept under model `cover` (every part of each), written to `out`
JNIEXPORT jstring JNICALL STUDIO(pieceUnder)(JNIEnv *env, jclass, jint inner, jint cover, jfloat depth, jfloat reach,
                                             jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) &&
            pieces::PushUnder(in, unsigned(inner), {}, unsigned(cover), {}, depth, reach, data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// the shown outfit's model `entry` without its triangles on the arms beyond `from` (0 shoulder, 1 elbow, 2 wrist) in
// its parts of these colours (all when empty), written to `out`
JNIEXPORT jstring JNICALL STUDIO(pieceCut)(JNIEnv *env, jclass, jint entry, jintArray colours, jfloat from, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  std::set<unsigned> cs;
  if (colours) {
    std::vector<jint> v(std::size_t(env->GetArrayLength(colours)));
    env->GetIntArrayRegion(colours, 0, jsize(v.size()), v.data());
    for (jint c : v) cs.insert(unsigned(c));
  }
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) && convert::PieceCut(in, unsigned(entry), cs, from, data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// as pieceCut for the legs (0 hip, 1 knee, 2 ankle); `feet` below 1: nothing cut, the feet that much smaller
JNIEXPORT jstring JNICALL STUDIO(pieceLegs)(JNIEnv *env, jclass, jint entry, jintArray colours, jfloat from, jfloat feet,
                                            jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  std::set<unsigned> cs;
  if (colours) {
    std::vector<jint> v(std::size_t(env->GetArrayLength(colours)));
    env->GetIntArrayRegion(colours, 0, jsize(v.size()), v.data());
    for (jint c : v) cs.insert(unsigned(c));
  }
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) &&
            convert::PieceLegs(in, unsigned(entry), cs, from, feet, data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

static pieces::Shape shapeOf(JNIEnv *env, jfloatArray values);
static std::set<unsigned> setOf(JNIEnv *env, jintArray a) {
  std::set<unsigned> r;
  if (!a) return r;
  std::vector<jint> v(std::size_t(env->GetArrayLength(a)));
  env->GetIntArrayRegion(a, 0, jsize(v.size()), v.data());
  for (jint x : v) r.insert(unsigned(x));
  return r;
}
// the shown outfit's models `models` reshaped (studio_pieces.h Shape), written to `out`
JNIEXPORT jstring JNICALL STUDIO(pieceShape)(JNIEnv *env, jclass, jintArray models, jfloatArray values,
                                             jintArray colours, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  std::vector<unsigned> ms;
  if (models) {
    std::vector<jint> v(std::size_t(env->GetArrayLength(models)));
    env->GetIntArrayRegion(models, 0, jsize(v.size()), v.data());
    for (jint m : v) ms.push_back(unsigned(m));
  }
  gViewer.previewClear();
  const pieces::Shape sh = shapeOf(env, values);
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) && pieces::ShapeAdjust(in, ms, sh, data, report, &why, setOf(env, colours));
  return writeResult(env, out, ok, data, report, why);
}

static std::map<unsigned, pieces::SkinnedModelView> gShapeViews;  // the open archive's models as loaded
static std::string gShapeViewsOf;

static pieces::Shape shapeOf(JNIEnv *env, jfloatArray values) {
  pieces::Shape sh;
  if (values && env->GetArrayLength(values) >= 8) {
    float v[8];
    env->GetFloatArrayRegion(values, 0, 8, v);
    sh.arms = v[0], sh.forearms = v[1], sh.shoulders = v[2], sh.width = v[3], sh.chest = v[4], sh.waist = v[5],
    sh.legs = v[6], sh.thick = v[7];
  }
  // the gizmo's placement: move x y z, size x y z, turn (3×3 row-major)
  if (values && env->GetArrayLength(values) >= 23) {
    float v[15];
    env->GetFloatArrayRegion(values, 8, 15, v);
    for (int k = 0; k < 3; ++k) sh.move[std::size_t(k)] = v[k], sh.size[std::size_t(k)] = v[3 + k];
    for (int k = 0; k < 9; ++k) sh.turn[std::size_t(k)] = v[6 + k];
  }
  if (values && env->GetArrayLength(values) >= 25) {  // smooth (rounds), length (mm)
    float v[2];
    env->GetFloatArrayRegion(values, 23, 2, v);
    sh.smooth = int(std::lround(v[0])), sh.length = v[1];
  }
  if (values && env->GetArrayLength(values) >= 27) {  // hips, calves
    float v[2];
    env->GetFloatArrayRegion(values, 25, 2, v);
    sh.hips = v[0], sh.calves = v[1];
  }
  if (values && env->GetArrayLength(values) >= 28) {  // the chest's front
    float v = 1;
    env->GetFloatArrayRegion(values, 27, 1, &v);
    sh.pecs = v;
  }
  if (values && env->GetArrayLength(values) >= 29) {  // the back of the hips
    float v = 1;
    env->GetFloatArrayRegion(values, 28, 1, &v);
    sh.glutes = v;
  }
  return sh;
}

// the shapes shown at once on the models (nothing written): `whole` ([arms … thick, placement], studio_pieces Shape) on
// the models `models`, then `piece` on the parts of colour `pieceColour` of model `pieceModel` (-1 none; the gizmo
// stands on them); all models as loaded again when `models` is null
JNIEXPORT void JNICALL STUDIO(shapePreview)(JNIEnv *env, jclass, jintArray models, jfloatArray whole, jint pieceModel,
                                            jint pieceColour, jfloatArray piece) {
  std::lock_guard<std::mutex> lock(gLock);
  gViewer.previewClear();
  gPieceHandleOn = false;
  if (!models) {  // the panel opened or closed: the models may have changed since
    gShapeViews.clear();
    return;
  }
  if (gShapeViewsOf != gArchive.path()) gShapeViews.clear(), gShapeViewsOf = gArchive.path();
  const pieces::Shape all = shapeOf(env, whole), one = shapeOf(env, piece);
  std::set<unsigned> ms;
  {
    std::vector<jint> v(std::size_t(env->GetArrayLength(models)));
    env->GetIntArrayRegion(models, 0, jsize(v.size()), v.data());
    for (jint m : v) ms.insert(unsigned(m));
  }
  if (all.none()) ms.clear();
  if (pieceModel >= 0) ms.insert(unsigned(pieceModel));
  for (unsigned m : ms) {
    auto it = gShapeViews.find(m);
    if (it == gShapeViews.end()) {
      try {
        it = gShapeViews.emplace(m, pieces::ViewOf(gArchive.entry(m))).first;
      } catch (const std::exception &) {
        continue;
      }
    }
    pieces::SkinnedModelView view = it->second;
    bool changed = false;
    if (!all.none()) {
      auto pos = pieces::ShapePositions(view, all);
      if (!pos.empty()) view.positions = std::move(pos), changed = true;
    }
    if (int(m) == pieceModel && pieceColour >= 0) {
      const std::set<unsigned> only{unsigned(pieceColour)};
      const auto c = pieces::PartsCentre(view, only);
      for (std::size_t k = 0; k < 3; ++k) gPieceHandle[k] = c[k] + float(one.move[k]);
      gPieceHandleOn = true;
      if (!one.none()) {
        auto pos = pieces::ShapePositions(view, one, only);
        if (!pos.empty()) view.positions = std::move(pos), changed = true;
      }
    }
    if (changed) gViewer.previewPositions(gArchive.path(), m, view.positions);
  }
}

// the model editor's part under a touch on the view (pixels): "model:colour", "" none
JNIEXPORT jstring JNICALL STUDIO(pickPart)(JNIEnv *env, jclass, jfloat x, jfloat y) {
  std::lock_guard<std::mutex> lock(gLock);
  std::array<float, 3> n, dir;
  if (!ScreenRay(gView.viewProjection(), gLastWidth, gLastHeight, x, y, n, dir)) return env->NewStringUTF("");
  std::string path;
  unsigned bin = 0;
  int colour = -1;
  if (!gViewer.pickPart(n, dir, path, bin, colour) || path != gArchive.path() || colour < 0) return env->NewStringUTF("");
  return env->NewStringUTF((std::to_string(bin) + ":" + std::to_string(colour)).c_str());
}

// (DevJunior, 11.12.2026) a row of bullets on the chest added to model `into` (palette `intoTpl`)
JNIEXPORT jstring JNICALL STUDIO(accessoryBullets)(JNIEnv *env, jclass, jint into, jint intoTpl, jint count,
                                                  jfloat spacing, jfloat height, jfloat size, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  gViewer.previewClear();
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) && convert::AccessoryBullets(in, unsigned(into), unsigned(intoTpl), count,
                                                                       spacing, height, size, data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// a T-shirt with a V neck made from a torso piece (model, colour, its palette), added to model `into`
// skinEntry >= 0: the neck and V from that part (entry, its palette, colour) of the outfit opened to take from
JNIEXPORT jstring JNICALL STUDIO(tshirtMake)(JNIEnv *env, jclass, jint model, jint colour, jint tpl, jint into,
                                            jint intoTpl, jfloat vDepth, jint skinEntry, jint skinTpl,
                                            jint skinColour, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  gViewer.previewClear();
  convert::Bytes in, data, skin, skinPal;
  std::string report, why;
  if (skinEntry >= 0) {
    try {
      skin = gSource.entry(unsigned(skinEntry));
      skinPal = gSource.entry(unsigned(skinTpl));
    } catch (const std::exception &x) {
      why = std::string("the skin's outfit: ") + x.what();
      return writeResult(env, out, false, data, report, why);
    }
  }
  bool ok = currentBytes(in, report, why) &&
            convert::TShirtFrom(in, unsigned(model), unsigned(colour), tpl, unsigned(into), unsigned(intoTpl), vDepth,
                                data, report, &why, skin, skinPal, skinEntry >= 0 ? skinColour : -1);
  return writeResult(env, out, ok, data, report, why);
}

// parts of the open outfit not drawn ("model:colour" each; null or empty: all drawn)
JNIEXPORT void JNICALL STUDIO(partsHidden)(JNIEnv *env, jclass, jobjectArray parts) {
  std::lock_guard<std::mutex> lock(gLock);
  std::set<std::pair<int, int>> hide;
  for (jsize i = 0; parts && i < env->GetArrayLength(parts); ++i) {
    auto *js = static_cast<jstring>(env->GetObjectArrayElement(parts, i));
    const std::string s = text(env, js);
    env->DeleteLocalRef(js);
    unsigned model = 0;
    int colour = -1;
    if (std::sscanf(s.c_str(), "%u:%d", &model, &colour) != 2) continue;
    const int k = gViewer.pieceOf(gArchive.path(), model);
    if (k >= 0) hide.insert({k, colour});
  }
  gViewer.setHidden(std::move(hide));
}

// one part of the open outfit drawn tinted (the model editor's pick); model -1: none
JNIEXPORT void JNICALL STUDIO(highlightPart)(JNIEnv *, jclass, jint model, jint colour) {
  std::lock_guard<std::mutex> lock(gLock);
  if (model < 0) {
    gViewer.setHighlight(-1);
    return;
  }
  gViewer.setHighlight(gViewer.pieceOf(gArchive.path(), unsigned(model)), colour);
}

// the parts as layers ("level:model:colour" each, level 1 the lowest): grow, each level made to fit over those below;
// otherwise each kept under those above; written to `out`
JNIEXPORT jstring JNICALL STUDIO(layersApply)(JNIEnv *env, jclass, jobjectArray parts, jboolean grow, jfloat gap,
                                              jfloat reach, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  std::vector<pieces::Layer> layers;
  for (jsize i = 0; parts && i < env->GetArrayLength(parts); ++i) {
    auto *js = static_cast<jstring>(env->GetObjectArrayElement(parts, i));
    const std::string s = text(env, js);
    env->DeleteLocalRef(js);
    unsigned level = 0, model = 0, colour = 0;
    if (std::sscanf(s.c_str(), "%u:%u:%u", &level, &model, &colour) != 3) continue;
    layers.push_back({model, colour, int(level)});
  }
  gViewer.previewClear();
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) && pieces::ApplyLayers(in, layers, grow, gap, reach, data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

// the gizmo on the picked layer: 0 none, 1 move, 2 turn, 3 size (shown where shapePreview put it)
JNIEXPORT void JNICALL STUDIO(pieceGizmo)(JNIEnv *, jclass, jint mode) {
  std::lock_guard<std::mutex> lock(gLock);
  gPieceMode = mode;
}

// the gizmo's arrows' length (mm) on the view now
JNIEXPORT jfloat JNICALL STUDIO(gizmoSize)(JNIEnv *, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  return GizmoSize(gLastCamera.distance);
}

// of those parts of model `entry` only the neck kept (`from`: 0 the chest, 1 the neck, 2 the head)
JNIEXPORT jstring JNICALL STUDIO(pieceNeck)(JNIEnv *env, jclass, jint entry, jintArray colours, jfloat from, jstring out) {
  std::lock_guard<std::mutex> lock(gLock);
  convert::Bytes in, data;
  std::string report, why;
  bool ok = currentBytes(in, report, why) &&
            convert::PieceNeck(in, unsigned(entry), setOf(env, colours), from, data, report, &why);
  return writeResult(env, out, ok, data, report, why);
}

JNIEXPORT jstring JNICALL STUDIO(lastError)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  return env->NewStringUTF(gError.c_str());
}

JNIEXPORT jobjectArray JNICALL STUDIO(motionNames)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  std::vector<std::string> out;
  for (int i = 0; i < gViewer.motionCount(); ++i) out.push_back(gViewer.motionName(i));
  return strings(env, out);
}

// "" or why the animation does not fit the model
JNIEXPORT jstring JNICALL STUDIO(setMotion)(JNIEnv *env, jclass, jint clip) {
  std::lock_guard<std::mutex> lock(gLock);
  std::string why;
  const bool ok = gViewer.setMotion(clip, &why);
  return env->NewStringUTF(ok ? "" : (why.empty() ? "it does not fit this skeleton" : why.c_str()));
}

JNIEXPORT jfloat JNICALL STUDIO(motionLength)(JNIEnv *, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  return gViewer.motionLength();
}

// the share of the root's travel shown with the root free (the Combat tab's fists: their "step")
JNIEXPORT void JNICALL STUDIO(setTravel)(JNIEnv *, jclass, jfloat share) {
  std::lock_guard<std::mutex> lock(gLock);
  gViewer.setTravel(share);
}

// a combo's next blow from where the last one left Leon ("" or why not)
JNIEXPORT jstring JNICALL STUDIO(carryInto)(JNIEnv *env, jclass, jint clip) {
  std::lock_guard<std::mutex> lock(gLock);
  std::string why;
  const bool ok = gViewer.carryInto(clip, gViewer.rootPlace(), &why);
  return env->NewStringUTF(ok ? "" : (why.empty() ? "it does not fit this skeleton" : why.c_str()));
}

// the Combat tab's "Camera": the follow camera of `cfg` (melee/camera.cfg's text) with the stick looking `look` degrees
// up, `run` 0..1 running; `through` seen through it, else drawn in the free view
JNIEXPORT void JNICALL STUDIO(followView)(JNIEnv *env, jclass, jstring cfg, jfloat look, jfloat run,
                                          jboolean through) {
  const char *text = cfg ? env->GetStringUTFChars(cfg, nullptr) : nullptr;
  re4cam::Tuning t;
  re4cam::parse(text ? text : "", text ? std::strlen(text) : 0, &t);
  if (text) env->ReleaseStringUTFChars(cfg, text);
  re4cam::Ofs gc;
  re4cam::gameStanding(look, &gc);
  std::lock_guard<std::mutex> lock(gLock);
  re4cam::shape(t, gc, run, &gFollow);
  gFollowOn = true;
  gFollowThrough = through;
}

JNIEXPORT void JNICALL STUDIO(followOff)(JNIEnv *, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  gFollowOn = false;
}

// the fists' hit mark (whole/runtime/fists_cfg.h shapeOf, as the game's strike takes it): part -1 none; kind 0 auto,
// 1 punch, 2 kick; reach mm (<0 the kind's default); on frame `hit` (bright within a frame of it, faint else)
JNIEXPORT void JNICALL STUDIO(fistsMark)(JNIEnv *, jclass, jint part, jint kind, jfloat reach, jfloat hit) {
  std::lock_guard<std::mutex> lock(gLock);
  gFistPart = part;
  gFistKind = kind;
  gFistReach = reach;
  gFistHit = hit;
}

JNIEXPORT void JNICALL STUDIO(setInPlace)(JNIEnv *, jclass, jboolean on) {
  std::lock_guard<std::mutex> lock(gLock);
  gViewer.setInPlace(on);
}

// the camera that frames the model: target x, y, z and the distance
JNIEXPORT jfloatArray JNICALL STUDIO(frameModel)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  const Camera c = gViewer.hasModel() ? FrameBounds(gViewer.restMinimum(), gViewer.restMaximum()) : Camera{};
  const float v[4] = {c.target[0], c.target[1], c.target[2], c.distance};
  jfloatArray out = env->NewFloatArray(4);
  env->SetFloatArrayRegion(out, 0, 4, v);
  return out;
}

// "parts · triangles · height"
JNIEXPORT jstring JNICALL STUDIO(info)(JNIEnv *env, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  if (!gViewer.hasModel()) return env->NewStringUTF("");
  char line[160];
  std::snprintf(line, sizeof(line), "%u bones · %zu triangles · %zu pieces · %.0f mm tall", gViewer.parts(),
                gViewer.triangles(), gViewer.pieces().size(), double(gViewer.restMaximum()[1] - gViewer.restMinimum()[1]));
  return env->NewStringUTF(line);
}

// GL thread: a new surface (a new context: everything on the GPU again)
JNIEXPORT void JNICALL STUDIO(surfaceCreated)(JNIEnv *, jclass) {
  std::lock_guard<std::mutex> lock(gLock);
  std::string why;
  gViewReady = gView.create(&why);
  if (!gViewReady) log("GL: " + why);
  gUpload = true;
}

// GL thread: the pose at `frame` and the picture. flags: 1 grid, 2 axes, 4 skeleton, 8 textures
JNIEXPORT void JNICALL STUDIO(draw)(JNIEnv *, jclass, jint width, jint height, jfloat yaw, jfloat pitch,
                                    jfloat distance, jfloat tx, jfloat ty, jfloat tz, jint flags, jfloat frame) {
  std::lock_guard<std::mutex> lock(gLock);
  if (!gViewReady) return;
  if (gUpload) {
    gView.upload(gViewer);
    gUpload = false;
  }
  if (gDragOn && gOverlayEntry >= 0 && gOverlayPart >= 0 && gViewer.bindJoints()) {
    // the drag shown live: the editor's pose before and after the change at this frame, the viewer's bones moved by it
    // (the viewer's pose is the editor's placed by the root: G = viewer[0] · editor[0]^-1)
    const auto skel = skeletonOf(gViewer);
    float d[3] = {0, 0, 0};
    d[gDragAxis] = gDragAmount;
    std::vector<motionedit::Matrix> before, after;
    if (gEdit.posePreview(unsigned(gOverlayEntry), frame, skel, gOverlayMode, gOverlayPart, d, before, after)) {
      gViewer.poseEdited(frame, [&](std::vector<re4::Matrix34> &bones) {
        if (bones.empty() || before.empty()) return;
        const auto &v = bones[0];
        const auto &e = before[0];
        // e^-1 (rotation and place)
        const motionedit::Matrix ei{e[0], e[4], e[8], -(e[0] * e[3] + e[4] * e[7] + e[8] * e[11]),
                                    e[1], e[5], e[9], -(e[1] * e[3] + e[5] * e[7] + e[9] * e[11]),
                                    e[2], e[6], e[10], -(e[2] * e[3] + e[6] * e[7] + e[10] * e[11])};
        auto mul = [](const std::array<float, 12> &a, const std::array<float, 12> &b) {
          std::array<float, 12> o{};
          for (int r = 0; r < 3; ++r)
            for (int c2 = 0; c2 < 4; ++c2) {
              float x = c2 == 3 ? a[std::size_t(r * 4 + 3)] : 0.f;
              for (int k = 0; k < 3; ++k) x += a[std::size_t(r * 4 + k)] * b[std::size_t(k * 4 + c2)];
              o[std::size_t(r * 4 + c2)] = x;
            }
          return o;
        };
        const auto G = mul(v, ei);
        for (std::size_t p = 0; p < bones.size() && p < after.size(); ++p) bones[p] = mul(G, after[p]);
      });
    } else {
      gViewer.pose(frame);
    }
  } else {
    gViewer.pose(frame);
  }
  Camera c;
  c.yaw = yaw;
  c.pitch = pitch;
  c.distance = distance;
  c.target = {tx, ty, tz};
  ViewOptions o;
  const Viewer *partner = gCombat.prepare(gViewer, frame, gView, c, o);
  fistsLines(gViewer, frame, o.extraLines);
  if (gFollowOn && gFollowThrough) {
    c.fixed = true;
    c.eye = {gFollow.cam[0], gFollow.cam[1], gFollow.cam[2]};
    c.target = {gFollow.target[0], gFollow.target[1], gFollow.target[2]};
    c.up = {0, 1, 0};
    c.fovy = gFollow.fov * 0.017453292f;
  } else if (gFollowOn) {
    auto line = [&](const float *a, const float *b, std::array<float, 4> col) {
      o.extraLines.insert(o.extraLines.end(), {a[0], a[1], a[2], col[0], col[1], col[2], col[3], b[0], b[1], b[2],
                                               col[0], col[1], col[2], col[3]});
    };
    float t[3];
    for (int k = 0; k < 3; ++k) t[k] = gFollow.cam[k] + (gFollow.target[k] - gFollow.cam[k]) * 0.35f;
    line(gFollow.cam, t, {1.f, 0.85f, 0.2f, 1.f});
    line(gFollow.cam, gFollow.close, {0.4f, 0.8f, 1.f, 1.f});
    for (int ax = 0; ax < 3; ++ax) {
      float a[3] = {gFollow.cam[0], gFollow.cam[1], gFollow.cam[2]}, b[3] = {a[0], a[1], a[2]};
      a[ax] -= 60.f;
      b[ax] += 60.f;
      line(a, b, {1.f, 0.85f, 0.2f, 1.f});
    }
  }
  o.grid = flags & 1;
  o.axes = flags & 2;
  o.skeleton = flags & 4;
  o.textured = flags & 8;
  gOverlayFrame = frame;
  overlayOf(o);
  if (gPieceMode > 0 && gPieceHandleOn && gOverlayEntry < 0) {
    o.handles = {gPieceHandle};
    o.handleParts = {0};
    o.selected = 0;
    o.gizmo = gPieceMode;
  }
  o.activeAxis = gDragOn ? gDragAxis : -1;
  gView.draw(gViewer, width, height, c, o, partner);
  gLastCamera = c;
  gLastWidth = std::max(1, int(width));
  gLastHeight = std::max(1, int(height));
  gLastOptions = o;
}

}  // extern "C"
