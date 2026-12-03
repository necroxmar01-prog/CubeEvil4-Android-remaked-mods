// Leon's dodge (wish of DevJunior, 01.12.2026: "the dodge at any time", with the clips of the PC mod "Dodge Roll and
// Sprint"; 02.12.2026: "let's go with the first one", the first point of the plan): the remake's escapes in the active
// pack's melee/move.dat (0xF0 + k, port/tools/dodge_moves.py; runtime/locomotion.cpp re4_move_dodge), played as a
// routine of his own (SetPlDamage: routine 4, the clip's root motion moves him), without being hurt over its fast part.
//
// The keys (the game's own; no new button):
//  - aiming (the aim key held): the run key (B) dodges at once, the way the main stick points against where he aims:
//    ahead a forward roll, back the quick duck back, left / right the side rolls; the stick at rest: the quick duck
//    back too (03.12.2026; before: down on the spot). He keeps facing where he aimed;
//  - otherwise the run key twice within kTapFrames game frames: a roll the way the stick points (he turns to it
//    first), the stick at rest the quick duck back;
//  - hurt (a hit's reaction, routine 1) from kEscapeShare of its motion on: the run key rolls him out of it, as the
//    remake's "escape from a stagger" (the mod's own option of the same name).
// From the clip's cancel frame on (where its travel is done) the aim, the knife, the fire or action key or another
// dodge cut it short; else it plays to its end. He is never hurt before the clip's safe frame.
#include "types.h"
#include "global.h"
#include "main.h"
#include "joy.h"
#include "player.h"
#include "pl_sub.h"
#include "pl_wep.h"
#include "motion.h"
#include "item.h"

#include <math.h>

extern GLOBAL_WK* pG;
extern cPlayer* pPL;

extern "C" void re4_log(const char* fmt, ...);
extern "C" void* re4_move_dodge(int k, unsigned* last, unsigned* cancel, unsigned* safe);  // runtime/locomotion.cpp
extern "C" int re4_free_cam_yaw(float* yaw);  // runtime/free_move.cpp: the free camera's yaw, 0 when it has none
extern "C" int re4_fists_yield(int end);      // runtime/fists.cpp: a blow past its cancel frame (ends for the dodge)

namespace {

const int kTapFrames = 14;         // the run key's second press within this many game frames: a dodge (9 before
                                   // 03.12.2026, DevJunior: "algunos esquives no suceden")
const f32 kPace = 1.3f;            // the dodges' pace against their clips' (the forward roll took 2 s)
const f32 kEscapeShare = 0.55f;    // of a hit's reaction played before the run key rolls him out
const f32 kRange = 56.0f;          // the main stick's reach after PADClamp
const f32 kDead = 0.35f;           // below this share of the stick: at rest
const u32 kRun = 0x40000000u;      // the run key (B) in Key
const u32 kAim = 0x10u;            // the aim key in Key
const u32 kAct = 0x100u | 0x200u;  // the fire / action keys

enum {
    kBackDuck = 0, kHandspring = 1, kBackflip = 2, kLeft = 3, kRight = 4, kCrouch = 5, kForward = 6, kTurnBack = 7,
};
const char* const kName[8] = {"back (duck)", "back handspring", "backflip", "left", "right", "down on the spot",
                              "forward roll", "forward, turning"};

int gSinceRun = 1000;   // game frames since the run key was last pressed
void* gMot;
unsigned gLast, gCancel, gSafe;
int gKind = -1;
unsigned gFrame;
unsigned gDodges;
int gSaid;

f32 wrap(f32 a)
{
    while (a > 3.1415927f) {
        a -= 6.2831853f;
    }
    while (a < -3.1415927f) {
        a += 6.2831853f;
    }
    return a;
}

f32 axis(s8 v)
{
    const f32 f = (f32) v / kRange;
    return f > 1.0f ? 1.0f : f < -1.0f ? -1.0f : f;
}

bool knifeKey()
{
    return (Key.trg & 0x800) != 0 || (Joy[0].trg & 0x40) != 0;
}

void plDodge(cPlayer* pl)
{
    switch (pl->r_no_2) {
    case 0:
        MotionSetCore(pl, &pl->Motion, gMot, 0, 3, 1, 0);
        pl->Motion.Seq_speed = kPace;
        pl->dmg.set(0, (int) ((f32) gSafe / kPace) + 1);  // not hurt over the dodge's fast part
        gFrame = 0;
        pl->r_no_2 = 1;
        break;
    case 1: {
        const u32 end = MotionMove(pl, 0);
        gFrame = (unsigned) pl->Motion.Seq_frame;  // the clip's frame (it plays at kPace)
        const bool act = (Key.on & kAim) || (Key.trg & (kAct | kRun)) || knifeKey();
        if (end || gFrame >= gLast || (gFrame >= gCancel && act)) {
            if (gSaid < 12) {
                gSaid++;
                re4_log("dodge: %s over after %u of %u frames%s", kName[gKind], gFrame, gLast,
                        gFrame < gLast ? " (cut short by a key)" : "");
            }
            gKind = -1;
            EndPlDamage();
        }
        break;
    }
    }
}

// Whether he may dodge now; `hurt`: from a hit's reaction
bool canDodge(cPlayer* pl, bool* hurt)
{
    *hurt = false;
    if (!pG || pG->Rno0 != 3 || pG->pl_type != 0 || StaFlagChk(pG, STA_EVENT) || StaFlagChk(pG, STA_SUB_SCRN) ||
        pl->stat.check(cPlayer::F_EVENT) || pl->stat.check(cPlayer::F_CROUCH) || gKind >= 0) {
        return false;
    }
    if (pl->r_no_0 == 1) {
        const f32 last = (f32) (pl->Motion.pMot ? (pl->Motion.pMot->maxFrame & 0x3FFF) : 0);
        *hurt = last > 0.0f && pl->Motion.Seq_frame >= kEscapeShare * last;
        return *hurt;
    }
    if (pl->r_no_0 == 4 && Pl_func_tbl[4] != plDodge && re4_fists_yield(0)) {
        return true;  // a fists blow past its cancel frame
    }
    return pl->r_no_0 == 0 && (pl->r_no_1 <= 6 || pl->r_no_1 == 0xB);
}

}  // namespace

