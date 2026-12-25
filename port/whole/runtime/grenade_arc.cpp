// The throw's arc while aiming a grenade (Mods, DevJunior 04.12.2026: "el sistemita de un aproximado de donde
// quería la granada", as the 2023 remake shows it): a dotted line along the way the grenade would fly and a ring
// where it first hits the scenery, drawn once a frame after the HUD (laser_colour.cpp re4_aim_sight_frame) as flat
// 2D quads in the HUD's table 0x13, like the crosshair and the enemy health bars (health_bars.cpp re4_hud_quads_*).
//
// The way is the game's own: game/objSubWep.cpp setThrowSpeed (the grenade's 283.5 forward / 30 up, the egg's
// 500 / 5, scaled by the aim's pitch m3r above 0.1 or under -0.2, else tilted 15 degrees up; then pitched by
// -m3r * 45 degrees and turned with Leon) and cSubWep::addSpeed (gravity 20 a frame, then the step), from the hand
// (part 10, pulled 500 back from a wall between the hips and the hand, cSubWep::init; with the remake's throw where its
// hand lets go, kRemakeRelease). Left out: the throw's small
// random sideways part (+-15), the hand's own speed in the throw's frame (the throw motion moves it after the aim;
// hence "approximate") and the bounces after the first hit (the hand grenade rolls on till its 45 frames).
//
// Shown in the grenade's aim (wep/pl_grenade.cpp: r_no_1 6, r_no_2 1, set) with a throwable in the hand and the
// "Remake movement" switch on; RE4_GRENADE_ARC=0 for the PC checks without it.
#include "types.h"
#include "global.h"
#include "atari.h"
#include "gx.h"
#include "trans.h"
#include "trans_ot.h"
#include "math_sub_decl.h"
#include "player.h"

#include <math.h>
#include <stdlib.h>

extern "C" void re4_log(const char* fmt, ...);
extern cPlayer* pPL;
extern "C" int re4_hud_off_now(void);  // runtime/health_bars.cpp
extern "C" void re4_hud_quads_begin(f32 vw, f32 vh, int quads);
extern "C" void re4_hud_quad(f32 x0, f32 y0, f32 x1, f32 y1, u8 r, u8 g, u8 b, u8 a);
extern "C" void re4_hud_quads_end(void);
extern "C" int re4_move_on(void);  // runtime/locomotion.cpp: "Remake movement"
extern "C" int re4_move_grenade_active(void);  // runtime/locomotion.cpp: the remake's throw (patch 0972)

