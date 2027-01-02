// The finishers' cameras (wish of DevJunior, 29.11.2026: "can we have the finishers' cameras?", "yes, with the ones we
// have"): the PC mod's camera tracks (its re9_pair_camera.lua, 0.2.0) for its own pairs, from a mod pack's
// melee/fincam.dat next to melee/finish.dat (port/tools/finisher_cameras.py). Without the file: the game's camera, as
// before. Compiled with the game's flags into libre4_main (re4_gamehooks_obj).
//  - runtime/finisher.cpp plFinish tells re4_finish_cam_frame each game frame which finisher plays and its frame; patch
//    0963 (game/camera.cpp CameraMove) asks re4_finish_camera after the game's camera control: then the camera stands
//    where the track has it, in the frame of Leon's place and heading on this frame (the file holds it so, the pair's
//    root motion taken out), with the track's field of view.
//  - In and out over kBlend game frames (the mod's 10 frames at 60 fps) from and to the game's own camera: the end of
//    the track (its endFrame or the pair's cancel frame), the pair cut short (Leon grabbed, the cancel taken), Leon gone.
//  - (02.01.2027) The long guns' pairs (c3c, c4b2) and those Leon turns far in: a steady camera of our own (holdCamera).
//  - Walls (the mod's sight check): from a point over Leon's shoulders (kPivot) to the camera, lengthened by kMargin,
//    the game's camera collision and its sight collision; the camera pulled in along that line to where it is free
//    (bisection), and let out again slowly (kLetOut a frame). Pulled under kMinK in the first frames: the game's camera
//    for this finisher (the mod: "sight blocked"); later under kMinK: out early.
#include "shop_file.h"
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "camera.h"
#include "atari.h"
#include "math_sub_decl.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "combat_cfg.h"

extern GLOBAL_WK* pG;

extern "C" void re4_log(const char* fmt, ...);
extern "C" const char* re4_mod_finish_path(void);  // runtime/dvd.cpp
extern "C" const char* re4_mod_fists_path(void);   // runtime/dvd.cpp
extern "C" int re4_melee_kick_clip(const void* mot);  // runtime/melee.cpp
extern "C" const re4combat::Tuning* re4_combat_tuning(unsigned* version);  // runtime/combat_tuning.cpp

