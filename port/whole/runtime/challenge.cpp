// "Enemy challenge" (DevJunior, 25.12.2026: "que los enemigos realmente puedan ser una molestia y reto para este modo de juego nuevo"),
// the app's Mods page: 0 original (the game's own), 1 normal (a
// light one, DevJunior: "que en normal también añadas algo"), 2 hard, 3 nightmare. What else belongs to it: challenge_foes.cpp. Compiled with the game's flags into libre4_main.
//
// Attack turns (patch 1036, ctrl12.cpp): the villagers strike one after the other: whoever swings sets the room's timer
// CTRL12_ID_EM10_ATK (30 or 60 frames), and nobody else may until it has run out. Too few for the mods' dodges, rolls
// and counters. Here the next one may go kStagger frames after the first, up to kMost in a wave; then the timer holds as ever, so
// each wave has its pause. Never a second one while Leon is in a move with an enemy, held or reeling: no blow he cannot answer.
//
// Flanking (patch 1036, em10.cpp Walk and Dash: the point they turn to): with a clear way straight to him some of the villagers go
// round to his side (nightmare: one of them behind him) before they come in. A step aside only over floor and with no wall in
// between, for at most kBudget frames; else the game's own way. Those with a chainsaw or a shield, those after Ashley or with an order of
// the room's script come straight.
#include "types.h"
#include "global.h"
#include "main.h"
#include "atari.h"
#include "at_sub.h"
#include "ctrl.h"
#include "em.h"
#include "em10.h"
#include "player.h"

#include <atomic>
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" unsigned re4_pad_frame(void);  // runtime/pad.cpp
extern cPlayer* pPL;
extern GLOBAL_WK* pG;

namespace {

std::atomic<int> gLevel(-1);  // -1: nothing from the app yet (the PC: RE4_CHALLENGE)

int level()
{
    int v = gLevel.load(std::memory_order_relaxed);
    if (v < 0) {
        const char* e = getenv("RE4_CHALLENGE");
        v = e ? atoi(e) : 0;
        v = v < 0 || v > 3 ? 0 : v;
        gLevel.store(v, std::memory_order_relaxed);
    }
    return v;
}

const int kStagger[4] = {0, 24, 16, 11};  // frames from one blow's start to the next one's
const int kMost[4] = {1, 2, 2, 3};       // blows a wave (normal: only in every other one)

struct Turns {
    int wave;   // blows of this wave so far
    int last;   // what the timer was set to
    bool hold;  // set anew every frame: somebody holds him
    bool alone; // normal: this wave has one blow only

