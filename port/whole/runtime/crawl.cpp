// A Ganado on the floor drags himself to Leon with his hands and leaps at his legs (DevJunior, 23.12.2026: "que algunos zombies que
// estén tumbados esperando a tirarte con su agarre algunos se puedan arrastrar con sus manos hacia ti y hacerte el agarre en el
// suelo"). Compiled with the game's flags into libre4_main. runtime/finisher.cpp's floorGrab draws who does it, starts him here and
// begins the hold from the floor (patch 1003) when this says he has Leon.
//
// The motions are library rows of a pack's melee/react.dat (port/tools/crawl_pack.py): crawl_roll (from his back onto his belly),
// crawl_go, crawl_loop (the remake's dying Ganado, quicker), crawl_lunge (RE6's zombie). None in the pack: nobody crawls.
//
// He stays in the game's lying routine (em10.cpp DownWakeWait, r_no_1 0x1E) the whole time, so a shot, a kick or a finisher finds him
// as any other one on the floor and ends it; only his motion and WakeTimer (his way up) are kept here. The clips begin with the hips
// over the root and the head ahead, while the game's way down may leave the head behind the root: at the start the root is laid
// under him anew and what the blend starts from (cParts::prevMat) turned back by as much, so his body does not move.
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "motion.h"
#include "math_sub_decl.h"
#include "snd.h"
#include "rnd.h"
#include "em.h"
#include "em_sub.h"
#include "em10.h"
#include "atari.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "re4_runtime.h"

extern "C" void re4_log(const char* fmt, ...);
extern "C" void* re4_react_clip(const char* name, int* last);  // runtime/react.cpp
extern "C" int re4_dodge_active(void);                          // runtime/dodge.cpp
extern "C" void re4_dodge_through(const Vec* pos, f32 radius);
extern cPlayer* pPL;

