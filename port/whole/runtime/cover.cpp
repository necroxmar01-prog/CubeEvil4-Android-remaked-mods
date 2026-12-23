// Low cover for the crouched Leon (wish of DevJunior, 22.12.2026: "Moverte agachado a lo largo de la cobertura. Asomarte
// al apuntar y volver a cubrirte al soltar. Solo quiero esto de la cobertura"). Compiled with the game's flags into
// libre4_main (re4_gamehooks_obj). No key of its own: crouched (runtime/locomotion.cpp) beside something low he is in
// cover.
//  - Where: only in the rooms of kRooms.
//  - What counts: the room's shot and sight collision (EatMgr, flag 0x800, as the game's aim test asks it) stands before
//    him at kLow over his feet and is open at kHigh, so that he is hidden crouched and shoots over it standing.
//  - Along it: runtime/free_move.cpp asks re4_cover_steer: the stick's way is laid along the cover's edge, he stays close
//    to it; into it he stays put; away from it he leaves it. At its end he stops for kEndHold frames, then walks on.
//  - The aim key: locomotion's crouch stands him up as ever, he aims over it; when it is let go
//    re4_cover_return puts him down again (still beside it, no run, no hit, no crouch key meanwhile).
#include "types.h"
#include "global.h"
#include "main.h"
#include "atari.h"
#include "player.h"
#include "re4_runtime.h"

#include <math.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" unsigned re4_pad_frame(void);
extern "C" int re4_move_crouched(void);  // runtime/locomotion.cpp

namespace {

const f32 kPi = 3.14159265f;
const f32 kLow = 450.0f;      // mm over his feet: hit there ...
const f32 kHigh = 1400.0f;    // ... and open there: low cover
const f32 kFind = 850.0f;     // mm from him to it for a new cover
const f32 kKeep = 1100.0f;    // mm within which it stays his
const f32 kBeside = 520.0f;   // mm from it he is drawn to while he walks along it
const f32 kDraw = 12.0f;      // mm a frame at most
const f32 kAhead = 420.0f;    // mm ahead along it where it must go on
const f32 kLeave = 0.60f;     // the stick this much away from it (cosine): he leaves it
const f32 kAlong = 0.35f;     // the stick at least this much along it: he walks
const int kEndHold = 14;      // frames he stops at its end with the stick held
const unsigned kApart = 20;   // frames after leaving without a new one

// (DevJunior, 22.12.2026: "solo será en las zonas ya cubierto, no quiero que te puedas cubrir donde sea ya que quedaría muy
// tosco") only in the rooms where the game itself makes Leon take cover: its own crouching passage, the catapults, the
// gatling guns, the crossbow and rocket Ganados, the helicopter's landing site. Elsewhere crouching is only crouching.
const u16 kRooms[] = {
    0x107,  // the lake house: the game's own crouching place (SceAt area type 0xE)
    0x202,  // the castle wall: four catapults
    0x209,  // the gallery: the gatling and the crossbows
    0x214,  // the three catapults
    0x300,  // the island's landing: the searchlight and the gatling
    0x301,  // the beach: crossbows and rocket launchers
    0x320,  // the helicopter and the gatling towers
    0x327,  // the camp: the gatling
};

bool coverRoom()
{
    for (u16 r : kRooms) {
        if (pG && pG->room_id == r) {
            return true;
        }
    }
    return false;
}

struct Cover {
    bool on;
    Vec n;           // its side towards him, level, of length 1
    f32 dist;
    unsigned frame;  // when it was last seen
};
Cover gCover;
unsigned gLeft;
int gAtEnd;
bool gPeek;
Vec gPeekPos;

f32 wrap(f32 a)
{
    while (a > kPi) {
        a -= 2.0f * kPi;
    }
    while (a < -kPi) {
        a += 2.0f * kPi;
    }
    return a;
}

// Low cover from `from` (his feet) in the level direction (dx, dz) within `reach`: its side and distance
bool probe(const Vec& from, f32 dx, f32 dz, f32 reach, Vec* n, f32* dist)
{
    Vec a = from, b, hit, nrm;
    a.y += kLow;
    b = a;
    b.x += dx * reach;
    b.z += dz * reach;
    if (!EatMgr.hitCheck(&a, &b, &hit, &nrm, 0x800, 0)) {
        return false;
    }
    const f32 len = sqrtf(nrm.x * nrm.x + nrm.z * nrm.z);
    if (len < 0.8f) {
        return false;  // a slope or a step, no side
    }
    const f32 d = sqrtf((hit.x - a.x) * (hit.x - a.x) + (hit.z - a.z) * (hit.z - a.z));
    a.y = b.y = from.y + kHigh;
    b.x = a.x + dx * (d + 600.0f);
    b.z = a.z + dz * (d + 600.0f);
    if (EatMgr.hitCheck(&a, &b, 0, 0, 0x800, 0)) {
        return false;  // a wall: nothing to look over
    }
    n->x = nrm.x / len;
    n->y = 0.0f;
    n->z = nrm.z / len;
    if (n->x * dx + n->z * dz > 0.0f) {  // the face's other side
        n->x = -n->x;
        n->z = -n->z;
    }
    *dist = d * fabsf(n->x * dx + n->z * dz);
    return true;
}

void look(cPlayer* pl)
{
    const unsigned now = re4_pad_frame();
    Vec n;
    f32 d;
    if (gCover.on) {
        bool have = probe(pl->pos, -gCover.n.x, -gCover.n.z, kKeep, &n, &d);
        for (int k = 0; !have && k < 2; k++) {  // round a bend
            const f32 c = 0.819f, s = k ? 0.574f : -0.574f;
            have = probe(pl->pos, -(gCover.n.x * c - gCover.n.z * s), -(gCover.n.x * s + gCover.n.z * c), kKeep, &n, &d);
        }
        if (have) {
            gCover.n = n;
            gCover.dist = d;
            gCover.frame = now;
            return;
        }
        gCover.on = false;
    }
    if (now - gLeft < kApart) {
        return;
    }
    f32 best = 1e9f;
    for (int k = 0; k < 8; k++) {
        const f32 a = pl->ang.y + (f32) k * kPi * 0.25f;
        if (probe(pl->pos, sinf(a), cosf(a), kFind, &n, &d) && d < best) {
            best = d;
            gCover.on = true;
            gCover.n = n;
            gCover.dist = d;
            gCover.frame = now;
        }
    }
    if (gCover.on) {
        gAtEnd = 0;
        static int said;
        if (said++ < 6) {
            re4_log("cover: low cover %.0f mm beside him", (double) gCover.dist);
        }
    }
}

}  // namespace

