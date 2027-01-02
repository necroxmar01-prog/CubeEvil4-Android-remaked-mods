// Resident Evil 6's quick shot (DevJunior, 28.12.2026: "¿podemos añadir la mecánica de disparo rápido del 6?"): the aim and the
// fire key pressed one right after the other with a handgun or a magnum. Leon throws himself round at the nearest enemy, also one beside or
// behind him, and fires one round without aiming; a villager hit within kStun reels, open to a kick. RE6 pays with stamina;
// here he has kCharges of them, one back every kBack frames; none left: he aims as ever.
//
// The clips are RE6's own (fists.dat qs_f, qs_l, qs_r, qs_b; port/tools/re6_moves_pack.py --quick): "hit" is the frame of the
// shot, on which the barrel points ahead, "cancel" the one from which he may do something else. The shot is the gun's own (round,
// flash, sound, damage).
//
// With a plain handgun he has one in each hand (DevJunior, the same day: "Leon tiene animación dinámica con esa modalidad usando una
// pistola en cada mano conforme dispara", "1 disparo con la derecha, luego la izquierda, y último derecha"): the aim and
// the fire key again go on with the left hand and once more with the right, each turning to the nearest one again (qt_f/l/r/b, qu_f;
// port/tools/re6_dual_quick.py). One shot for each time the two keys are pressed (01.01.2027, DevJunior: "hace una
// ráfaga rápida de 3 disparos en lugar de hacer uno por combo de botones", "aplanar de forma escalonada rápida el gatillo de apuntado
// y luego el de disparo"; for a day one press was all three): pressed during a shot the next follows it, within kChain after
// it the other hand still has its turn. Each shot is a charge and a round of the magazine. The second pistol is a figure of the same
// model; for the left hand's shot the two change places, so that flash, slide and sound are the weapon's own there too (patch
// 1063: re4_quick_mount). Magnums and handguns with a stock keep the one shot. On with "Fists and kicks" and a pack that has the clips. Compiled with the game's flags into libre4_main.
#include "types.h"
#include "global.h"
#include "em.h"
#include "joy.h"
#include "main.h"
#include "math_sub.h"
#include "motion.h"
#include "obj18.h"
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
const int kTogether = 6;          // frames from the aim key to the fire key (0.2 s: two triggers, one after the other)
const int kBefore = 2;            // ... the fire key a touch before the aim
const int kChain = 30;            // frames after a shot's clip in which the next one is the other hand's
const f32 kReach = 10000.0f;      // mm (RE6: 10 m)
const f32 kStun = 6000.0f;        // mm within which the one hit reels
// (31.12.2026, DevJunior: "pulir la mecánica de disparo rápido para que ... dispare con la derecha el primero, la izquierda el segundo y
// la tercera con la derecha") they come back sooner (2.5 s before)
const int kCharges = 3, kBack = 45;  // frames until the next one is back (1.5 s)
const f32 kPi = 3.1415927f;

struct Way {
    const char* clip;
    f32 turn;  // how far the clip turns him
    f32 aim;   // where its shot goes, against the way he faced at its start
    int hand;  // 10 the right one, 16 the left one
};
const f32 kDeg = kPi / 180.0f;
const Way kWays[9] = {{"qs_f", 0.0f, 0.0f, 10}, {"qs_l", kPi * 0.5f, kPi * 0.5f, 10}, {"qs_r", -kPi * 0.5f, -kPi * 0.5f, 10}, {"qs_b", kPi, kPi, 10},
                      {"qt_f", 0.0f, 0.0f, 16}, {"qt_l", kPi, 75.0f * kDeg, 16}, {"qt_r", -kPi * 0.5f, -105.0f * kDeg, 16}, {"qt_b", kPi, 165.0f * kDeg, 16},
                      {"qu_f", 0.0f, 0.0f, 10}};
const int kNext = 5;              // frames after a shot from which the next one begins