extern "C" int re4_plays_as_leon(void);  // runtime/cheats.cpp: Leon, or HUNK in the story (his skeleton and motions)
namespace {

const int kMaxCams = 32;
const long kMaxBytes = 0x40000;   // the file at most (11 tracks: 24 KB)
const f32 kBlend = 5.0f;          // game frames in and out
const Vec kPivot = {0.0f, 1490.0f, 560.0f};  // the mod's (0, 1.2, 0.45) m in Leon's frame, the pairs' 1244 mm a metre
const f32 kMargin = 310.0f;       // the mod's 0.25 m kept from a wall
const f32 kMinK = 0.5f;           // the mod's: pulled in further, no camera
const f32 kLetOut = 0.08f;        // a frame, back out after a wall
const int kSightWait = 3;         // game frames the first checks decide in
// the RE9 mod's action shots of the kick, the parry and the escape (kickCamera): off since 03.12.2026 (DevJunior:
// "las cámaras dramáticas que no sean de Resident Evil 4 o 6 quitarlas"): the game's own camera for them; the
// tracks of fincam.dat (since then Resident Evil 6's own, port/tools/re6_cameras.py) stay
const bool kActionShots = false;

struct Cam {
    char name[17];
    u16 n, last;
    const u8* data;  // n times 10 big-endian floats: place, look, up (Leon's frame), field of view
};

char gLoaded[1600];
u8* gBuf;
Cam gCams[kMaxCams];
int gCount;

// the pair plFinish plays this frame (any, with a track or not: the escapes get the action shot)
const char* gPlayName;
u32 gPlayTick;
// this frame's finisher (re4_finish_cam_frame), taken by re4_finish_camera
const Cam* gNow;
f32 gNowFrame;
int gNowLast = -1;     // the caller's end of the track (runtime/fists.cpp: its fists.cfg), -1 the file's
int gEnd = -1;         // the playing track's
// one track straight after another (a combo's next blow): from where the camera stood, not from the game's
int gCross;            // frames left
Vec gShownPos, gShownLook, gShownUp;
f32 gShownFov;
bool gShown;           // the camera stood on a track last frame
// the camera playing
const Cam* gCam;
bool gRefused;         // the sight check refused it for this pair
int gFrames;           // frames it played
f32 gK = 1.0f;         // pulled in so far (1: the track's place)
f32 gWeight;           // its share of the picture on the last frame
f32 gOut;              // > 0: blending out, frames left
Vec gLastPos, gLastLook, gLastUp;
f32 gLastFov;
unsigned gSaid;

u32 be32(const u8* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

f32 bef(const u8* p)
{
    u32 v = be32(p);
    f32 f;
    memcpy(&f, &v, 4);
    return f;
}

void say(int bit, const char* fmt, const char* a)
{
    if (!(gSaid & (1u << bit))) {
        gSaid |= 1u << bit;
        re4_log(fmt, a);
    }
}

// melee/fincam.dat next to the pack's melee/finish.dat, read anew when another pack holds the finishers
void load()
{
    // beside the pack's finish.dat, or its fists.dat (a pack of fists and their cameras alone)
    const char* fin = re4_mod_finish_path();
    if (!*fin) {
        fin = re4_mod_fists_path();
    }
    char path[1600];
    path[0] = 0;
    if (*fin) {
        snprintf(path, sizeof(path), "%s", fin);
        char* slash = strrchr(path, '/');
        if (slash) {
            snprintf(slash + 1, sizeof(path) - (size_t) (slash + 1 - path), "fincam.dat");
        } else {
            snprintf(path, sizeof(path), "fincam.dat");
        }
    }
    if (strcmp(path, gLoaded) == 0) {
        return;
    }
    snprintf(gLoaded, sizeof(gLoaded), "%s", path);
    gCount = 0;
    gCam = gNow = 0;
    free(gBuf);
    gBuf = 0;
    if (!*path) {
        return;
    }
    FILE* f = re4_mod_fopen(path);
    if (!f) {
        re4_log("finisher camera: %s: none (the game's camera in the finishers)", path);
        return;
    }
    long size = -1;
    if (fseek(f, 0, SEEK_END) == 0) {
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
    }
    if (size < 8 || size > kMaxBytes || !(gBuf = (u8*) malloc((size_t) size)) ||
        fread(gBuf, 1, (size_t) size, f) != (size_t) size) {
        fclose(f);
        re4_log("finisher camera: %s: unreadable or not of its size (%ld bytes)", path, size);
        free(gBuf);
        gBuf = 0;
        return;
    }
    fclose(f);
    const u32 n = be32(gBuf + 4);
    bool ok = memcmp(gBuf, "FCM1", 4) == 0 && n >= 1 && n <= (u32) kMaxCams && 8 + n * 24 <= (u32) size;
    for (u32 i = 0; ok && i < n; i++) {
        const u8* r = gBuf + 8 + i * 24;
        Cam& c = gCams[i];
        memcpy(c.name, r, 16);
        c.name[16] = 0;
        c.n = (u16) (r[16] << 8 | r[17]);
        c.last = (u16) (r[18] << 8 | r[19]);
        const u32 at = be32(r + 20);
        ok = c.n >= 2 && c.last < c.n && at >= 8 + n * 24 && at + c.n * 40u <= (u32) size;
        c.data = gBuf + at;
        for (u32 k = 0; ok && k < c.n * 10u; k++) {
            const f32 v = bef(c.data + k * 4);
            ok = v == v && fabsf(v) < 100000.0f;
        }
    }
    if (!ok) {
        re4_log("finisher camera: %s is no cameras' file (%ld bytes): none", path, size);
        free(gBuf);
        gBuf = 0;
        return;
    }
    gCount = (int) n;
    re4_log("finisher camera: %s: %d cameras", path, gCount);
}

const Cam* find(const char* name)
{
    for (int i = 0; i < gCount; i++) {
        if (strcmp(gCams[i].name, name) == 0) {
            return &gCams[i];
        }
    }
    return 0;
}

f32 smooth(f32 x)
{
    x = x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x;
    return x * x * (3.0f - 2.0f * x);
}

Vec lerp(const Vec& a, const Vec& b, f32 s)
{
    Vec r = {a.x + (b.x - a.x) * s, a.y + (b.y - a.y) * s, a.z + (b.z - a.z) * s};
    return r;
}

Vec unit(Vec v, const Vec& fallback)
{
    const f32 l = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
    if (l < 1e-5f) {
        return fallback;
    }
    v.x /= l;
    v.y /= l;
    v.z /= l;
    return v;
}

// Leon's frame (place, heading) to the world
Vec toWorld(const Vec& v, f32 ang, const Vec* at)
{
    const f32 c = cosf(ang), s = sinf(ang);
    Vec r = {c * v.x + s * v.z, v.y, -s * v.x + c * v.z};
    if (at) {
        r.x += at->x;
        r.y += at->y;
        r.z += at->z;
    }
    return r;
}

// The track at game frame f: place, look, up (Leon's frame) and field of view
void sample(const Cam& c, f32 f, Vec* pos, Vec* look, Vec* up, f32* fov)
{
    f = f < 0.0f ? 0.0f : f > (f32) (c.n - 1) ? (f32) (c.n - 1) : f;
    const int i = (int) f;
    const int j = i + 1 < c.n ? i + 1 : i;
    const f32 s = f - (f32) i;
    f32 v[10];
    for (int k = 0; k < 10; k++) {
        const f32 a = bef(c.data + (i * 10 + k) * 4), b = bef(c.data + (j * 10 + k) * 4);
        v[k] = a + (b - a) * s;
    }
    pos->x = v[0], pos->y = v[1], pos->z = v[2];
    look->x = v[3], look->y = v[4], look->z = v[5];
    up->x = v[6], up->y = v[7], up->z = v[8];
    *fov = v[9];
}

// The game's camera collision (cam_ctrl.cpp's mask, as photo mode's) or its sight collision between a and b
bool blocked(const Vec& a, const Vec& b)
{
    Vec p = a, q = b, hit;
    if (SatMgr.hitCheck(&p, &q, &hit, 0, 0x8000, 0x1C2810)) {
        return true;
    }
    p = a;
    q = b;
    return EatMgr.hitCheck(&p, &q, 0, 0, 0x800, 0) != 0;
}

// How far along the line from the pivot the camera may stand (1: its place), kMargin kept from what is in the way
f32 freeShare(const Vec& pivot, const Vec& cam)
{
    const Vec d = {cam.x - pivot.x, cam.y - pivot.y, cam.z - pivot.z};
    const f32 len = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
    if (len < 1.0f) {
        return 1.0f;
    }
    const f32 e = (len + kMargin) / len;
    Vec far = {pivot.x + d.x * e, pivot.y + d.y * e, pivot.z + d.z * e};
    if (!blocked(pivot, far)) {
        return 1.0f;
    }
    f32 lo = 0.0f, hi = 1.0f;
    for (int i = 0; i < 6; i++) {
        const f32 m = (lo + hi) * 0.5f;
        const f32 em = (len * m + kMargin) / len;
        far.x = pivot.x + d.x * em;
        far.y = pivot.y + d.y * em;
        far.z = pivot.z + d.z * em;
        if (blocked(pivot, far)) {
            hi = m;
        } else {
            lo = m;
        }
    }
    return lo;
}

Vec lookOf(const CAMERA* cam)
{
    Vec d = {cam->param.Target.x - cam->param.Campos.x, cam->param.Target.y - cam->param.Campos.y,
             cam->param.Target.z - cam->param.Campos.z};
    return d;
}

void put(CAMERA* cam, const Vec& pos, const Vec& look, const Vec& up, f32 fov)
{
    cam->param.Campos = pos;
    const Vec chest = {pPL->pos.x, pPL->pos.y + 1200.0f, pPL->pos.z};
    const f32 dx = chest.x - pos.x, dy = chest.y - pos.y, dz = chest.z - pos.z;
    f32 dist = sqrtf(dx * dx + dy * dy + dz * dz);
    dist = dist < 500.0f ? 500.0f : dist;
    cam->param.Target.x = pos.x + look.x * dist;
    cam->param.Target.y = pos.y + look.y * dist;
    cam->param.Target.z = pos.z + look.z * dist;
    cam->Up = up;
    cam->param.Fovy = fov;
}

// ---- The kicks' camera (wish of DevJunior, 1.12.2026, "the kicks'" of the PC mod "RE4-Style Melee for Claire, Leon
// and Ada" by SynForge, 1.2): while one of a pack's kicks (melee.dat, the 2023 game's 0900..0907 and 9904 / 9905)
// plays, the camera keeps the way it looks but comes in to Leon as that mod's follow camera does (its kick cameras,
// version 2): from his hips (COG) or his feet (root) out by the offset (to the camera's right, up, back) and from there
// kKickDistance back along the camera's own backward line; in over its first kKickEnter frames, out over its last
// kKickExit (the mod's 6 and 24 at 60 a second; smootherstep); a wall on the line brings it nearer (bisection, as the
// mod's, kept 0.13 m off); the field of view stays the game's. The finisher's camera goes first. ----
struct KickShot {
    bool hips;     // from the hips (COG), else from his feet (root)
    f32 side, up;  // mm: to the camera's right, up
    f32 distance;  // mm back
};
const f32 kKickMm = 1200.0f;  // a metre of the remake's Leon in the game's (the kicks' retarget scale, about 1198)
const f32 kKickEnter = 3.0f, kKickExit = 12.0f;
int gKickClip;  // the kick the camera follows (0 none), for the log

// (DevJunior, 1.12.2026, videos 120918/120919: "in the kicks there is no action camera that adds drama"; 1.12.2026:
// "the kicks' cameras do not look good yet, dynamism, and for the combat moves too") the move's own shot first, for
// the kicks, the mod's parry answer and the knife escapes from a grab: around the middle between Leon and his
// Ganado (the one he holds or the nearest in front, else a step ahead), chest high; the camera low on the side the
// game's camera already is, sweeping round them from in front of Leon towards his back while it pushes in and rises
// a little; at the blow a short shake and a punch of the field of view (the numbers: re4combat::Shot, the pack's
// melee/combat.cfg or its defaults). Anchored as the move began (the roundhouse turns him). A wall too near at the start: the follow camera below;
// a wall later pulls it in.
struct ActionShot {
    bool on;
    Vec mid;   // between Leon and the Ganado, chest high
    Vec fwd;   // Leon towards him, flat
    Vec side;  // flat, towards the game's camera
    re4combat::Shot tune;  // the pack's melee/combat.cfg ([shot kick], [shot parry], [shot escape]; combat_cfg.h)
};
ActionShot gShot;

Vec shotPlace(f32 t, f32 frame, f32 last)
{
    const float mid[3] = {gShot.mid.x, gShot.mid.y, gShot.mid.z};
    const float fwd[3] = {gShot.fwd.x, gShot.fwd.y, gShot.fwd.z};
    const float side[3] = {gShot.side.x, gShot.side.y, gShot.side.z};
    float out[3];
    re4combat::shotPlace(gShot.tune, mid, fwd, side, t, frame, last, out);
    Vec p = {out[0], out[1], out[2]};
    return p;
}

bool kickShot(int clip, KickShot* k)
{
    // the mod's profiles: 0900 / 0901 / 0902 from the hips (0.38, 0.4, 0) 1.5 m; 0903 / 0907 from the feet (0.4, 1.2,
    // 0) 1.8 m; the kicks it has none for take the hips' (0904..0906, the kneeling enemy's 9904 / 9905)
    if (!clip) {
        return false;
    }
    const bool feet = clip == 903 || clip == 907;
    k->hips = !feet;
    k->side = (feet ? 0.40f : 0.38f) * kKickMm;
    k->up = (feet ? 1.20f : 0.40f) * kKickMm;
    k->distance = (feet ? 1.80f : 1.50f) * kKickMm;
    return true;
}

f32 smoother(f32 t)
{
    t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

void kickCamera(CAMERA* cam)
{
    const MOTION_INFO& m = pPL->Motion;
    int clip = re4_melee_kick_clip(m.pMot);
    if (!clip && pPL->r_no_0 == 4 && gPlayName && gPlayTick == pG->Frame_cnt && strncmp(gPlayName, "escape-", 7) == 0) {
        clip = 2;  // a knife escape from a grab (plFinish, finish.dat kinds 5 / 6)
    }
    KickShot k;
    if (!kickShot(clip, &k)) {
        if (gKickClip && gWeight > 0.05f) {
            gOut = kBlend * gWeight;  // the move cut short (a cancel): back to the game's camera from where it stood
        }
        gKickClip = 0;
        gWeight = 0.0f;
        return;
    }
    const f32 frame = m.Seq_frame;
    const f32 last = (f32) (m.pMot->maxFrame & 0x3FFF);
    const f32 in = frame / kKickEnter, out = (last - frame) / kKickExit;
    const f32 w = smoother(in < out ? in : out);
    if (clip != gKickClip) {
        gKickClip = clip;
        // his Ganado: the one he holds, else the nearest alive in front within 2.5 m, else a step ahead
        const f32 c = cosf(pPL->ang.y), sn = sinf(pPL->ang.y);
        Vec ahead = {pPL->pos.x + sn * 900.0f, pPL->pos.y, pPL->pos.z + c * 900.0f};
        cEm* foe = pPL->r_no_0 == 4 ? pPL->pEmCatch : 0;
        if (!foe) {
            f32 best = 2500.0f * 2500.0f;
            for (cEm* m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
                const f32 dx = m->pos.x - pPL->pos.x, dz = m->pos.z - pPL->pos.z, dd = dx * dx + dz * dz;
                if (m->hp > 0 && dd < best && dx * sn + dz * c > 0.3f * sqrtf(dd)) {
                    best = dd;
                    foe = m;
                }
            }
        }
        const Vec at = foe ? foe->pos : ahead;
        gShot.mid.x = (pPL->pos.x + at.x) * 0.5f;
        gShot.mid.y = pPL->pos.y + 1150.0f;
        gShot.mid.z = (pPL->pos.z + at.z) * 0.5f;
        f32 fx = at.x - pPL->pos.x, fz = at.z - pPL->pos.z;
        f32 fl = sqrtf(fx * fx + fz * fz);
        if (fl < 100.0f) {
            fx = sn, fz = c, fl = 1.0f;
        }
        gShot.fwd.x = fx / fl, gShot.fwd.y = 0.0f, gShot.fwd.z = fz / fl;
        // the side the game's camera is on
        Vec sd = {gShot.fwd.z, 0.0f, -gShot.fwd.x};
        const f32 cx = cam->param.Campos.x - gShot.mid.x, cz = cam->param.Campos.z - gShot.mid.z;
        if (cx * sd.x + cz * sd.z < 0.0f) {
            sd.x = -sd.x, sd.z = -sd.z;
        }
        gShot.side = sd;
        gShot.tune = re4_combat_tuning(0)->shots[clip == 1   ? re4combat::kShotParry
                                                   : clip == 2 ? re4combat::kShotEscape
                                                               : re4combat::kShotKick];
        const Vec place = shotPlace(0.0f, 0.0f, last);
        const f32 k = freeShare(gShot.mid, place);
        gShot.on = k >= 0.6f;
        re4_log("finisher camera: %s %04d (%.0f frames): %s", clip == 1 ? "the parry" : clip == 2 ? "the escape" : "the kick",
                clip, (double) last, gShot.on ? (foe ? "the action shot round him and the Ganado" : "the action shot")
                                              : "a wall by him: the camera comes in behind him");
    }
    if (w <= 0.0f) {
        return;
    }
    if (gShot.on) {
        const f32 t = last > 0.0f ? (frame < 0.0f ? 0.0f : frame > last ? 1.0f : frame / last) : 0.0f;
        Vec place = shotPlace(t, frame, last);
        const f32 k = freeShare(gShot.mid, place);  // a post or a wall on the way: pulled in
        place.x = gShot.mid.x + (place.x - gShot.mid.x) * k;
        place.y = gShot.mid.y + (place.y - gShot.mid.y) * k;
        place.z = gShot.mid.z + (place.z - gShot.mid.z) * k;
        const Vec yUp = {0.0f, 1.0f, 0.0f};
        Vec dir = {gShot.mid.x - place.x, gShot.mid.y - place.y, gShot.mid.z - place.z};
        dir = unit(dir, yUp);
        const Vec gameLook = unit(lookOf(cam), dir);
        const f32 punch = re4combat::shotZoom(gShot.tune, frame, last);
        gLastPos = lerp(cam->param.Campos, place, w);
        gLastLook = unit(lerp(gameLook, dir, w), dir);
        gLastUp = unit(lerp(cam->Up, yUp, w), yUp);
        gLastFov = cam->param.Fovy * (1.0f + (punch - 1.0f) * w);
        gWeight = 1.0f;  // the pose above is the camera's own: a cut short move blends back from it
        put(cam, gLastPos, gLastLook, gLastUp, gLastFov);
        return;
    }
    Vec back = {cam->param.Campos.x - cam->param.Target.x, cam->param.Campos.y - cam->param.Target.y,
                cam->param.Campos.z - cam->param.Target.z};
    const f32 len = sqrtf(back.x * back.x + back.y * back.y + back.z * back.z);
    const f32 flat = sqrtf(back.x * back.x + back.z * back.z);
    if (len < 1.0f || flat < 0.01f * len) {
        return;
    }
    back.x /= len, back.y /= len, back.z /= len;
    const f32 h = flat / len;
    Vec origin = k.hips ? pPL->getPartsPtr(0)->world : pPL->pos;
    if (k.hips && !(origin.y == origin.y)) {
        origin = pPL->pos;
    }
    // the mod's: x to the camera's right, the up from the world's up (its z, along the line back, 0 in its profiles)
    const Vec p = {origin.x + back.z * k.side / h, origin.y + k.up, origin.z - back.x * k.side / h};
    f32 dist = k.distance;
    const f32 near = 0.24f * kKickMm;
    Vec a = {p.x + back.x * near, p.y + back.y * near, p.z + back.z * near};
    Vec b = {p.x + back.x * dist, p.y + back.y * dist, p.z + back.z * dist};
    if (blocked(a, b)) {
        f32 lo = 0.0f, hi = dist;
        for (int i = 0; i < 6; i++) {
            const f32 mid = (lo + hi) * 0.5f;
            if (mid <= near) {
                lo = mid;
                continue;
            }
            b.x = p.x + back.x * mid, b.y = p.y + back.y * mid, b.z = p.z + back.z * mid;
            if (blocked(a, b)) {
                hi = mid;
            } else {
                lo = mid;
            }
        }
        dist = lo - 0.13f * kKickMm;
        dist = dist < 0.25f * kKickMm ? 0.25f * kKickMm : dist;
    }
    const Vec want = {p.x + back.x * dist, p.y + back.y * dist, p.z + back.z * dist};
    const Vec from = cam->param.Campos;
    Vec to = lerp(from, want, w);
    const f32 gx = to.x - from.x, gy = to.y - from.y, gz = to.z - from.z;
    if (gx * gx + gy * gy + gz * gz > 6000.0f * 6000.0f) {
        return;  // the mod's: no camera thrown more than 6 m
    }
    if (blocked(from, to)) {
        return;  // a wall between where the game's camera stands and the kick's: the game's
    }
    const Vec look = {cam->param.Target.x - from.x, cam->param.Target.y - from.y, cam->param.Target.z - from.z};
    cam->param.Campos = to;
    cam->param.Target.x = to.x + look.x;
    cam->param.Target.y = to.y + look.y;
    cam->param.Target.z = to.z + look.z;
}

// ---- The steady camera (DevJunior, 02.01.2027, video 137637: "la camara del remate con escopeta esta bugueada") for the finishers with
// a long gun (c3c, c4b2) and for every pair Leon turns in by more than kHoldTurn from where the camera looks (on the floor: 130
// degrees). The long guns' tracks, the PC mod's, cut 0.6 m beside his head and ahead of it on the grab's frame: he is out of
// the picture, the gun's arms fill it. Without a track the game's own camera swings round behind his new heading at once and goes right
// through him. This one goes round the two of them: from where the game's camera stands, kHoldFar from the middle between Leon and his
// enemy, slowly to kHoldSide beside his back, on the side it is on; walls pull it in; then back to the game's camera round Leon. ----
const f32 kHoldFar = 2700.0f, kHoldUp = 1550.0f;    // from the middle; over Leon's feet
const f32 kHoldSide = 40.0f * 3.14159265f / 180.0f;  // beside his back
const f32 kHoldTurn = 40.0f * 3.14159265f / 180.0f;  // Leon away from the camera's view: it takes over
const f32 kHoldRate = 2.2f * 3.14159265f / 180.0f;   // round them, at most a frame
const int kHoldIn = 10, kHoldOut = 14;
const f32 kHoldNear = 900.0f;                        // never nearer to Leon's axis

struct Hold {
    int state;     // 0 none, 1 playing, 2 on the way back, 3 refused for this pair
    int frames;
    f32 az, far0, up0;  // round the middle: where it stands, and how it began
    f32 side, k;
    Vec mid, look0, pos, look;
};
Hold gHold;
const char* gHoldName;  // this frame's pair (re4_finish_cam_frame), 0 none or a blow of the fists

f32 wrap(f32 a)
{
    while (a > 3.14159265f) a -= 6.2831853f;
    while (a < -3.14159265f) a += 6.2831853f;
    return a;
}

bool starts(const char* name, const char* with) { return strncmp(name, with, strlen(with)) == 0; }

bool longGun(const char* name) { return starts(name, "c3c") || starts(name, "c4b2"); }

// One frame of it: the game's camera in *pos and *look, the steady one's out of them
void holdStep(Hold& h, const Vec& leon, f32 heading, const Vec& middle, f32 (*share)(const Vec&, const Vec&), Vec* pos, Vec* look)
{
    if (h.frames == 0) {
        h.mid = middle;
        const f32 dx = pos->x - middle.x, dz = pos->z - middle.z;
        h.az = atan2f(dx, dz);
        h.far0 = sqrtf(dx * dx + dz * dz);
        h.up0 = pos->y - leon.y;
        h.look0 = *look;
        h.side = wrap(h.az - heading - 3.14159265f) >= 0.0f ? 1.0f : -1.0f;
        h.k = 1.0f;
    }
    const f32 s = smooth((f32) h.frames / (f32) kHoldIn);
    h.frames++;
    h.mid = lerp(h.mid, middle, 0.15f);
    f32 step = wrap(heading + 3.14159265f + h.side * kHoldSide - h.az) * 0.08f;
    const f32 most = kHoldRate * s;
    step = step > most ? most : step < -most ? -most : step;
    h.az = wrap(h.az + step);
    const f32 far = h.far0 + (kHoldFar - h.far0) * s;
    Vec at = {h.mid.x + sinf(h.az) * far, leon.y + h.up0 + (kHoldUp - h.up0) * s, h.mid.z + cosf(h.az) * far};
    const Vec pivot = {leon.x, leon.y + 1400.0f, leon.z};
    const f32 k = share(pivot, at);
    h.k = k < h.k ? k : (h.k + kLetOut < k ? h.k + kLetOut : k);
    at = lerp(pivot, at, 1.0f + (h.k - 1.0f) * s);
    h.pos = at;
    h.look = lerp(h.look0, h.mid, s);
    *pos = h.pos;
    *look = h.look;
}

// The way back: round Leon from where it stood to the game's camera; `left` frames to go
void holdBack(const Hold& h, const Vec& leon, int left, Vec* pos, Vec* look)
{
    const f32 w = smooth((f32) left / (f32) kHoldOut);
    const f32 gx = pos->x - leon.x, gz = pos->z - leon.z, hx = h.pos.x - leon.x, hz = h.pos.z - leon.z;
    const f32 ga = atan2f(gx, gz), a = ga + wrap(atan2f(hx, hz) - ga) * w;
    const f32 gf = sqrtf(gx * gx + gz * gz), f = gf + (sqrtf(hx * hx + hz * hz) - gf) * w;
    pos->x = leon.x + sinf(a) * f;
    pos->z = leon.z + cosf(a) * f;
    pos->y += (h.pos.y - pos->y) * w;
    *look = lerp(*look, h.look, w);
}

// The middle between Leon and the enemy in the pair, belly high
Vec holdMiddle()
{
    Vec a = pPL->pos, b;
    const cParts* p = pPL->getPartsPtr(0);
    a.y += 1000.0f;
    if (p && fabsf(p->world.x - pPL->pos.x) < 1500.0f && fabsf(p->world.z - pPL->pos.z) < 1500.0f) {
        a = p->world;
    }
    cEm* foe = pPL->pEmCatch;
    if (!foe) {
        return a;
    }
    b = foe->pos;
    b.y += 700.0f;
    const cParts* q = foe->getPartsPtr(0);
    if (q && fabsf(q->world.x - foe->pos.x) < 2500.0f && fabsf(q->world.z - foe->pos.z) < 2500.0f) {
        b = q->world;
    }
    const f32 dx = b.x - a.x, dz = b.z - a.z;
    if (dx * dx + dz * dz > 3500.0f * 3500.0f) {
        return a;
    }
    Vec m = {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f};
    return m;
}

// 1: this frame's camera is the steady one's
bool holdCamera(CAMERA* cam, const char* name)
{
    Hold& h = gHold;
    Vec pos = cam->param.Campos, look = cam->param.Target;
    const Vec up = {0.0f, 1.0f, 0.0f};
    if (!name || starts(name, "r6-esc") || starts(name, "r6-hold") || starts(name, "r6-fail")) {
        if (h.state == 3) {
            h.state = 0;
        }
        if (h.state == 1) {
            h.state = 2;
            h.frames = kHoldOut;
        }
        if (h.state != 2) {
            return false;
        }
        const f32 dx = pos.x - pPL->pos.x, dz = pos.z - pPL->pos.z;
        if (--h.frames <= 0 || dx * dx + dz * dz > 6000.0f * 6000.0f) {  // (a cutscene's camera: at once)
            h.state = 0;
            return false;
        }
        holdBack(h, pPL->pos, h.frames, &pos, &look);
    } else {
        if (h.state == 3) {
            return false;
        }
        if (h.state != 1) {
            const f32 yaw = atan2f(look.x - pos.x, look.z - pos.z);
            if (!longGun(name) && (find(name) || fabsf(wrap(pPL->ang.y - yaw)) < kHoldTurn)) {
                return false;
            }
            h.state = 1;
            h.frames = 0;
            re4_log("finisher camera: %s: the steady one (Leon %.0f degrees off its view)", name,
                    (double) (wrap(pPL->ang.y - yaw) * 57.2958f));
        }
        holdStep(h, pPL->pos, pPL->ang.y, holdMiddle(), freeShare, &pos, &look);
        const f32 dx = pos.x - pPL->pos.x, dz = pos.z - pPL->pos.z;
        if (h.frames > 1 && dx * dx + dz * dz < kHoldNear * kHoldNear) {
            re4_log("finisher camera: %s: no room for it here: the game's camera", name);
            h.state = 3;
            return false;
        }
    }
    cam->param.Campos = pos;
    cam->param.Target = look;
    cam->Up = up;
    return true;
}

}  // namespace

extern "C" {

// runtime-test: the steady camera round a pair, without walls: Leon at the origin facing 0, his enemy 1.2 m ahead, the game's camera
// 2 m from Leon at `deg` from his heading, swinging round behind him in 15 frames (as it does); 60 frames and the way back. *most the
// longest step of a frame, *least the nearest to Leon's axis, *off the last frame's distance from the game's camera
void re4_finish_hold_test(float deg, float* most, float* least, float* off)
{
    Hold h;
    memset(&h, 0, sizeof(h));
    const Vec leon = {0.0f, 0.0f, 0.0f}, mid = {0.0f, 900.0f, 600.0f};
    *most = 0.0f;
    *least = 1e9f;
    Vec before = leon;
    const f32 a0 = deg * 3.14159265f / 180.0f;
    for (int f = 0; f < 60 + kHoldOut; f++) {
        const f32 t = smooth((f32) f / 15.0f), a = a0 + wrap(3.14159265f - a0) * t;
        const Vec game = {sinf(a) * 2000.0f, 1700.0f, cosf(a) * 2000.0f};
        Vec pos = game, look = {-sinf(a) * 2000.0f, 1300.0f, -cosf(a) * 2000.0f};
        if (f < 60) {
            holdStep(h, leon, 0.0f, mid, [](const Vec&, const Vec&) { return 1.0f; }, &pos, &look);
        } else {
            holdBack(h, leon, 60 + kHoldOut - 1 - f, &pos, &look);
        }
        const f32 near = sqrtf(pos.x * pos.x + pos.z * pos.z);
        *least = near < *least ? near : *least;
        if (f) {
            const f32 dx = pos.x - before.x, dy = pos.y - before.y, dz = pos.z - before.z, d = sqrtf(dx * dx + dy * dy + dz * dz);
            *most = d > *most ? d : *most;
        }
        before = pos;
        const f32 ox = pos.x - game.x, oz = pos.z - game.z;
        *off = sqrtf(ox * ox + oz * oz);
    }
}

// runtime/finisher.cpp plFinish, every game frame the pair plays: its finish.dat name and Leon's motion frame
void re4_finish_cam_frame(const char* name, f32 frame)
{
    load();
    gNow = gCount ? find(name) : 0;
    gNowFrame = frame;
    gNowLast = -1;
    gPlayName = gHoldName = name;
    gPlayTick = pG ? pG->Frame_cnt : 0;
}

// runtime/fists.cpp plFist, every game frame a blow plays: its strike's name (fists.dat), Leon's motion frame and the
// frame the blow ends on (fists.cfg; the camera goes back to the game's there)
void re4_fists_cam_frame(const char* name, f32 frame, int last)
{
    re4_finish_cam_frame(name, frame);
    gHoldName = 0;
    gNowLast = last;
}

// Patch 0963 (game/camera.cpp CameraMove, after the game's camera control): the finisher's camera over the game's
void re4_finish_camera(CAMERA* cam)
{
    const Cam* now = gNow;
    const f32 frame = gNowFrame;
    const int nowLast = gNowLast;
    const bool shown = gShown;
    gShown = false;
    gNow = 0;  // plFinish says it again next frame
    const Vec yUp = {0.0f, 1.0f, 0.0f};
    if (!pPL || !pG || !re4_plays_as_leon()) {
        gCam = 0;
        gOut = 0.0f;
        gHold.state = 0;
        gHoldName = 0;
        return;
    }
    const char* const pair = gHoldName;
    gHoldName = 0;
    if (now && !pair) {
        gHold.state = 0;  // a blow's own track next
    } else if (holdCamera(cam, pair)) {
        gCam = 0;
        gOut = 0.0f;
        gWeight = 0.0f;
        return;
    } else if (pair && longGun(pair)) {
        now = 0;  // (no room for the steady one: the game's, never the track)
    }
    if (now != gCam) {
        gCross = 0;
        if (gCam && !gRefused && gWeight > 0.0f) {
            gOut = kBlend * gWeight;  // cut short or over: back to the game's camera from where it stands
            if (now && shown) {
                gCross = (int) kBlend;  // straight on to the next track: from where the camera stood
            }
        }
        gCam = now;
        gRefused = false;
        gFrames = 0;
        gK = 1.0f;
        gWeight = 0.0f;
        if (now) {
            re4_log("finisher camera: %s (%d frames, to %d)", now->name, (int) now->n, (int) now->last);
        }
    }
    if (gCam) {
        gEnd = nowLast >= 0 && nowLast < (int) gCam->last ? nowLast : (int) gCam->last;
    }
    if (!gCam || gRefused) {
        if (gOut <= 0.0f && !gCam) {
            if (kActionShots) {
                kickCamera(cam);
            }
            return;
        }
        if (gOut > 0.0f) {
            gOut -= 1.0f;
            const f32 w = smooth(gOut / kBlend);
            const Vec gameLook = unit(lookOf(cam), gLastLook);
            const Vec pos = lerp(cam->param.Campos, gLastPos, w);
            const Vec look = unit(lerp(gameLook, gLastLook, w), gameLook);
            const Vec up = unit(lerp(cam->Up, gLastUp, w), yUp);
            put(cam, pos, look, up, cam->param.Fovy + (gLastFov - cam->param.Fovy) * w);
        }
        return;
    }
    gOut = 0.0f;
    const Cam& c = *gCam;
    const f32 ang = pPL->ang.y;
    Vec lp, ll, lu;
    f32 fov;
    sample(c, frame, &lp, &ll, &lu, &fov);
    if (const re4combat::CamAdj* adj = re4combat::camOf(re4_combat_tuning(0), c.name)) {
        // the pack's melee/combat.cfg ([camera NAME]; combat_cfg.h): nearer or further, up, to the side, wider
        const float pivot[3] = {kPivot.x, kPivot.y, kPivot.z};
        float p[3] = {lp.x, lp.y, lp.z}, l[3] = {ll.x, ll.y, ll.z};
        re4combat::tuneCam(adj, pivot, p, l, &fov);
        lp.x = p[0], lp.y = p[1], lp.z = p[2];
        ll.x = l[0], ll.y = l[1], ll.z = l[2];
        say(2, "finisher camera: %s tuned by the pack's combat.cfg", c.name);
    }
    Vec pos = toWorld(lp, ang, &pPL->pos);
    const Vec pivot = toWorld(kPivot, ang, &pPL->pos);
    const f32 k = freeShare(pivot, pos);
    gFrames++;
    if (k < kMinK && gFrames <= kSightWait) {
        gRefused = true;
        say(0, "finisher camera: %s: a wall in the way: the game's camera for it", c.name);
        return;
    }
    gK = k < gK ? k : (gK + kLetOut < k ? gK + kLetOut : k);
    pos.x = pivot.x + (pos.x - pivot.x) * gK;
    pos.y = pivot.y + (pos.y - pivot.y) * gK;
    pos.z = pivot.z + (pos.z - pivot.z) * gK;
    const Vec look = unit(toWorld(ll, ang, 0), yUp);
    const Vec up = unit(toWorld(lu, ang, 0), yUp);
    // in from the game's camera, out to it at the track's end; a wall pressing it in under kMinK: out early
    f32 w = smooth(frame / kBlend);
    const f32 out = smooth(((f32) gEnd - frame) / kBlend);
    w = w < out ? w : out;
    if (gK < kMinK) {
        say(1, "finisher camera: %s: a wall came in the way: the game's camera again", c.name);
        gRefused = true;
        gOut = kBlend * gWeight;
    }
    gLastPos = pos;
    gLastLook = look;
    gLastUp = up;
    gLastFov = fov;
    gWeight = w;
    // the base it blends from: the game's camera, or (a track straight after another) where the camera stood
    Vec basePos = cam->param.Campos, baseLook = unit(lookOf(cam), look), baseUp = cam->Up;
    f32 baseFov = cam->param.Fovy;
    const bool crossing = gCross > 0;
    if (crossing) {
        const f32 c2 = smooth((f32) gCross / kBlend);
        gCross--;
        basePos = lerp(basePos, gShownPos, c2);
        baseLook = unit(lerp(baseLook, gShownLook, c2), look);
        baseUp = unit(lerp(baseUp, gShownUp, c2), yUp);
        baseFov += (gShownFov - baseFov) * c2;
    }
    if (w <= 0.0f && !crossing) {
        return;
    }
    gShownPos = lerp(basePos, pos, w);
    gShownLook = unit(lerp(baseLook, look, w), look);
    gShownUp = unit(lerp(baseUp, up, w), yUp);
    gShownFov = baseFov + (fov - baseFov) * w;
    gShown = true;
    put(cam, gShownPos, gShownLook, gShownUp, gShownFov);
}

}  // extern "C"
