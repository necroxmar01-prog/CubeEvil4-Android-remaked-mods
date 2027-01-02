// The player's lock-on target for the app's "Auto aim" (patch 0918, pl_wep.cpp SearchLockEm; wish of DevJunior,
// 12.11.2026: "with an enemy near it sometimes prefers the ones lying on the ground to the standing ones, sometimes
// goes for the traps first, and it does not reach far"). Compiled with the game's flags into libre4_main.
//
// The game's searchLockEm scores the squared distance with steps for "beyond 4 m", "outside the 50-degree cone",
// "beyond 15 m", up to 10 m, over every lockable character: a bear trap close by beats a Ganado 5 m ahead, and a
// Ganado on the ground beats one standing a little further. Here, over the same characters and the game's own
// checks (lockEmCk: alive, lockable, active, its lock point not behind a wall):
//   - only enemies: no village dog (0x21), crow (0x23), cow (0x26), fish (0x27), chicken (0x28), trap (0x2A), nor
//     anything from 0x3B on (the truck, the armour, the helicopter, doors, boxes, barrels, mines ... cEmMgr::idName);
//   - up to kRange (25 m);
//   - the score: the distance times (1 + kTurn x the turn from Leon's facing, radians), behind him (beyond 100
//     degrees) only when nothing is in front;
//   - lying (its lock point under kDown above its feet: a Ganado knocked down) only when no standing one is in reach.
// (27.12.2026) and only where the aim's snap may go (reachable()): near him all around, further away before him.
// The one locked now (lockNext's `now`) is skipped and taken again when nothing else qualifies, as the game does.
//
// The steering (27.12.2026, patch 1057, wish of DevJunior: "necesito el sistema de auto apuntado del remake, el que
// tenemos tarda mucho en adquirir blancos y rebota", "es muy dificil apuntar para los de tactil incluso"): the remake's
// "Snap and Follow", lock_aim.h. The game's PlWepAutoTrack measured the turn from the gun hand, which the turn itself
// moves: 1.5 m away it went past the target and came back, at 90 cm it swung without end, and the aim's start turned
// him a second time over the same four frames; the laser's height, another way of measuring in each of the weapon's
// states, moved on every shot; and a stick or a finger already moving when the gun came up ended the lock in its first
// frame. Now re4_lock_move does all of it for the app's "Auto aim": the snap (a third of a second at most, a stick or
// a finger does not end it), the target followed until the player aims himself, then his aim slower on a body
// (re4_lock_drag) and held to it.
#include "types.h"
#include "global.h"
#include "em.h"
#include "player.h"
#include "math_sub.h"
#include "pl_wep.h"
#include "main.h"
#include "joy.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "lock_aim.h"

extern cPlayer* pPL;
extern "C" void re4_log(const char* fmt, ...);
extern "C" int re4_lie_active(void);  // runtime/lying.cpp
int lockEmCk(cEm* pEm, Vec* pPos);  // game/pl_wep.cpp