    int set(int lv, int val, int left)
    {
        if (lv <= 0 || val <= 0) {
            wave = 0, hold = false, last = val;
            return val;
        }
        if (left <= 0) {
            wave = 1, hold = false, alone = lv == 1 && !alone;
        } else if (left >= last - 2) {
            hold = true;
        } else {
            wave++;
        }
        last = val;
        return val;
    }
    bool free(int lv, int left) const
    {
        return lv > 0 && !hold && !alone && wave < kMost[lv] && last - left >= kStagger[lv];
    }
};
Turns gTurns;

// ---- the way round ----

const f32 kNear = 1900.0f, kFar = 7500.0f;  // mm from Leon between which they go round
const f32 kArrived = 0.6f;                  // radians: near enough to his side, now straight at him
const int kBudget = 110;                    // frames one goes round at most, then not for kRest
const int kRest = 240;

f32 wrap(f32 a)
{
    while (a > PI) a -= 2.0f * PI;
    while (a < -PI) a += 2.0f * PI;
    return a;
}

// Where the one with the number `no` wants to stand: radians from where Leon looks; 0 straight at him
f32 place(int lv, int no)
{
    if (lv <= 1) {  // normal: one of four, to a side
        return (no & 3) == 1 ? (no & 4 ? -1.75f : 1.75f) : 0.0f;
    }
    switch (no & 3) {
    case 1: return 1.75f;
    case 2: return -1.75f;
    case 3: return lv >= 3 ? (no & 4 ? 2.7f : -2.7f) : 0.0f;
    }
    return 0.0f;
}

// The next point round him; false: straight on
bool around(const Vec& leon, f32 yaw, const Vec& at, f32 want, Vec* out)
{
    const f32 dx = at.x - leon.x, dz = at.z - leon.z, d = sqrtf(dx * dx + dz * dz);
    if (want == 0.0f || d < kNear || d > kFar) {
        return false;
    }
    const f32 b = wrap(atan2f(dx, dz) - yaw), diff = wrap(want - b);
    if (fabsf(diff) < kArrived) {
        return false;
    }
    const f32 to = yaw + b + (diff > 0.55f ? 0.55f : diff < -0.55f ? -0.55f : diff);
    const f32 r = d * 0.9f > kNear ? d * 0.9f : kNear;
    out->x = leon.x + sinf(to) * r;
    out->y = at.y;
    out->z = leon.z + cosf(to) * r;
    return true;
}

struct Way {
    const void* em;
    unsigned seen, checked;
    int spent, rest;
    bool good;
};
Way gWay[32];

Way* wayOf(const void* em, unsigned now)
{
    Way* old = &gWay[0];
    for (Way& w : gWay) {
        if (w.em == em && now - w.seen < 600u) {
            return &w;
        }
        if (now - w.seen > now - old->seen) {
            old = &w;
        }
    }
    memset(old, 0, sizeof(*old));
    old->em = em;
    old->checked = now - 100u;
    return old;
}

// Floor all along and no wall between the two
bool walkable(const Vec& a, const Vec& b)
{
    for (int k = 1; k <= 3; k++) {
        const f32 s = (f32) k / 3.0f;
        Vec p = {a.x + (b.x - a.x) * s, a.y, a.z + (b.z - a.z) * s};
        Vec* n = 0;
        const f32 f = SatMgr.getFloor(&p, &n, 600.0f, 1500.0f, 0);
        if (f < -99999.0f || fabsf(f - a.y) > 250.0f || (n && n->y < 0.7f)) {
            return false;
        }
    }
    static const f32 kHigh[2] = {400.0f, 1000.0f};
    for (const f32 h : kHigh) {
        Vec p = {a.x, a.y + h, a.z}, q = {b.x, b.y + h, b.z}, hit;
        if (SatMgr.hitCheck(&p, &q, &hit, 0, 0, 0)) {
            return false;
        }
    }
    return true;
}

}  // namespace