extern "C" int re4_plays_as_leon(void);  // runtime/cheats.cpp: Leon, or HUNK in the story (his skeleton and motions)
namespace {

const int kFrames = 75;        // the longest way followed (game frames; a hand grenade blows after 45)
const int kRing = 20;          // the ring's dots
const f32 kRingRadius = 450.0f;  // mm
const f32 kGravity = 20.0f;    // cSubWep's default
const int kMaxDots = kFrames * 2 + kRing;
// the remake's throw (grenade_moves.py) lets go of the grenade on the game's frame 5 here, in Leon's model space (mm;
// the right hand then, measured on its motion); the game's own throw: from where the hand is while aiming
const Vec kRemakeRelease = {-20.0f, 1546.0f, 723.0f};

struct Arc {
    f32 vw, vh;
    int n;          // dots
    int ring;       // the last `ring` of them the ring
    f32 xy[kMaxDots * 2];
    u8 a[kMaxDots];  // their alpha
};

unsigned gShown;
int gEnv = -1;

bool throwable(int no)
{
    switch (no) {
    case 0x13: case 0x16: case 0x17: case 0x19: case 0x1E: case 0x1F: case 0x20: case 0x29: case 0x2A:
        return true;
    default:
        return false;
    }
}

bool egg(int no)
{
    return no == 0x19 || no == 0x1F || no == 0x20;
}

// the throw's speed as setThrowSpeed gives it (no random part, no hand speed)
void throwSpeed(Mtx m, int weapon, f32 rx, Vec* spd)
{
    static Vec hAng = {-0.2617994f, 0.0f, 0.0f};
    Vec v = egg(weapon) ? Vec{0.0f, 5.0f, 500.0f} : Vec{0.0f, 30.000002f, 283.5f};
    if (rx > 0.1f) {
        PSVECScale(&v, &v, rx + 1.0f);
    } else if (rx < -0.2f) {
        PSVECScale(&v, &v, rx * 0.4f + 1.0f);
    } else {
        RotVector(&v, &hAng, &v);
    }
    Vec ang = {rx * -0.7853982f, 0.0f, 0.0f};
    RotVector(&v, &ang, &v);
    PSMTXMultVecSR(m, &v, spd);
}

bool toScreen(const Vec& p, const f32* vp, f32 vw, f32 vh, f32* x, f32* y)
{
    Vec scr;
    Vec q = p;
    if (!GetScreenPos(&q, &scr)) {
        return false;
    }
    *x = scr.x - vp[0];
    *y = scr.y - vp[1];
    return *x > -50.0f && *x < vw + 50.0f && *y > -50.0f && *y < vh + 50.0f;
}

void drawArc(void* data)
{
    const Arc* a = (const Arc*) data;
    if (!a || a->n <= 0) {
        return;
    }
    // in the viewport's units (as the crosshair): the way's dots and the ring's, a dark edge round each
    re4_hud_quads_begin(a->vw, a->vh, a->n * 2);
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < a->n; i++) {
            const bool ring = i >= a->n - a->ring;
            const f32 s = (ring ? 0.9f : 0.7f) + (pass ? 0.0f : 0.45f);
            const f32 x = a->xy[i * 2], y = a->xy[i * 2 + 1];
            const u8 v = pass ? 250 : 0;
            const u8 al = pass ? a->a[i] : (u8) (a->a[i] / 2);
            re4_hud_quad(x - s, y - s, x + s, y + s, v, v, pass && ring ? 200 : v, al);
        }
    }
    re4_hud_quads_end();
}

}  // namespace