namespace {

const f32 kRange = 25000.0f;  // 25 m
const f32 kTurn = 2.5f;       // (27.12.2026; 1.5 before: one near him to the side beat the one aimed at)
const f32 kBehind = 1.75f;    // 100 degrees
const f32 kDown = 700.0f;     // 70 cm
const int kFrames = 20;
const f32 kPiF = 3.14159265f;
const f32 kRad = kPiF / 180.0f;
const f32 kFriend = 400.0f;   // mm beside the quick shot's line
const f32 kLook = 35.0f * kRad;  // the quick shot: whoever he looks at, up to here off the view, counts as far as he is ...
const f32 kBack = 1.6f;       // ... one right behind him this much further
const int kUnseen = 10;       // frames behind a wall until the target is let go

lockaim::Steer gSteer;
lockaim::Line gLines[64];     // the lasers as measured, by weapon
u32 gTick;                    // Frame_cnt of the last step
cEm* gTarget;                 // the one the aim is on or beside
int gUnseen;
f32 gDrag = 1.0f, gDragUp = 1.0f;
bool gMoved;                  // the gyroscope, a finger or the mouse turned the aim since the last step
f32 gHand;                    // how far they pushed against the target followed

bool enemy(int id)
{
    switch (id) {
    case 0x21:  // the village dog (runs from Leon)
    case 0x23:  // crow
    case 0x26:  // cow
    case 0x27:  // fish
    case 0x28:  // chicken
    case 0x2A:  // bear trap, trip-wire bomb
        return false;
    default:
        return id > 0xF && id < 0x3B;
    }
}

bool friendly(int id) { return id > 0 && id < 0xE; }

void lockPoint(cEm* em, Vec* v)
{
    PSMTXMultVec(em->getPartsPtr(em->lockParts & 7)->mat, &em->lockOfs, v);
}

// whether the aim's start may turn to a point `d` away, `a` off his facing (after a dodge the near one may be at his
// back; one far off beside the view is not what he means)
bool reachable(f32 d, f32 a)
{
    // (28.12.2026: "se mueve mucho al presionar el boton de mira"; 4 m all around, 60 and 35 degrees before)
    return d < 3000.0f || a < (d < 7000.0f ? 45.0f : d < 14000.0f ? 28.0f : 18.0f) * kRad;
}

// the enemy nearest to where he aims now, for his own aim: beside its body by a few degrees at most, seen
cEm* beside(const lockaim::Line& line, lockaim::In in, Vec* eye)
{
    cEm* best = 0;
    f32 least = 6.0f * kRad;
    for (u32 i = 0; i < EmMgr.getArrayNum(); i++) {
        cEm* em = EmMgr.fastAt(i);
        if (!em || !enemy(em->id) || !(em->be_flag & 0x20) || !em->isAlive() || !em->getPartsPtr(em->lockParts & 7)) {
            continue;
        }
        Vec v;
        lockPoint(em, &v);
        if (GetDistance(eye, &v) > kRange * kRange) {
            continue;
        }
        in.tx = v.x;
        in.ty = v.y;
        in.tz = v.z;
        f32 y, p;
        if (!gSteer.beside(line, in, &y, &p)) {
            continue;
        }
        const f32 away = sqrtf(y * y + p * p);
        if (away < least && lockEmCk(em, eye) != 0) {
            best = em;
            least = away;
        }
    }
    return best;
}

}  // namespace