namespace {

const f32 kNear = 1200.0f, kFar = 6500.0f;  // mm from his hips to Leon, to begin
const f32 kGiveUp = 8000.0f;
const f32 kHeight = 350.0f;                 // no crawling up or down to him
const f32 kSide = 1.9f;                     // rad off his head's direction: Leon behind his feet is no goal
const f32 kTurn = 0.042f;                   // rad a frame, about 70 degrees a second
const f32 kLeap = 1800.0f;                  // from here he leaps (his own way 990, his arms 600 ahead of his hips)
const f32 kLeapAim = 0.45f;
const f32 kReach = 450.0f;                  // a hand or his head this near to Leon (from above) has his leg
const int kLeapFrom = 26, kLeapTo = 46;     // the frames of the leap in which his hands can have him (he lands on 40)
const int kLeapOver = 62;
const int kLongest = 330, kStuck = 40;
const int kLies = 40;                       // after a leap that missed: frames until he gets up

enum { P_NONE, P_ROLL, P_GO, P_LOOP, P_LEAP };
const char* const kName[] = {"", "crawl_roll", "crawl_go", "crawl_loop", "crawl_lunge"};

struct Crawl {
    cEm* em;
    void* mot;
    int phase, last, frames, still, voice;
    Vec was;
};
Crawl gCrawl[2];
unsigned gSaid;

f32 wrap(f32 a)
{
    while (a > PI) {
        a -= 2.0f * PI;
    }
    while (a < -PI) {
        a += 2.0f * PI;
    }
    return a;
}

Crawl* of(const void* em)
{
    for (Crawl& c : gCrawl) {
        if (em && c.em == em) {
            return &c;
        }
    }
    return 0;
}

bool play(Crawl& c, int phase, int hokan)
{
    int last = 0;
    void* mot = re4_react_clip(kName[phase], &last);
    if (!mot) {
        return false;
    }
    // flag 1: his root's way moves him; 4: a loop
    MotionSetCore(c.em, &c.em->Motion, mot, 0, hokan, phase == P_LOOP ? 5 : 1, 0);
    c.phase = phase;
    c.mot = mot;
    c.last = last;
    return true;
}

// The root under his hips, heading `ang`; the poses the blend starts from turned back, so that he lies as he lay
void layRoot(cEm* em, f32 ang)
{
    cParts* hip = em->getPartsPtr(0);
    const f32 d = em->ang.y - ang, s = sinf(d), c = cosf(d);
    Mtx r0;
    PSMTXCopy(hip->prevMat, r0);
    r0[0][3] = r0[1][3] = r0[2][3] = 0.0f;
    Mtx back = {{c, 0.0f, s, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {-s, 0.0f, c, 0.0f}};
    PSMTXConcat(back, r0, back);
    for (cParts* p = em->pList; p; p = p->pList) {
        if (p->pParent == (cCoord*) hip) {
            Mtx m;
            PSMTXConcat(back, p->prevMat, m);
            PSMTXCopy(m, p->prevMat);
        }
    }
    const f32 y = hip->prevMat[1][3];
    PSMTXIdentity(hip->prevMat);
    hip->prevMat[1][3] = y;
    em->pos.x = hip->world.x;
    em->pos.z = hip->world.z;
    em->ang.y = ang;
}

// Leon's place against him: how far, and how far off his heading
f32 toLeon(const cEm* em, f32 ang, f32* off)
{
    const f32 dx = pPL->pos.x - em->pos.x, dz = pPL->pos.z - em->pos.z;
    *off = wrap(atan2f(dx, dz) - ang);
    return sqrtf(dx * dx + dz * dz);
}

bool wallBetween(const Vec& from)
{
    Vec a = from, b = pPL->pos, hit, n;
    a.y += 400.0f;
    b.y += 400.0f;
    return EatMgr.hitCheck(&a, &b, &hit, &n, 0x800, 0) != 0;
}

bool hasLeon(cEm* em)
{
    static const int kParts[] = {10, 16, 4};  // the hands, the head
    for (int i : kParts) {
        const cParts* p = em->getPartsPtr(i);
        const f32 dx = p->world.x - pPL->pos.x, dz = p->world.z - pPL->pos.z;
        if (dx * dx + dz * dz < kReach * kReach && fabsf(p->world.y - pPL->pos.y) < 950.0f) {
            return true;
        }
    }
    return false;
}

int over(Crawl& c, const char* why)
{
    FREE_EM10* w = EM10_WK(c.em);
    if (c.phase != P_LEAP && c.phase != P_ROLL && (void*) c.em->Motion.pMot == c.mot) {
        // flat on his belly: the leap's last frame, held
        int last = 0;
        if (void* mot = re4_react_clip(kName[P_LEAP], &last)) {
            MotionSetCore(c.em, &c.em->Motion, mot, 0, 10, 1, last);
        }
    }
    w->WakeTimer = (s16) kLies;
    if (gSaid++ < 40) {
        re4_log("crawl: a Ganado (id %#x) stops after %d frames: %s", (unsigned) c.em->id, c.frames, why);
    }
    c.em = 0;
    return 3;
}

}  // namespace

extern "C" {

// 1: the pack has the motions
int re4_crawl_has(void)
{
    int last;
    return re4_react_clip(kName[P_ROLL], &last) && re4_react_clip(kName[P_GO], &last) && re4_react_clip(kName[P_LOOP], &last) &&
           re4_react_clip(kName[P_LEAP], &last);
}

// One lying there sets off, if Leon is where he can get to him; 1 he does
int re4_crawl_start(void* emv)
{
    cEm* em = (cEm*) emv;
    if (!em || !pPL || em->hp <= 0 || of(em) || !re4_crawl_has()) {
        return 0;
    }
    Crawl* c = 0;
    for (Crawl& s : gCrawl) {
        if (!s.em || s.em->r_no_0 != 1 || s.em->r_no_1 != 0x1E || (void*) s.em->Motion.pMot != s.mot) {
            c = &s;  // free, or its Ganado does something else (hit, gone)
        }
    }
    if (!c) {
        return 0;
    }
    const cParts* hip = em->getPartsPtr(0);
    const cParts* head = em->getPartsPtr(4);
    const cParts* waist = em->getPartsPtr(1);
    const f32 ang = atan2f(head->world.x - hip->world.x, head->world.z - hip->world.z);
    f32 off;
    const f32 d = toLeon(em, ang, &off);
    if (d < kNear || d > kFar || fabsf(off) > kSide || fabsf(em->pos.y - pPL->pos.y) > kHeight || wallBetween(hip->world)) {
        return 0;
    }
    const bool back = waist->mat[1][2] > 0.0f;  // his front up
    memset(c, 0, sizeof(*c));
    c->em = em;
    if (!play(*c, back ? P_ROLL : P_GO, 8)) {
        c->em = 0;
        return 0;
    }
    layRoot(em, ang);
    c->was = em->pos;
    c->voice = 1;
    if (gSaid++ < 40) {
        re4_log("crawl: a Ganado (id %#x) %s crawls to Leon, %.0f mm away", (unsigned) em->id, back ? "rolls over and" : "on his belly", (double) d);
    }
    return 1;
}

// Every frame he lies there (after his motion moved): 0 he does not crawl, 1 he does, 2 he has Leon's leg, 3 just over
int re4_crawl_move(void* emv)
{
    Crawl* cp = of(emv);
    if (!cp) {
        return 0;
    }
    Crawl& c = *cp;
    cEm* em = c.em;
    FREE_EM10* w = EM10_WK(em);
    if (em->hp <= 0 || (void*) em->Motion.pMot != c.mot) {
        c.em = 0;
        return 0;  // hit, dead: the game has him
    }
    c.frames++;
    w->WakeTimer = 4;
    f32 off;
    const f32 d = toLeon(em, em->ang.y, &off), at = em->Motion.Seq_frame;
    if (c.phase != P_ROLL) {
        w->Be_flg &= ~0x20;  // on his belly: hits and his way up from there
    }
    if (c.phase == P_LEAP) {
        if (at < 14.0f) {
            em->ang.y = wrap(em->ang.y + fmaxf(-kTurn, fminf(kTurn, off)));
        }
        if (at >= (f32) kLeapFrom && at <= (f32) kLeapTo && hasLeon(em)) {
            if (!re4_dodge_active()) {
                return 2;
            }
            re4_dodge_through(&em->getPartsPtr(10)->world, 300.0f);
        }
        return at >= (f32) kLeapOver ? over(c, "he missed him") : 1;
    }
    if (pPL->r_no_0 != 0 && d < 2000.0f && !re4_dodge_active()) {
        return over(c, "Leon has him or is held");
    }
    if (d > kGiveUp || fabsf(em->pos.y - pPL->pos.y) > kHeight) {
        return over(c, "Leon is out of reach");
    }
    if (c.frames > kLongest) {
        return over(c, "too long");
    }
    if (c.phase == P_ROLL) {
        if (at >= (f32) c.last - 1.0f) {
            play(c, P_GO, 4);
        }
        return 1;
    }
    em->ang.y = wrap(em->ang.y + fmaxf(-kTurn, fminf(kTurn, off)));
    if (c.phase == P_GO && at >= (f32) c.last - 1.0f) {
        play(c, P_LOOP, 4);
    }
    if (++c.still >= kStuck) {
        const f32 dx = em->pos.x - c.was.x, dz = em->pos.z - c.was.z;
        if (dx * dx + dz * dz < 150.0f * 150.0f) {
            return over(c, "something is in his way");
        }
        c.still = 0;
        c.was = em->pos;
    }
    if (c.frames > 20 && d < kLeap && fabsf(off) < kLeapAim) {
        if (d < 700.0f && hasLeon(em) && !re4_dodge_active()) {
            return 2;  // Leon came to him
        }
        play(c, P_LEAP, 8);
        c.voice = 2;
    }
    return 1;
}

// He grabs Leon (finisher.cpp floorGrab has changed his routine)
void re4_crawl_end(void* em)
{
    if (Crawl* c = of(em)) {
        c->em = 0;
    }
}

// Patch 1021 (em10.cpp DownWakeWait; the voices are the module's own): 1 he sets off, 2 he leaps, 0 nothing to say
int re4_crawl_voice(void* em)
{
    Crawl* c = of(em);
    if (!c) {
        return 0;
    }
    const int v = c->voice;
    c->voice = 0;
    return v;
}

// For the runtime test: `path` a react.dat that holds two poses more, test_up / test_down (the game's lying ones), `bones` a Ganado's
// parts ("parent x y z" a line), `out` a file for their places. Leon stands still 4 m off, then walks off sideways after the
// second leap would come. Returns 0, else what is wrong.
int re4_crawl_probe(const char* bones, const char* out)
{
    static const char* const kPose[] = {"test_up", "test_down"};
    int bad = 0;
    FILE* o = fopen(out, "w");
    cPlayer* const keepPl = pPL;
    alignas(16) static u8 leon[sizeof(cPlayer)];
    memset(leon, 0, sizeof leon);
    pPL = (cPlayer*) leon;
    const f32 speed = pG->Speed;
    pG->Speed = 1.0f;
    for (int run = 0; run < 2; run++) {
        const int kMost = 80;
        alignas(16) static u8 mem[sizeof(cEm10)], parts[kMost][sizeof(cParts)];
        memset(mem, 0, sizeof mem);
        memset(parts, 0, sizeof parts);
        cEm* em = (cEm*) mem;
        em->scale.x = em->scale.y = em->scale.z = 1.0f;
        em->r_scale = em->scale;
        PSMTXIdentity(em->mat);
        PSMTXIdentity(em->l_mat);
        FILE* f = fopen(bones, "r");
        int n = 0, parent;
        Vec p0;
        while (f && n < kMost && fscanf(f, "%d %f %f %f", &parent, &p0.x, &p0.y, &p0.z) == 4) {
            cParts* p = (cParts*) parts[n];
            p->pos = p0;
            p->scale = em->scale;
            p->pParent = parent < 0 ? (cCoord*) em : (cCoord*) parts[parent];
            PSMTXIdentity(p->lt_inv_mat);
            const cParts* q = parent < 0 ? 0 : (const cParts*) parts[parent];
            for (int k = 0; k < 3; k++) {
                p->lt_inv_mat[k][3] = (q ? q->lt_inv_mat[k][3] : 0.0f) - (&p0.x)[k];
            }
            if (n) {
                ((cParts*) parts[n - 1])->pList = p;
            }
            n++;
        }
        if (f) {
            fclose(f);
        }
        if (n < 26) {
            bad |= 1;
            break;
        }
        em->pList = (cParts*) parts[0];
        em->nParts = (u8) n;
        em->hp = 100;
        em->r_no_0 = 1;
        em->r_no_1 = 0x1E;
        em->Motion.Seq_speed = 1.0f;
        em->ang.y = 0.7f;
        int last = 0;
        void* pose = re4_react_clip(kPose[run], &last);
        if (!pose) {
            bad |= 2;
            break;
        }
        MotionSetCore(em, &em->Motion, pose, 0, 0, 1, 0);
        em->Motion.Seq_speed = 0.0f;
        MotionMove(em, 0);
        em->Motion.Seq_speed = 1.0f;
        const Vec hip = em->getPartsPtr(0)->world, head = em->getPartsPtr(4)->world;
        const f32 lies = atan2f(head.x - hip.x, head.z - hip.z);
        pPL->pos.x = hip.x + sinf(lies + 0.8f) * 4000.0f;  // 46 degrees off his head's way
        pPL->pos.z = hip.z + cosf(lies + 0.8f) * 4000.0f;
        Vec was[kMost];
        for (int i = 0; i < n; i++) {
            was[i] = em->getPartsPtr(i)->world;
        }
        if (!re4_crawl_start(em)) {
            bad |= 4;
            break;
        }
        f32 jump = 0.0f, low = 1000.0f;
        int state = 1, k = 0, jumpAt = 0, leap = -1;
        for (; k < 400 && state == 1; k++) {
            MotionMove(em, 0);
            state = re4_crawl_move(em);
            for (int i = 0; i < 26; i++) {
                const Vec v = em->getPartsPtr(i)->world;
                const f32 dx = v.x - was[i].x, dy = v.y - was[i].y, dz = v.z - was[i].z, j = sqrtf(dx * dx + dy * dy + dz * dz);
                const Crawl* c = of(em);
                if (j > jump && (!c || c->phase != P_LEAP)) {
                    jump = j;
                    jumpAt = k;
                }
                low = v.y < low ? v.y : low;
                was[i] = v;
                if (o) {
                    fprintf(o, "%.0f %.0f %.0f ", v.x, v.y, v.z);
                }
            }
            if (re4_crawl_voice(em) == 2) {
                leap = k;
            }
            if (o) {
                fprintf(o, "%.0f %.0f\n", pPL->pos.x, pPL->pos.z);
            }
        }
        re4_log("  finishers: a Ganado %s crawls 4 m: result %d (2: he has Leon) after %d frames, the leap on %d; the farthest a part went in a "
                "frame before it %.0f mm (frame %d); lowest %.0f", kPose[run], state, k, leap, (double) jump, jumpAt, (double) low);
        bad |= state != 2 || k < 60 || k > 260 ? 8 : 0;
        bad |= jump > 300.0f ? 0x10 : 0;
        re4_crawl_end(em);
        // the same leap with Leon out of the way: he misses and lies there
    }
    if (o) {
        fclose(o);
    }
    pPL = keepPl;
    pG->Speed = speed;
    return bad;
}

}  // extern "C"
