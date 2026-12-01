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
//  - Walls (the mod's sight check): from a point over Leon's shoulders (kPivot) to the camera, lengthened by kMargin,
//    the game's camera collision and its sight collision; the camera pulled in along that line to where it is free
//    (bisection), and let out again slowly (kLetOut a frame). Pulled under kMinK in the first frames: the game's camera
//    for this finisher (the mod: "sight blocked"); later under kMinK: out early.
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

extern GLOBAL_WK* pG;

extern "C" void re4_log(const char* fmt, ...);
extern "C" const char* re4_mod_finish_path(void);  // runtime/dvd.cpp

namespace {

const int kMaxCams = 32;
const long kMaxBytes = 0x40000;   // the file at most (11 tracks: 24 KB)
const f32 kBlend = 5.0f;          // game frames in and out
const Vec kPivot = {0.0f, 1490.0f, 560.0f};  // the mod's (0, 1.2, 0.45) m in Leon's frame, the pairs' 1244 mm a metre
const f32 kMargin = 310.0f;       // the mod's 0.25 m kept from a wall
const f32 kMinK = 0.5f;           // the mod's: pulled in further, no camera
const f32 kLetOut = 0.08f;        // a frame, back out after a wall
const int kSightWait = 3;         // game frames the first checks decide in

struct Cam {
    char name[17];
    u16 n, last;
    const u8* data;  // n times 10 big-endian floats: place, look, up (Leon's frame), field of view
};

char gLoaded[1600];
u8* gBuf;
Cam gCams[kMaxCams];
int gCount;

// this frame's finisher (re4_finish_cam_frame), taken by re4_finish_camera
const Cam* gNow;
f32 gNowFrame;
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
    const char* fin = re4_mod_finish_path();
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
    FILE* f = fopen(path, "rb");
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

}  // namespace

extern "C" {

// runtime/finisher.cpp plFinish, every game frame the pair plays: its finish.dat name and Leon's motion frame
void re4_finish_cam_frame(const char* name, f32 frame)
{
    load();
    gNow = gCount ? find(name) : 0;
    gNowFrame = frame;
}

// Patch 0963 (game/camera.cpp CameraMove, after the game's camera control): the finisher's camera over the game's
void re4_finish_camera(CAMERA* cam)
{
    const Cam* now = gNow;
    const f32 frame = gNowFrame;
    gNow = 0;  // plFinish says it again next frame
    const Vec yUp = {0.0f, 1.0f, 0.0f};
    if (!pPL || !pG || pG->pl_type != 0) {
        gCam = 0;
        gOut = 0.0f;
        return;
    }
    if (now != gCam) {
        if (gCam && !gRefused && gWeight > 0.0f) {
            gOut = kBlend * gWeight;  // cut short or over: back to the game's camera from where it stands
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
    if (!gCam || gRefused) {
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
    const f32 out = smooth(((f32) c.last - frame) / kBlend);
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
    if (w <= 0.0f) {
        return;
    }
    const Vec gameLook = unit(lookOf(cam), look);
    put(cam, lerp(cam->param.Campos, pos, w), unit(lerp(gameLook, look, w), look), unit(lerp(cam->Up, up, w), yUp),
        cam->param.Fovy + (fov - cam->param.Fovy) * w);
}

}  // extern "C"