extern "C" {

// For the runtime test: the score of one character from `pos` (negative: not a target).
float re4_lock_score(void* character, void* at, int checkWalls)
{
    Vec* pos = (Vec*) at;
    cEm* em = (cEm*) character;
    if (!em || !pPL || !enemy(em->id)) {
        return -1.0f;
    }
    if (checkWalls && lockEmCk(em, pos) == 0) {
        return -1.0f;
    }
    Vec v;
    PSMTXMultVec(em->getPartsPtr(em->lockParts)->mat, &em->lockOfs, &v);
    const f32 d = sqrtf(GetDistance(pos, &v));
    if (d > kRange) {
        return -1.0f;
    }
    const f32 a = fabsf(GetXZAngleLocal(pos, &v, pPL->ang.y));
    f32 score = d * (1.0f + kTurn * a);
    if (a > kBehind) {
        score += 1.0e7f;  // behind him: only when nothing is in front
    }
    if (v.y - em->pos.y < kDown) {
        score += 1.0e6f;  // lying: only when no standing one is in reach
    }
    return score;
}

// 1: this is one of his own (Ashley, Luis, Ada and the others the game leads beside him: the ids before the vehicles) and stands in
// the line from `from` to `to`, within kFriend of it
int re4_lock_in_line(void* character, void* from, void* to)
{
    const cEm* em = (const cEm*) character;
    const Vec* a = (const Vec*) from;
    const Vec* b = (const Vec*) to;
    const f32 dx = b->x - a->x, dz = b->z - a->z;
    const f32 len = dx * dx + dz * dz;
    if (!em || !friendly(em->id) || len < 1.0f) {
        return 0;
    }
    const f32 x = em->pos.x - a->x, z = em->pos.z - a->z;
    const f32 t = (x * dx + z * dz) / len;
    const f32 off = x * dz - z * dx;
    return t > 0.0f && t < 1.0f && off * off / len < kFriend * kFriend ? 1 : 0;
}

static bool friendInLine(const cPlayer* pl, Vec* from, Vec* to)
{
    for (u32 i = 0; i < EmMgr.getArrayNum(); i++) {
        cEm* em = EmMgr.fastAt(i);
        if (em && em != (const cEm*) pl && em->isAlive() && re4_lock_in_line(em, from, to)) {
            return true;
        }
    }
    return false;
}

// How far one `d` away counts for the quick shot, `off` (radians) the view
float re4_lock_quick_score(float d, float off, int lying)
{
    const f32 past = off > kLook ? (off - kLook) / (kPiF - kLook) : 0.0f;
    return d * (1.0f + (kBack - 1.0f) * past) * (lying ? 2.0f : 1.0f);
}

// runtime/quick_shot.cpp: the nearest enemy in sight within `reach` of Leon, all round; `ahead` (a yaw) is where he
// looks: with two about as near it is the one there (DevJunior, 01.01.2027: "incluso la dirección en la que mire"), one lying
// counts as twice as far. Its aim point in `at`; 0 none. Never Ashley, Luis or Ada (enemy()), nor an enemy
// with one of them in the line of the shot (DevJunior, 01.01.2027: "toman al objetivo más cercano, no aplica aliados como Luis, Ada o
// ashley")
void* re4_lock_quick(void* player, float reach, float ahead, float* at)
{
    cPlayer* pl = (cPlayer*) player;
    Vec eye = pl->getPartsPtr(3)->world;
    cEm* best = 0;
    f32 least = 0.0f;
    for (u32 i = 0; i < EmMgr.getArrayNum(); i++) {
        cEm* em = EmMgr.fastAt(i);
        if (!em || !enemy(em->id) || !(em->be_flag & 0x20) || !em->isAlive() || em->hp <= 0 || !em->getPartsPtr(em->lockParts & 7)) {
            continue;
        }
        Vec v;
        lockPoint(em, &v);
        const f32 d = sqrtf(GetDistance(&eye, &v));
        if (d > reach || lockEmCk(em, &eye) == 0 || friendInLine(pl, &eye, &v)) {
            continue;
        }
        const f32 score = re4_lock_quick_score(d, fabsf(GetXZAngleLocal(&pl->pos, &v, ahead)), v.y - em->pos.y < kDown ? 1 : 0);
        if (!best || score < least) {
            best = em;
            least = score;
            at[0] = v.x;
            at[1] = v.y;
            at[2] = v.z;
        }
    }
    return best;
}

// Patch 0918 (SearchLockEm with the lock-on on): the best target from `pos`, 0 none.
void* re4_lock_search(void* at, void* now)
{
    Vec* pos = (Vec*) at;
    cEm* best = 0;
    f32 bestScore = 0.0f;
    for (u32 i = 0; i < EmMgr.getArrayNum(); i++) {
        cEm* em = EmMgr.fastAt(i);
        if (em == (cEm*) now) {
            continue;
        }
        const f32 s = re4_lock_score(em, pos, 1);
        if (s < 0.0f || (best && s >= bestScore)) {
            continue;
        }
        Vec v;
        lockPoint(em, &v);
        if (reachable(sqrtf(GetDistance(pos, &v)), fabsf(GetXZAngleLocal(pos, &v, pPL->ang.y)))) {
            best = em;
            bestScore = s;
        }
    }
    if (!best && now && re4_lock_score(now, pos, 1) >= 0.0f) {
        best = (cEm*) now;
    }
    return best;
}

// Patch 0918 (lockInit, lockNext): the lock's frames.
int re4_lock_frames(int game)
{
    return game > kFrames ? game : kFrames;
}

// Patch 0932 (pl_wep.cpp PlSetLockPitch, the auto aim's start, patch 0174): the point the start pitch is measured
// from, Leon's chest (his lock part, as a Ganado's is its own) instead of his gun hand: at the aim's start the hand
// still hangs at his hip, and 1.5 m away a Ganado's chest lay 13 degrees up from there (DevJunior, 19.11.2026: "the
// reticle at times goes above the enemies").
void* re4_lock_aim_origin(void* player)
{
    cPlayer* pl = (cPlayer*) player;
    return &pl->getPartsPtr(pl->lockParts)->world;
}

// Patch 0932 (PlWepAutoTrack): whether the lock target can still be followed: alive and with its lock part (device
// crash of DevJunior, 05.12.2026: with the shotgun right after a cutscene the target's lock part was NULL, its matrix
// read at 0x20). Else the lock ends.
int re4_lock_alive(void* player)
{
    cPlayer* pl = (cPlayer*) player;
    cEm* em = pl ? pl->m_pEm : 0;
    if (!em) {
        return 0;
    }
    if (em->isAlive() && em->getPartsPtr(em->lockParts & 7) != 0) {
        return 1;
    }
    static int told = 0;
    if (told < 3) {
        told++;
        re4_log("aim: the lock target (id 0x%x) is gone or without its lock part: the lock ends", (unsigned) em->id);
    }
    pl->m_pEm = 0;
    return 0;
}

// Patch 1057 (pl_wep.cpp cPlWep::lockMove, every frame of a gun's or a grenade's routine, with the auto aim on): the
// whole of the aim's help. m_LockTime: the full count from lockInit / lockNext starts a snap; 1 while the target is
// followed (the stick or runtime/gyro.cpp set it 0: the player aims).
void re4_lock_move(void* player)
{
    cPlayer* pl = (cPlayer*) player;
    if (!pl || pl != pPL || !pl->Wep || !pG) {
        return;
    }
    cPlWep* wep = pl->Wep;
    const u32 tick = pG->Frame_cnt;
    const int no = pG->weapon_no & 63;
    lockaim::Line& line = gLines[no];
    const bool lying = re4_lie_active() != 0;
    lockaim::In in;
    memset(&in, 0, sizeof(in));
    const Vec chest = pl->getPartsPtr(pl->lockParts)->world;
    in.chest = chest.y - pl->pos.y;
    const bool snap = wep->m_LockTime >= kFrames && pl->m_pEm;
    if (snap || tick - gTick > 1) {
        gSteer.start(snap, in.chest);
        gTarget = snap ? pl->m_pEm : 0;
        gUnseen = 0;
        gHand = 0.0f;
        gMoved = false;
    }
    gTick = tick;
    gDrag = gDragUp = 1.0f;
    if (lying) {
        gSteer.startChest = in.chest;
    }
    const bool stick = (Joy[0].on & 0xF0000) != 0;
    in.moved = (stick || gMoved) && gSteer.phase != lockaim::kSnap;
    gMoved = false;
    const bool gun = no != 9 && no != 10 && no != 0x10 && pl->r_no_1 == 6;
    if (pl->r_no_0 != 0 || pl->r_no_2 > 2 || (gSteer.phase != lockaim::kSnap && StaFlagChk(pG, STA_SCOPE_CAMERA))) {
        wep->m_LockTime = 0;  // reloading, the gun going down, the scope up: his alone
        gSteer.phase = lockaim::kOwn;
        gSteer.haveBear = gSteer.holds = false;
        gSteer.rest = 0;
        return;
    }
    if (gSteer.phase == lockaim::kFollow && (in.moved || wep->m_LockTime == 0)) {
        gSteer.phase = lockaim::kOwn;
    }
    in.px = pl->pos.x;
    in.py = pl->pos.y;
    in.pz = pl->pos.z;
    in.yaw = pl->ang.y + wep->m_CenterY;
    in.pitch = (f32) m3r * (kPiF / 4.0f);
    in.gun = gun;
    // the laser: the gun set, not firing (its kick), not lying (another pose)
    if (gun && !lying && wep->m_pWep && pl->r_no_2 == 1 && pl->r_no_3 != 0) {
        Vec from, to;
        wep->m_pWep->getMarkerPos(&from, &to);
        in.laser = true;
        in.lx = from.x;
        in.ly = from.y;
        in.lz = from.z;
        in.dx = to.x - from.x;
        in.dy = to.y - from.y;
        in.dz = to.z - from.z;
    }
    Vec eye = pl->getPartsPtr(3)->world;
    if (gSteer.phase == lockaim::kOwn) {
        cEm* now = gun ? beside(line, in, &eye) : 0;
        if (now != gTarget) {
            gSteer.haveBear = gSteer.holds = false;
        }
        gTarget = now;
    } else {
        // the snap's target: dead, long behind a wall or down on the ground (the view would dive after it): let go
        bool keep = pl->m_pEm == gTarget && re4_lock_alive(pl);
        if (keep) {
            gUnseen = lockEmCk(gTarget, &eye) ? 0 : gUnseen + 1;
            Vec v;
            lockPoint(gTarget, &v);
            keep = gUnseen < kUnseen && (gSteer.phase == lockaim::kSnap || v.y - gTarget->pos.y >= kDown);
        }
        if (!keep) {
            gTarget = 0;
        }
    }
    if (gTarget) {
        Vec v;
        lockPoint(gTarget, &v);
        const f32 high = v.y - gTarget->pos.y;
        in.target = true;
        in.tx = v.x;
        in.ty = v.y;
        in.tz = v.z;
        in.above = high > kDown ? 450.0f : 150.0f;
        // the Ganados', Zealots' and soldiers' head joint (health_bars.cpp anchorOf), its middle a little over it; not
        // with the head blown off or hanging down
        cParts* head = gTarget->id >= 0x10 && gTarget->id <= 0x20 ? gTarget->getPartsPtr(4) : 0;
        if (head && head->world.y + 90.0f > v.y + 150.0f && head->world.y < v.y + 900.0f) {
            in.head = true;
            in.hx = head->world.x;
            in.hy = head->world.y + 90.0f;
            in.hz = head->world.z;
            in.above = in.hy - v.y + 150.0f;
        }
        in.below = high > 600.0f ? 500.0f : high > 100.0f ? high - 100.0f : 50.0f;
    }
    const lockaim::Phase was = gSteer.phase;
    const int frames = gSteer.frames;
    const lockaim::Out o = gSteer.step(line, in);
    if (was == lockaim::kSnap) {
        wep->m_CamAdjY = 0.0f;  // the aim's start would turn him to the camera at the same time
    }
    pl->ang.y += o.yaw;
    pl->ang.y = LIMIT_ANGLE(pl->ang.y);
    if (o.pitch != 0.0f) {
        m3r += o.pitch * (4.0f / kPiF);
        m3r.limit(-1.0f, 1.0f);
        wep->pitch = (f32) m3r * (kPiF / 2.0f);  // the sway's centre goes along
    }
    gDrag = gSteer.drag(line, in);
    gDragUp = gSteer.dragUp(line, in);
    wep->m_LockTime = gSteer.phase == lockaim::kOwn ? 0 : 1;
    static int told = 0;
    if (was == lockaim::kSnap && gSteer.phase != lockaim::kSnap && told < 12) {
        told++;
        re4_log("aim: snap on id 0x%x in %d frames, the last step %.1f / %.1f deg (weapon 0x%02x, its laser measured %d "
                "times: %.0f beside, %.1f / %.1f deg off)", pl->m_pEm ? (unsigned) pl->m_pEm->id : 0u, frames + 1,
                (double) (o.yaw / kRad), (double) (o.pitch / kRad), (unsigned) no, line.seen, (double) line.side,
                (double) (line.yawOff / kRad), (double) (line.pitchOff / kRad));
    }
}

// A finger's or the mouse's turn: slower while the aim lies on an enemy; up: its part up and down.
float re4_lock_drag(int up)
{
    return pG && pG->Frame_cnt - gTick <= 1 ? (up ? gDragUp : gDrag) : 1.0f;
}

// Patch 0151's aim speed, one factor for the stick's both ways: by the way it is pushed more.
float re4_lock_drag_stick(void)
{
    return re4_lock_drag(abs(Joy[0].stickY) > abs(Joy[0].stickX));
}

// runtime/gyro.cpp: the gyroscope, a finger or the mouse is about to turn the aim. 1: not now (the snap runs, or a
// finger's unrest on the target followed).
int re4_lock_hand(float yaw, float pitch)
{
    if (!pPL || !pPL->Wep || !pPL->Wep->m_LockTime || !pG || pG->Frame_cnt - gTick > 1) {
        gMoved = true;
        return 0;
    }
    if (gSteer.phase == lockaim::kSnap || pPL->Wep->m_LockTime >= kFrames) {
        return 1;
    }
    const f32 kPush = 0.4f * kRad;
    gHand = gHand * 0.8f + sqrtf(yaw * yaw + pitch * pitch);
    if (gHand < kPush) {
        return 1;
    }
    gHand = 0.0f;
    gMoved = true;
    return 0;
}

}  // extern "C"

// Patch 0993 (cam_ctrl.cpp CameraControl::getCameraDirection): the aim's start (every gun's ready step 0 keeps it in
// cPlWep::m_CamAdjY, and the next four frames turn Leon by it) turns him toward the camera's look. With the auto aim
// and a lock taken just before it does not: the snap (re4_lock_move) turns him to the target (DevJunior, 20.12.2026:
// "cuando hace la voltereta y apunto no apunta al enemigo cercano en automatico"; until 27.12.2026 both turned him).
float re4_lock_aim_turn(float camera)
{
    cPlayer* pl = pPL;
    if (!pSys || !CfgFlagChk(pSys, CFG_LOCK_ON) || !pl || !pl->Wep || pl->Wep->m_LockTime < kFrames
        || !re4_lock_alive(pl)) {
        return camera;
    }
    return 0.0f;
}