// The two keys pressed one after the other: one press of both is one shot, whatever is still held
struct Keys {
    int aim = 1000, fire = 1000;  // frames since each went down; 1000 long ago or used
    bool held = false;            // the aim key is down
    bool step(bool aimTrg, bool aimOn, bool fireTrg)
    {
        aim = aimTrg ? 0 : aim < 1000 ? aim + 1 : aim;
        fire = fireTrg ? 0 : fire < 1000 ? fire + 1 : fire;
        held = aimOn;
        return aimOn && aim <= kTogether && (fireTrg || (aimTrg && fire <= kBefore));
    }
    void used() { aim = fire = 1000; }
    // the aim key just went down: the fire key may follow, he does not go into the aim yet
    bool pending() const { return held && aim <= kTogether; }
};
Keys gKeys;
bool gAsked;                      // the next shot, while one plays
int gSince = 1000;                // frames since the last shot's clip
int gCharges = kCharges, gWait;
int gPlaying = -1;
bool gShot, gHooked;
unsigned gLast, gHit, gCancel;
f32 gTurnLeft;                    // what he still turns beside the clip's own turn
unsigned gSaid;
int gStep;                        // 0 the first shot, 1 the left hand's, 2 the right one's after it
bool gDual;                       // a pistol in each hand
// the second pistol
cObj* gTwin;
void* gTwinModel;
int gTwinHand, gTwinGone;         // the hand it lies in; frames out of sight until it goes
bool gGripped;                    // the left hand is closed round it
cCoord* gMount;                   // where the weapon hangs while the left hand has it
u8 gMountMem[sizeof(cCoord)] __attribute__((aligned(16)));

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

// How a pistol lies in the left hand against how it does in the right one: seen in a mirror and turned back, 180 degrees about
// the sights' line; its flank is 23 mm off the hand's middle
const Vec kLeftAt = {0.0f, -46.0f, 0.0f}, kLeftAng = {0.0f, 0.0f, kPi};

bool twinStands() { return gTwin && gTwin->isAlive() && gTwin->id == cObjMgr::ID_EVENT && gTwin->pModelInfo && (void*) gTwin->pModelInfo->model_addr == gTwinModel; }

void twinTo(cPlayer* pl, int hand)
{
    gTwinHand = hand;
    if (!twinStands()) {
        return;
    }
    static const Vec none = {0.0f, 0.0f, 0.0f};
    gTwin->pos = hand == 16 ? kLeftAt : none;
    gTwin->ang = hand == 16 ? kLeftAng : none;
    OyaSetObj18(gTwin, pl, hand);
}

// one of the same model as the weapon in his hand
void makeTwin(cPlayer* pl)
{
    cObjWep* gun = WEP_OBJ(pl);
    cModelInfo* first = gun->pModelInfo;
    if (twinStands()) {
        if (gTwinModel == (void*) first->model_addr) {
            gTwinGone = 0;
            gTwin->setTrans(1);
            twinTo(pl, 16);
            return;
        }
        ObjMgr.destroy(gTwin);
    }
    gTwin = 0;
    Vec at = kLeftAt, ang = kLeftAng;
    cObj* o = first && first->model_addr && first->tpl_addr ? SetObj18(first->model_addr, first->tpl_addr, &at, &ang, OBJ18_TYPE_WEPXX) : 0;
    if (!o || !o->pModelInfo) {
        re4_log("quick shot: no second pistol (no room)");
        gDual = false;
        return;
    }
    o->pModelInfo->be_flag = first->be_flag;
    o->atari.off();
    o->setNoClip(1);
    o->setNoSuspend(1);
    o->setTrans(1);
    if (gun->motReset[0]) {
        MotionSetCore(o, &o->Motion, gun->motReset[0], 0, 0, 4, 0);
    }
    gTwin = o;
    gTwinModel = (void*) o->pModelInfo->model_addr;
    gTwinGone = 0;
    twinTo(pl, 16);
}