extern "C" {

// runtime/free_move.cpp re4_player_input (patch 0900, the game thread, every frame of Leon's move before the routines
// read the keys)
void re4_dodge_input(cPlayer* pl)
{
    if (!pl) {
        return;
    }
    if (gKind >= 0 && (pl->r_no_0 != 4 || Pl_func_tbl[4] != plDodge)) {
        if (gSaid < 12) {
            gSaid++;
            re4_log("dodge: %s cut short by another routine (%d/%d)", kName[gKind], (int) pl->r_no_0,
                    (int) pl->r_no_1);
        }
        gKind = -1;  // a grab, a hit, an event took him out of it
    }
    const bool run = (Key.trg & kRun) != 0;
    const int since = gSinceRun;
    if (gSinceRun < 1000) {
        gSinceRun++;
    }
    if (run) {
        gSinceRun = 0;
    }
    bool hurt = false;
    if (!run || !canDodge(pl, &hurt)) {
        return;
    }
    const bool aiming = (Key.on & kAim) != 0 && pl->r_no_0 == 0 && pl->r_no_1 == 6;
    if (!aiming && !hurt && since > kTapFrames) {
        return;  // the first press: he runs as ever
    }
    const f32 sx = axis(Key.stickX), sy = axis(Key.stickY);
    const bool still = sqrtf(sx * sx + sy * sy) < kDead;
    f32 camYaw = pl->ang.y;
    if (!re4_free_cam_yaw(&camYaw)) {
        camYaw = pl->ang.y;
    }
    const f32 way = wrap(camYaw - atan2f(sx, sy));  // the stick's way in the world (the game's yaw)
    int kind;
    f32 face = pl->ang.y;
    if (aiming) {
        // where he aims stays ahead: the clip by the stick's way against it (right = a smaller angle)
        const f32 rel = wrap(way - pl->ang.y);
        // the stick at rest: the quick duck back (before 03.12.2026 down on the spot; DevJunior: "se agacha cuando no
        // debe de hacer eso en un enfrentamiento")
        kind = still ? kBackDuck : fabsf(rel) < 0.785f ? kForward : fabsf(rel) > 2.356f ? kBackDuck
                                                                  : rel > 0.0f ? kLeft : kRight;
    } else if (still) {
        kind = kBackDuck;
    } else {
        kind = kForward;
        face = way;  // a roll the way he is pushed
    }
    unsigned last = 0, cancel = 0, safe = 0;
    void* mot = re4_move_dodge(kind, &last, &cancel, &safe);
    if (!mot && kind != kBackDuck) {
        kind = kBackDuck;  // a pack with only some of them
        mot = re4_move_dodge(kind, &last, &cancel, &safe);
    }
    if (!mot) {
        if (gSaid < 3) {
            gSaid++;
            re4_log("dodge: the pack's move.dat has no dodges (port/tools/dodge_moves.py): none");
        }
        return;
    }
    if (pl->r_no_0 == 0) {
        // the gun shown, the knife away, a reload given up (as the reload's cancel, free_move.cpp reloadCancel)
        if (pl->r_no_1 == 6 && pl->r_no_2 == 4 && pl->Wep && pl->Wep->m_pWep && ItemMgr.reloadable() != 0 &&
            pl->Wep->m_pWep->getStat() == cObjWep::S_RELOAD) {
            pl->Wep->m_pWep->setStat(cObjWep::S_STAY);
        }
        pl->interrupt();
    }
    if (pl->r_no_0 == 4) {
        re4_fists_yield(1);  // out of a fists blow
    }
    gMot = mot;
    gLast = last;
    gCancel = cancel;
    gSafe = safe;
    gKind = kind;
    pl->ang.y = face;
    SetPlDamage(0, plDodge);
    Key.trg &= ~(u64) kRun;  // the press is the dodge's, not a run's or the camera's
    Key.on &= ~(u64) kRun;
    gSinceRun = 1000;
    gDodges++;
    if (gSaid < 12 || gDodges % 50 == 0) {
        gSaid++;
        re4_log("dodge %u: %s (%s; %u frames, cut short from %u, not hurt to %u)", gDodges, kName[kind],
                hurt ? "out of a hit's reaction" : aiming ? "aiming, the run key" : "the run key twice", last, cancel,
                safe);
    }
}

}  // extern "C"