extern "C" {

// Once a game frame after the HUD (laser_colour.cpp re4_aim_sight_frame)
void re4_grenade_arc_frame(void)
{
    if (gEnv < 0) {
        const char* e = getenv("RE4_GRENADE_ARC");
        gEnv = e && *e == '0' ? 0 : 1;
    }
    cPlayer* pl = pPL;
    if (!gEnv || !pl || !pG || !re4_plays_as_leon() || !throwable(pG->weapon_no) || !re4_move_on() || re4_hud_off_now()) {
        return;
    }
    if (pl->r_no_0 != 0 || pl->r_no_1 != 6 || pl->r_no_2 != 1) {
        return;  // not aiming the throw
    }
    f32 vp[6];
    GXGetViewportv(vp);
    const f32 vw = vp[2] > 1.0f ? vp[2] : 512.0f, vh = vp[3] > 1.0f ? vp[3] : 448.0f;
    Arc* a = (Arc*) GetPrimBuff(sizeof(Arc));
    if (!a) {
        return;
    }
    a->vw = vw;
    a->vh = vh;
    a->n = 0;
    a->ring = 0;
    // the start: the hand on the throw's frame, pulled back from a wall between the hips and the hand (cSubWep::init)
    Vec p = pl->getPartsPtr(10)->world;
    if (re4_move_grenade_active()) {
        Vec rel = kRemakeRelease;
        PSMTXMultVec(pl->mat, &rel, &p);
    }
    {
        Vec hit, nrm;
        Vec hips = pl->getPartsPtr(0)->world;
        if (EatMgr.hitCheck(&hips, &p, &hit, &nrm, 0, 0) & 0x1000000) {
            PSVECScale(&nrm, &nrm, 500.0f);
            PSVECAdd(&hit, &nrm, &p);
        }
    }
    const f32 rx = m3r;
    Vec spd;
    throwSpeed(pl->mat, pG->weapon_no, rx, &spd);
    Vec land = p;
    Vec landN = {0.0f, 1.0f, 0.0f};
    bool landed = false;
    int frames = 0;
    for (int f = 0; f < kFrames; f++) {
        Vec old = p;
        spd.y -= kGravity;
        PSVECAdd(&p, &spd, &p);
        Vec hit, nrm;
        if (EatMgr.hitCheck(&old, &p, &hit, &nrm, 0, 0)) {
            land = hit;
            landN = nrm;
            landed = true;
            p = hit;
        }
        // two dots a frame (the second half way), fading out towards the end of the way
        for (int h = 0; h < 2; h++) {
            Vec q;
            if (h == 0) {
                q.x = (old.x + p.x) * 0.5f;
                q.y = (old.y + p.y) * 0.5f;
                q.z = (old.z + p.z) * 0.5f;
            } else {
                q = p;
            }
            f32 x, y;
            if (a->n < kMaxDots - kRing && toScreen(q, vp, vw, vh, &x, &y)) {
                a->xy[a->n * 2] = x;
                a->xy[a->n * 2 + 1] = y;
                a->a[a->n] = (u8) (110 + 110 * f / kFrames);
                a->n++;
            }
        }
        frames = f + 1;
        if (landed) {
            break;
        }
    }
    if (landed) {
        // the ring on the surface hit: two directions across its normal
        Vec u = fabsf(landN.y) > 0.7f ? Vec{1.0f, 0.0f, 0.0f} : Vec{0.0f, 1.0f, 0.0f};
        Vec w;
        PSVECCrossProduct(&landN, &u, &w);
        PSVECNormalize(&w, &w);
        PSVECCrossProduct(&w, &landN, &u);
        PSVECNormalize(&u, &u);
        for (int i = 0; i < kRing; i++) {
            const f32 t = (f32) i * (6.2831853f / kRing);
            Vec q = {land.x + (u.x * cosf(t) + w.x * sinf(t)) * kRingRadius + landN.x * 20.0f,
                     land.y + (u.y * cosf(t) + w.y * sinf(t)) * kRingRadius + landN.y * 20.0f,
                     land.z + (u.z * cosf(t) + w.z * sinf(t)) * kRingRadius + landN.z * 20.0f};
            f32 x, y;
            if (toScreen(q, vp, vw, vh, &x, &y)) {
                a->xy[a->n * 2] = x;
                a->xy[a->n * 2 + 1] = y;
                a->a[a->n] = 235;
                a->n++;
                a->ring++;
            }
        }
    }
    if (a->n == 0) {
        return;
    }
    AddOtDirect(0x13, a, (void (*)()) drawArc, 0xFFFF, 0x1000, 0, 0.0f);
    if (gShown++ == 0) {
        re4_log("grenade: the throw's arc shown (weapon 0x%x, pitch %.2f: %s after %d frames, %d dots)",
                (unsigned) pG->weapon_no, (double) rx, landed ? "lands" : "still flying", frames, a->n);
    }
}

// runtime-test: the throw's speed for Leon facing +z, a level aim and one up and one down, and where it falls back to
// the hand's height; 0 ok, else the failed checks' bits
int re4_grenade_arc_selftest(void)
{
    Mtx m;
    PSMTXIdentity(m);
    int bad = 0;
    f32 range[3];
    const f32 pitch[3] = {-0.5f, 0.0f, 0.5f};
    for (int k = 0; k < 3; k++) {
        Vec spd;
        throwSpeed(m, 0x13, pitch[k], &spd);
        Vec p = {0.0f, 0.0f, 0.0f};
        int f = 0;
        for (; f < 200; f++) {
            spd.y -= kGravity;
            PSVECAdd(&p, &spd, &p);
            if (p.y < 0.0f) {
                break;
            }
        }
        range[k] = p.z;
        re4_log("  grenadearc: pitch %.1f: back to the hand's height after %d frames, %.0f mm ahead", (double) pitch[k],
                f + 1, (double) p.z);
    }
    // aimed higher, farther (up to 45 degrees); always ahead
    if (!(range[0] > 0.0f && range[0] < range[1] && range[1] < range[2])) {
        bad |= 1;
    }
    return bad;
}

}  // extern "C"