void dropTwin(cPlayer* pl)
{
    if (twinStands()) {
        gTwin->setTrans(0);
        gTwinGone = 4;  // (a drawing list may still hold it)
    } else {
        gTwin = 0;
    }
    gTwinHand = 0;
    if (gGripped && pl) {
        pl->setLeftHand(0x63);
    }
    gGripped = false;
}

// The shot after `step`: right, left, right, left
int after(int step) { return step == 1 ? 2 : 1; }

// The clip of the shot `step` for a foe `off` his facing: the last one is only made ahead, beside or behind him the first's
int clipOf(int step, f32 off)
{
    const int way = wayOf(off);
    return step == 1 ? 4 + way : step == 2 && way == 0 ? 8 : way;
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
    gAsked = false;
    gSince = 0;
    pl->Motion.Seq_speed = 1.0f;
    dropTwin(pl);
    EndPlDamage();
}

void shoot(cPlayer* pl)
{
    cObjWep* gun = pl->Wep ? WEP_OBJ(pl) : 0;
    if (!gun || !gun->bulletNum()) {
        return;
    }
    const Way& way = kWays[gPlaying];
    f32 shotAt = LIMIT_ANGLE(pl->ang.y + way.aim - way.turn);
    float at[3];
    cEm* foe = (cEm*) re4_lock_quick(pl, kReach, shotAt, at);
    if (foe) {
        // the last degrees: he moved meanwhile
        f32 off = wrapPi(atan2f(at[0] - pl->pos.x, at[2] - pl->pos.z) - shotAt);
        if (fabsf(off) > 0.8f) {
            foe = 0;
        } else {
            pl->ang.y = LIMIT_ANGLE(pl->ang.y + off);
            shotAt = LIMIT_ANGLE(shotAt + off);
        }
    }
    pl->partsWorldCalc();
    const cParts* hand = pl->getPartsPtr(way.hand);
    Vec from = {way.hand == 10 ? 234.5f : -234.5f, -24.0f, 38.33f};  // the muzzle in the hand (pl_handgun.cpp wep02_r3_fire00)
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
        to.x = from.x + sinf(shotAt) * 50000.0f;
        to.y = from.y;
        to.z = from.z + cosf(shotAt) * 50000.0f;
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

// the clip for the shot `step` at the nearest one, seen from where he stands
void begin(cPlayer* pl, int step, f32 ahead)
{
    float at[3];
    const cEm* foe = (const cEm*) re4_lock_quick(pl, kReach, ahead, at);
    const f32 want = foe ? atan2f(at[0] - pl->pos.x, at[2] - pl->pos.z) : ahead;
    const f32 off = wrapPi(want - pl->ang.y);
    gStep = step;
    gPlaying = clipOf(step, off);
    gTurnLeft = wrapPi(off - kWays[gPlaying].aim);
    gCharges--;
    if (gDual) {
        twinTo(pl, kWays[gPlaying].hand == 16 ? 10 : 16);  // (the weapon itself where the shot falls)
    }
    float view = pl->ang.y;
    re4_free_cam_yaw(&view);
    if (fabsf(wrapPi(want - view)) > 1.0f) {
        re4_camera_recenter();  // the view to the one he shoots at beside or behind him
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
        MotionSetCore(pl, &pl->Motion, mot, 0, gStep ? 2 : 3, 1, 0);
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
    // the keys pressed again meanwhile: the next shot, with two pistols the other hand's and as soon as this one is out
    if (gAsked && (gCharges <= 0 || !WEP_OBJ(pl) || !WEP_OBJ(pl)->bulletNum())) {
        gAsked = false;
    }
    if (gAsked && gShot && frame >= (f32) (gDual ? gHit + kNext : gCancel)) {
        gAsked = false;
        float ahead = pl->ang.y;
        re4_free_cam_yaw(&ahead);  // where he looks by now
        begin(pl, gDual ? after(gStep) : 0, ahead);
        pl->r_no_2 = 0;
        return;
    }
    const f32 sx = (f32) Key.stickX / 56.0f, sy = (f32) Key.stickY / 56.0f;
    const bool wants = ((Key.on & kAim) && !gKeys.pending()) || (Key.trg & 0x40000F0Fu) || sx * sx + sy * sy > 0.25f;
    if (over || frame >= (f32) gLast - 1.0f || (frame >= (f32) gCancel && wants)) {
        end(pl);
    }
}

// Every frame of play: the charges; a shot cut short by a blow or an event is forgotten
void watch(unsigned)
{
    recharge();
    gSince += gPlaying < 0 && gSince < 1000 ? 1 : 0;
    if (gPlaying >= 0 && pPL && !(pPL->r_no_0 == 4 && Pl_func_tbl[4] == plQuick)) {
        gPlaying = -1;
        gAsked = false;
        gSince = 1000;
        pPL->Motion.Seq_speed = 1.0f;
        dropTwin(pPL);
    }
    if (gTwinGone > 0 && --gTwinGone == 0) {
        if (twinStands()) {
            ObjMgr.destroy(gTwin);
        }
        gTwin = 0;
    }
}

// The pistols he has two of: no magnum, none with a stock
bool pairs(int no, int type) { return no == 1 || no == 2 || no == 4 || ((no == 3 || no == 0x11) && type == 0); }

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
    if (!gKeys.step((Key.trg & kAim) != 0, (Key.on & kAim) != 0, (Key.trg & kFire) != 0)) {
        return;
    }
    if (gPlaying >= 0) {  // during a shot: one more after it
        gKeys.used();
        gAsked = true;
        Key.trg &= ~(u64) kFire;
        return;
    }
    // on his feet, drawing the gun, aiming since a moment or lowering it from the last aim; the fire key first is a blow of the
    // fists, just begun: it gives way
    const bool stands = pl->r_no_0 == 0 && (pl->r_no_1 <= 5 || (pl->r_no_1 == 6 && (pl->r_no_2 <= 1 || pl->r_no_2 == 3)));
    if (!stands && pl->r_no_0 != 4) {
        return;
    }
    if (!ready(pl) || (pl->r_no_0 == 4 && !re4_fists_drop(pl, kBefore + 1))) {
        return;
    }
    gKeys.used();
    float ahead = pl->ang.y;
    re4_free_cam_yaw(&ahead);
    pl->interrupt();
    unsigned a, b, c;
    gDual = pairs(pG->weapon_no, pG->weapon_type) && re4_fists_clip(kWays[8].clip, &a, &b, &c);  // (a pack from before has one shot)
    if (gDual) {
        makeTwin(pl);
    }
    if (gDual) {
        pl->setLeftHand(3);  // closed round a grip
        gGripped = true;
    }
    begin(pl, gDual && gSince <= kChain ? after(gStep) : 0, ahead);
    Key.trg &= ~(u64) kFire;
    SetPlDamage(0, plQuick);
}

// runtime/hud_ring.cpp: what of it the life ring shows; 0 nothing (the weapon in his hand or the pack has no quick shot).
// `charges` with the part of the next one that is back; `step` -1, else the shot of the burst that plays; `dual` 1 two pistols
extern "C" int re4_quick_state(float* charges, int* step, int* dual)
{
    unsigned a, b, c;
    if (!pG || !pPL || !re4_fists_on() || re4_move_holds() != 2 || !re4_fists_clip(kWays[0].clip, &a, &b, &c)) {
        return 0;
    }
    *charges = (f32) gCharges + (gCharges < kCharges ? (f32) gWait / (f32) kBack : 0.0f);
    *step = gPlaying >= 0 ? gStep : -1;
    *dual = gPlaying >= 0 && gDual ? 1 : 0;
    return 1;
}

// Patch 1063 (objWep.cpp cObjWep::move, before its routine): the weapon hangs on the left hand while that one shoots, his parts as
// they stand this frame
extern "C" void re4_quick_mount(void* weapon)
{
    cObjWep* gun = (cObjWep*) weapon;
    const bool left = gPlaying >= 0 && gDual && kWays[gPlaying].hand == 16 && pPL && pPL->Wep && WEP_OBJ(pPL) == gun;
    if (!gun->pList || (!left && (!gMount || gun->pList->pParent != gMount))) {
        return;
    }
    if (!gMount) {
        gMount = new (gMountMem) cCoord;
    }
    if (left) {
        Mtx turn;
        PSMTXRotRad(turn, 'z', kLeftAng.z);
        turn[0][3] = kLeftAt.x, turn[1][3] = kLeftAt.y, turn[2][3] = kLeftAt.z;
        const cParts* hand = pPL->getPartsPtr(16);
        PSMTXConcat(((cParts*) hand)->mat, turn, gMount->mat);
        gMount->r_scale = ((cParts*) hand)->r_scale;
        gMount->world.x = gMount->mat[0][3], gMount->world.y = gMount->mat[1][3], gMount->world.z = gMount->mat[2][3];
        gun->pList->pParent = gMount;
    } else if (pPL) {
        gun->pList->pParent = pPL->getPartsPtr(10);
    }
    gun->partsWorldCalc();  // (the flash comes out where it is now)
}

// (the runtime test) bits: what was answered wrong
extern "C" int re4probe_quick_shot(void)
{
    int bad = 0;
    bad |= wayOf(0.5f) != 0 || wayOf(-0.5f) != 0 ? 1 : 0;
    bad |= wayOf(1.4f) != 1 || wayOf(-1.4f) != 2 ? 2 : 0;
    bad |= wayOf(3.0f) != 3 || wayOf(-3.0f) != 3 ? 4 : 0;
    for (f32 a = -3.1f; a < 3.1f; a += 0.1f) {  // what is left beside the clip's own turn: at most 45 degrees (the left hand's 60)
        bad |= fabsf(wrapPi(a - kWays[wayOf(a)].aim)) > 0.79f || fabsf(wrapPi(a - kWays[clipOf(1, a)].aim)) > 1.05f ||
               fabsf(wrapPi(a - kWays[clipOf(2, a)].aim)) > 0.79f ? 8 : 0;
    }
    // right, left, right; and the pistols he has two of
    bad |= kWays[clipOf(0, 0.0f)].hand != 10 || kWays[clipOf(1, 0.0f)].hand != 16 || kWays[clipOf(2, 0.0f)].hand != 10 || clipOf(2, 0.0f) != 8 ? 128 : 0;
    bad |= !pairs(2, 1) || pairs(5, 0) || pairs(3, 2) || !pairs(3, 0) || pairs(0xF, 0) ? 256 : 0;
    // one shot for each press of the two keys: aim and fire 5 frames later; the fire key again, the aim held: none; both again:
    // the next; 8 frames apart: none; the fire key a frame before: one
    Keys k;
    const struct { int at; bool aim, on, fire, shot; } press[] = {{0, 1, 1, 0, 0}, {5, 0, 1, 1, 1}, {9, 0, 1, 1, 0}, {12, 0, 0, 0, 0}, {14, 1, 1, 0, 0},
                                                                  {15, 0, 1, 1, 1}, {18, 0, 0, 0, 0}, {20, 1, 1, 0, 0}, {28, 0, 1, 1, 0},
                                                                  {32, 0, 0, 0, 0}, {40, 0, 0, 1, 0}, {41, 1, 1, 0, 1}};
    bool on = false;
    for (int f = 0, i = 0; f < 45; f++) {
        const bool now = i < 12 && press[i].at == f;
        on = now ? press[i].on : on;
        const bool shot = k.step(now && press[i].aim, on, now && press[i].fire);
        bad |= shot != (now && press[i].shot) ? 512 : 0;
        if (shot) k.used();
        i += now ? 1 : 0;
    }
    bad |= after(0) != 1 || after(1) != 2 || after(2) != 1 ? 1024 : 0;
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
