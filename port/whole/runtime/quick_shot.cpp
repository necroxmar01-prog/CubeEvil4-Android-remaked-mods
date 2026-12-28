// Resident Evil 6's quick shot (DevJunior, 28.12.2026: "¿podemos añadir la mecánica de disparo rápido del 6?"): the aim and the
// fire key pressed together with a handgun or a magnum. Leon throws himself round at the nearest enemy, also one beside or
// behind him, and fires one round without aiming; a villager hit within kStun reels, open to a kick. RE6 pays with stamina;
// here he has kCharges of them, one back every kBack frames; none left: he aims as ever.
//
// The clips are RE6's own (fists.dat qs_f, qs_l, qs_r, qs_b; port/tools/re6_moves_pack.py --quick): "hit" is the frame of the
// shot, on which the barrel points ahead, "cancel" the one from which he may do something else. The shot is the gun's own (round,
// flash, sound, damage). On with "Fists and kicks" and a pack that has the clips. Compiled with the game's flags into libre4_main.
#include "types.h"
#include "global.h"
#include "em.h"
#include "joy.h"
#include "main.h"
#include "math_sub.h"
#include "motion.h"
#include "player.h"
#include "pl_body.h"
#include "pl_sub.h"
#include "pl_wep.h"

#include <math.h>

extern GLOBAL_WK* pG;
extern cPlayer* pPL;

extern "C" void re4_log(const char* fmt, ...);
extern "C" void re4_add_play_hook(void (*hook)(unsigned));  // core_bridge.cpp
extern "C" void* re4_fists_clip(const char* name, unsigned* last, unsigned* safe, unsigned* cancel);  // runtime/fists.cpp
extern "C" int re4_fists_on(void);                 // runtime/fists.cpp
extern "C" int re4_fists_drop(void* pl, int age);  // runtime/fists.cpp: a blow at most `age` frames old ends without a hit
extern "C" int re4_move_holds(void);               // runtime/locomotion.cpp: 2 a handgun or a magnum
extern "C" void* re4_lock_quick(void* player, float reach, float ahead, float* at);  // runtime/lock_on.cpp
extern "C" int re4_free_cam_yaw(float* yaw);       // runtime/free_move.cpp
extern "C" void re4_camera_recenter(void);
extern "C" void re4_stun_villager(void* em);       // runtime/parry.cpp
extern "C" int re4_lie_active(void);               // runtime/lying.cpp
extern "C" float re4_bullet_share(void);           // runtime/dodge.cpp
extern "C" int re4probe_quick_shot(void);

void EndPlDamage();