extern "C" {

// runtime/free_move.cpp, each frame of his walking routines: 0 no cover (the stick's way as it is), 1 along it (`target`,
// the way he turns to, changed when `pushed`), 2 he stays put
int re4_cover_steer(void* p, int pushed, float* target)
{
    cPlayer* pl = (cPlayer*) p;
    if (!pl || !re4_move_crouched()) {
        return 0;
    }
    if (!coverRoom()) {
        gCover.on = gPeek = false;
        return 0;
    }
    gPeek = false;  // down again
    look(pl);
    if (!gCover.on) {
        return 0;
    }
    if (!pushed || !target) {
        gAtEnd = 0;
        return 1;
    }
    const f32 dx = sinf(*target), dz = cosf(*target);
    if (dx * gCover.n.x + dz * gCover.n.z > kLeave) {
        gCover.on = false;
        gLeft = re4_pad_frame();
        return 0;
    }
    f32 tx = gCover.n.z, tz = -gCover.n.x;
    f32 along = dx * tx + dz * tz;
    if (along < 0.0f) {
        tx = -tx;
        tz = -tz;
        along = -along;
    }
    if (along < kAlong) {
        gAtEnd = 0;
        return 2;
    }
    Vec ahead = pl->pos, n;
    ahead.x += tx * kAhead;
    ahead.z += tz * kAhead;
    f32 d;
    bool goes = probe(ahead, -gCover.n.x, -gCover.n.z, kKeep, &n, &d);
    if (!goes) {  // a bend towards him: it stands before him instead
        goes = probe(pl->pos, tx, tz, kKeep, &n, &d);
    }
    if (!goes) {
        if (++gAtEnd <= kEndHold) {
            return 2;
        }
        gCover.on = false;
        gLeft = re4_pad_frame();
        gAtEnd = 0;
        return 0;
    }
    gAtEnd = 0;
    *target = wrap(atan2f(tx, tz));
    const f32 off = gCover.dist - kBeside;
    if (off > 0.0f && pl->r_no_1 == 1) {
        const f32 step = off > kDraw ? kDraw : off;
        pl->pos.x -= gCover.n.x * step;
        pl->pos.z -= gCover.n.z * step;
    }
    return 1;
}

// runtime/locomotion.cpp crouch(): he stands up because he aims (1 when from cover, remembered)
int re4_cover_peek(void* p)
{
    const cPlayer* pl = (const cPlayer*) p;
    gPeek = pl && gCover.on && re4_pad_frame() - gCover.frame <= 4u;
    if (gPeek) {
        gPeekPos = pl->pos;
        static int said;
        if (said++ < 4) {
            re4_log("cover: he looks over it to aim");
        }
    }
    return gPeek ? 1 : 0;
}

// the same, each frame he stands: 1 = down again now. `aims` his aiming routines, `free` standing or walking without the
// aim key, `ends` the crouch key or anything else he does
int re4_cover_return(void* p, int aims, int free, int ends)
{
    const cPlayer* pl = (const cPlayer*) p;
    if (!gPeek) {
        return 0;
    }
    const f32 dx = pl ? pl->pos.x - gPeekPos.x : 0.0f, dz = pl ? pl->pos.z - gPeekPos.z : 0.0f;
    if (!pl || ends || dx * dx + dz * dz > 1500.0f * 1500.0f) {
        gPeek = false;
        return 0;
    }
    if (aims || !free) {
        return 0;
    }
    gPeek = false;
    Vec n;
    f32 d;
    return probe(pl->pos, -gCover.n.x, -gCover.n.z, kKeep + 300.0f, &n, &d) ? 1 : 0;
}

}  // extern "C"