extern "C" {

int re4_challenge_level(void) { return level(); }

// The app (CoreBridge.cheatAction 50..53), any thread
int re4_challenge_set(int v)
{
    v = v < 0 || v > 3 ? 0 : v;
    if (gLevel.exchange(v, std::memory_order_relaxed) != v) {
        re4_log("challenge: %s", v == 0 ? "original" : v == 1 ? "normal" : v == 2 ? "hard" : "nightmare");
    }
    return 1;
}

// Patch 1036 (ctrl12.cpp Ctrl12Set): somebody begins a blow; `left` of the timer that ran. The new time
int re4_turn_set(int val, int left)
{
    const int lv = level();
    const int v = gTurns.set(lv, val, left);
    static int said;
    if (lv > 0 && gTurns.wave > 1 && !gTurns.hold && said < 20) {
        said++;
        re4_log("challenge: blow %d of a wave, %d frames after the one before", gTurns.wave, gTurns.last - left);
    }
    return v;
}

// Patch 1036 (ctrl12.cpp Ctrl12Ck): 1 when another one may strike though the timer runs
int re4_turn_free(int left)
{
    const int lv = level();
    if (lv <= 0 || !gTurns.free(lv, left) || !pPL || !pG) {
        return 0;
    }
    return !StaFlagChk(pG, STA_PL_EM_ACTION) && !StaFlagChk(pG, STA_PL_CATCHED) && !pPL->dmg.isDamage() && pPL->r_no_0 != 1 ? 1 : 0;
}

// Patch 1036 (em10.cpp Walk, Dash): the point he turns to: `go`, or one round Leon
Vec* re4_flank(void* p, Vec* go)
{
    const int lv = level();
    cEm10* em = (cEm10*) p;
    if (lv <= 0 || !em || !pPL || !pG || pG->pl_type == 1) {
        return go;
    }
    const f32 want = place(lv, em->emset_no);
    const FREE_EM10* w = EM10_WK(em);
    if (want == 0.0f || !(w->Be_flg & 1) || (w->Be_flg & 0x08000000) || w->Goto_mode != 0 || w->Wep_type == 4 || w->pShield ||
        fabsf(em->pos.y - pPL->pos.y) > 300.0f || fabsf(go->x - pPL->pos.x) > 400.0f || fabsf(go->z - pPL->pos.z) > 400.0f) {
        return go;
    }
    static Vec to;
    if (!around(pPL->pos, pPL->ang.y, em->pos, want, &to)) {
        return go;
    }
    const unsigned now = re4_pad_frame();
    Way* y = wayOf(em, now);
    y->rest -= y->rest > 0 ? 1 : 0;
    y->seen = now;
    if (y->rest > 0) {
        return go;
    }
    if (++y->spent > kBudget) {
        y->spent = 0;
        y->rest = kRest;
        return go;
    }
    if (now - y->checked >= 8u) {
        y->checked = now;
        y->good = walkable(em->pos, to);
    }
    return y->good ? &to : go;
}

// runtime-test: 0 right
int re4_challenge_test(void)
{
    int bad = 0;
    // the turns: how many blows fall in 20 s with six villagers always ready; the game's timer of 30 and 60 frames
    int blows[4][2] = {};
    for (int lv = 0; lv < 4; lv++) {
        for (int k = 0; k < 2; k++) {
            Turns t = {};
            int timer = 0, wave = 0, lastBlow = -1000;
            for (int f = 0; f < 600; f++) {
                timer -= timer > 0 ? 1 : 0;
                if (timer == 0 || t.free(lv, timer)) {
                    if (f - lastBlow < (lv ? kStagger[lv] : 30)) bad |= 1;
                    wave = timer == 0 ? 1 : wave + 1;
                    if (wave > kMost[lv]) bad |= 2;
                    timer = t.set(lv, k ? 60 : 30, timer);
                    lastBlow = f;
                    blows[lv][k]++;
                }
            }
        }
    }
    bad |= blows[0][0] != 20 || blows[0][1] != 10 ? 4 : 0;  // original: the game's own
    for (int lv = 1; lv < 4; lv++) {
        bad |= blows[lv][0] <= blows[lv - 1][0] || blows[lv][1] <= blows[lv - 1][1] ? 8 : 0;
    }
    // held: the timer set anew every frame lets nobody else in, nor right after it
    Turns h = {};
    int timer = 0;
    for (int f = 0; f < 40; f++) {
        timer -= timer > 0 ? 1 : 0;
        bad |= f && h.free(3, timer) ? 16 : 0;
        timer = h.set(3, 30, timer);
    }
    for (; timer > 0; timer--) bad |= h.free(3, timer) ? 16 : 0;
    // the way round: from 5 m in front of him to his side (or behind him), never nearer than kNear meanwhile
    int took[4] = {};
    for (int no = 0; no < 4; no++) {
        const Vec leon = {100.0f, 0.0f, -300.0f};
        const f32 yaw = 0.7f, want = place(3, no);
        Vec at = {leon.x + sinf(yaw) * 5000.0f, 0.0f, leon.z + cosf(yaw) * 5000.0f}, to = at;
        int f = 0;
        for (; f < 400 && around(leon, yaw, at, want, &to); f++) {
            const f32 dx = to.x - at.x, dz = to.z - at.z, d = sqrtf(dx * dx + dz * dz);
            at.x += dx / d * 70.0f, at.z += dz / d * 70.0f;
            const f32 lx = at.x - leon.x, lz = at.z - leon.z;
            bad |= sqrtf(lx * lx + lz * lz) < 1500.0f ? 32 : 0;
        }
        took[no] = f;
        const f32 b = wrap(atan2f(at.x - leon.x, at.z - leon.z) - yaw);
        bad |= no && (f >= 400 || fabsf(wrap(want - b)) > kArrived + 0.1f) ? 64 : 0;
    }
    bad |= took[0] ? 128 : 0;
    re4_log("challenge: blows in 20 s: %d/%d original, %d/%d normal, %d/%d hard, %d/%d nightmare; round him in %d, %d, %d frames%s", blows[0][0],
            blows[0][1], blows[1][0], blows[1][1], blows[2][0], blows[2][1],
            blows[3][0], blows[3][1], took[1], took[2], took[3], bad ? ": WRONG" : "");
    return bad;
}

}  // extern "C"