namespace {

const u32 kAim = 0x10u, kFire = 0x80u;
const int kTogether = 4;          // frames between the two keys (RE6: 0.1 s at 60 a second; the game reads them at 30)
const f32 kReach = 10000.0f;      // mm (RE6: 10 m)
const f32 kStun = 6000.0f;        // mm within which the one hit reels
const int kCharges = 3, kBack = 75;  // frames until the next one is back (2.5 s)
const f32 kPi = 3.1415927f;

struct Way {
    const char* clip;
    f32 turn;  // how far the clip turns him
};
const Way kWays[4] = {{"qs_f", 0.0f}, {"qs_l", 1.5707964f}, {"qs_r", -1.5707964f}, {"qs_b", kPi}};

int gAimAge = 1000;               // frames since the aim key went down
int gCharges = kCharges, gWait;
int gPlaying = -1;
bool gShot, gHooked;
unsigned gLast, gHit, gCancel;
f32 gTurnLeft;                    // what he still turns beside the clip's own turn
unsigned gSaid;

f32 wrapPi(f32 a)
{
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

// Which clip for a foe `off` his facing: ahead up to 45 degrees, behind from 135 on
int wayOf(f32 off)
{
    const f32 a = fabsf(off);
    return a < kPi * 0.25f ? 0 : a > kPi * 0.75f ? 3 : off > 0.0f ? 1 : 2;
}

// One frame of the charges
void recharge()
{
    if (gCharges >= kCharges) {
        gWait = 0;
    } else if (++gWait >= kBack) {
        gWait = 0;
        gCharges++;
    }
}

void end(cPlayer* pl)
{
    gPlaying = -1;
    pl->Motion.Seq_speed = 1.0f;
    EndPlDamage();
}

void shoot(cPlayer* pl)
{
    cObjWep* gun = pl->Wep ? WEP_OBJ(pl) : 0;
    if (!gun || !gun->bulletNum()) {
        return;
    }
    float at[3];
    cEm* foe = (cEm*) re4_lock_quick(pl, kReach, pl->ang.y, at);
    if (foe) {
        // the last degrees: he moved meanwhile
        f32 off = wrapPi(atan2f(at[0] - pl->pos.x, at[2] - pl->pos.z) - pl->ang.y);
        if (fabsf(off) > 0.8f) {
            foe = 0;
        } else {
            pl->ang.y = LIMIT_ANGLE(pl->ang.y + off);
        }
    }
    pl->partsWorldCalc();
    const cParts* hand = pl->getPartsPtr(10);
    Vec from = {234.5f, -24.0f, 38.33f};  // the muzzle in the hand (pl_handgun.cpp wep02_r3_fire00)
    PSMTXMultVec(((cParts*) hand)->mat, &from, &from);
    Vec to;
    if (foe) {
        const f32 dx = at[0] - from.x, dy = at[1] - from.y, dz = at[2] - from.z;
        const f32 d = sqrtf(dx * dx + dy * dy + dz * dz);
        const f32 far = d > 1.0f ? 50000.0f / d : 0.0f;
        to.x = from.x + dx * far;
        to.y = from.y + dy * far;
        to.z = from.z + dz * far;
    } else {
        to.x = from.x + sinf(pl->ang.y) * 50000.0f;
        to.y = from.y;
        to.z = from.z + cosf(pl->ang.y) * 50000.0f;
    }
    const s16 before = foe ? foe->hp : 0;
    gun->trigger();
    const u32 hits = PlWepHitCheck2(pl, &from, &to, pG->weapon_no, 0, 6000.0f);
    gun->r_no_0 = 2;
    gun->r_no_1 = 0;
    pl->m_Work4 = 1;
    pl->m_Work5 = 1;
    f32 d = 0.0f;
    if (foe) {
        const f32 dx = foe->pos.x - pl->pos.x, dz = foe->pos.z - pl->pos.z;
        d = sqrtf(dx * dx + dz * dz);
        if (hits && d <= kStun) {
            re4_stun_villager(foe);
        }
    }
    if (gSaid < 40) {
        gSaid++;
        re4_log("quick shot: %s, weapon %d, %s %.1f m away, %u hit, his life %d (before the shot), %d left", kWays[gPlaying].clip,
                (int) pG->weapon_no, foe ? "a foe" : "nobody", (double) (d * 0.001f), (unsigned) hits, (int) before, gCharges);
    }
}

void plQuick(cPlayer* pl)
{
    if (gPlaying < 0) {
        pl->Motion.Seq_speed = 1.0f;
        EndPlDamage();
        return;
    }
    if (pl->r_no_2 == 0) {
        unsigned last, hit, cancel;
        void* mot = re4_fists_clip(kWays[gPlaying].clip, &last, &hit, &cancel);
        if (!mot) {
            end(pl);
            return;
        }
        MotionSetCore(pl, &pl->Motion, mot, 0, 3, 1, 0);
        gLast = last;
        gHit = hit;
        gCancel = cancel;
        gShot = false;
        pl->r_no_2 = 1;
    }
    pl->Motion.Seq_speed = re4_bullet_share();
    if (!gShot && gHit) {
        const f32 step = gTurnLeft / (f32) (gHit > (unsigned) pl->Motion.Seq_frame ? gHit - (unsigned) pl->Motion.Seq_frame : 1u);
        pl->ang.y = LIMIT_ANGLE(pl->ang.y + step);
        gTurnLeft -= step;
    }
    pl->setStatus(EM_STATUS_IK_OFF);
    const u32 over = MotionMove(pl, 0);
    const f32 frame = pl->Motion.Seq_frame;
    if (!gShot && frame >= (f32) gHit) {
        gShot = true;
        shoot(pl);
    }
    const f32 sx = (f32) Key.stickX / 56.0f, sy = (f32) Key.stickY / 56.0f;
    const bool wants = (Key.on & kAim) || (Key.trg & 0x40000F0Fu) || sx * sx + sy * sy > 0.25f;
    if (over || frame >= (f32) gLast - 1.0f || (frame >= (f32) gCancel && wants)) {
        end(pl);
    }
}

// Every frame of play: the charges; a shot cut short by a blow or an event is forgotten
void watch(unsigned)
{
    recharge();
    if (gPlaying >= 0 && pPL && !(pPL->r_no_0 == 4 && Pl_func_tbl[4] == plQuick)) {
        gPlaying = -1;
        pPL->Motion.Seq_speed = 1.0f;
    }
}

bool ready(cPlayer* pl)
{
    if (gCharges <= 0 || gPlaying >= 0 || re4_move_holds() != 2 || !re4_fists_on() || re4_lie_active() || !pl->Wep || !WEP_OBJ(pl) ||
        !WEP_OBJ(pl)->bulletNum() || pl->stat.check(cPlayer::F_EVENT) || pl->stat.check(cPlayer::F_CROUCH) || pG->Rno0 != 3 ||
        StaFlagChk(pG, STA_EVENT) || StaFlagChk(pG, STA_SUB_SCRN) || StaFlagChk(pG, STA_PL_DONT_FIRE) ||
        StaFlagChk(pG, STA_ACT_DONT_FIRE)) {
        return false;
    }
    unsigned a, b, c;
    return re4_fists_clip(kWays[0].clip, &a, &b, &c) && re4_fists_clip(kWays[1].clip, &a, &b, &c) &&
           re4_fists_clip(kWays[2].clip, &a, &b, &c) && re4_fists_clip(kWays[3].clip, &a, &b, &c);
}

}  // namespace

// runtime/free_move.cpp re4_player_input, after the blows read their keys
extern "C" void re4_quick_shot_input(cPlayer* pl)
{
    if (!pl || !pG) {
        return;
    }
    if (!gHooked) {
        gHooked = true;
        re4_add_play_hook(watch);
    }
    gAimAge = (Key.trg & kAim) ? 0 : gAimAge < 1000 ? gAimAge + 1 : gAimAge;
    if (!(Key.on & kAim) || gAimAge > kTogether) {
        return;
    }
    // on his feet or drawing the gun; the fire key first is a blow of the fists, just begun: it gives way
    const bool draws = pl->r_no_0 == 0 && (pl->r_no_1 <= 5 || (pl->r_no_1 == 6 && pl->r_no_2 == 0));
    const bool fire = (Key.trg & kFire) != 0;
    if (!(draws && fire) && !(pl->r_no_0 == 4 && gAimAge == 0)) {
        return;
    }
    if (!ready(pl) || (pl->r_no_0 == 4 && !re4_fists_drop(pl, kTogether - 1))) {
        return;
    }
    float ahead = pl->ang.y, at[3];
    re4_free_cam_yaw(&ahead);
    const cEm* foe = (const cEm*) re4_lock_quick(pl, kReach, ahead, at);
    const f32 want = foe ? atan2f(at[0] - pl->pos.x, at[2] - pl->pos.z) : ahead;
    const f32 off = wrapPi(want - pl->ang.y);
    pl->interrupt();
    gPlaying = wayOf(off);
    gTurnLeft = wrapPi(off - kWays[gPlaying].turn);
    gCharges--;
    Key.trg &= ~(u64) kFire;
    if (fabsf(wrapPi(want - ahead)) > 1.0f) {
        re4_camera_recenter();  // the view to the one he shoots at beside or behind him
    }
    SetPlDamage(0, plQuick);
}

// (the runtime test) bits: what was answered wrong
extern "C" int re4probe_quick_shot(void)
{
    int bad = 0;
    bad |= wayOf(0.5f) != 0 || wayOf(-0.5f) != 0 ? 1 : 0;
    bad |= wayOf(1.4f) != 1 || wayOf(-1.4f) != 2 ? 2 : 0;
    bad |= wayOf(3.0f) != 3 || wayOf(-3.0f) != 3 ? 4 : 0;
    for (f32 a = -3.1f; a < 3.1f; a += 0.1f) {  // what is left beside the clip's own turn: at most 45 degrees
        bad |= fabsf(wrapPi(a - kWays[wayOf(a)].turn)) > 0.79f ? 8 : 0;
    }
    const int charges = gCharges, wait = gWait;
    gCharges = gWait = 0;
    for (int i = 0; i < kBack - 1; i++) recharge();
    bad |= gCharges != 0 ? 16 : 0;
    recharge();
    bad |= gCharges != 1 ? 32 : 0;
    for (int i = 0; i < 10 * kBack; i++) recharge();
    bad |= gCharges != kCharges ? 64 : 0;
    gCharges = charges;
    gWait = wait;
    return bad;
}
