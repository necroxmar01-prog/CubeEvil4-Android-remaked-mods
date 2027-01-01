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
//
// A perfect dodge (DevJunior, 03.12.2026: "si logra esquivar de una forma perfecta deben hacer un pequeño blur para
// darle feeling al usuario"): an enemy's blow whose sphere reaches him (EmAtkHitCk2, patch 0968, kReach beyond its
// radius) while the dodge keeps him unhurt: once a dodge, the picture blurs round him for the pack's camera.cfg
// dodge_blur game frames (runtime/dof.cpp marks it for the renderer; runtime/follow_cam.cpp reads the tuning). The
// camera follows a dodge faster too (runtime/follow_cam.cpp, dodge_follow).
//
// The light steps (DevJunior, 03.12.2026, the remake's video: "da volteretas en lugar de hacer el paso ligero que se ve
// en el video"): the pack's camera.cfg [move] dodge_style 0 (the default; CubeEvil4 Studio's Camera & movement page)
// makes the remake's short steps (move.dat 0xF8..0xFB) the dodge: aiming, the way the stick points against his aim;
// else against his facing (he keeps it); at rest a step back. The roll stays for running and sprinting (roll_running,
// on by default) and out of a hit's reaction; dodge_style 1 gives the rolls of before everywhere. The left stick while
// aiming is read where the app sends it then: the game's main stick, the C stick ("alternate controls": the left stick
// goes there while aiming) or "Move and aim"'s own (before: the stick seemed at rest there, every dodge went back).
// All dodges play at kPace times the pack's [move] dodge share (default 100 %).
//
// The app's dodge key (DevJunior's choice, 03.12.2026: B tapped in the remake's layout, held the crouch;
// re4_dodge_press): a dodge at once, as the run key while aiming, wherever he may dodge. Running or jogging it wants the key
// twice within kTapFrames (DevJunior, 31.12.2026: "cuando corre puede dar el esquive con solo una presión del botón B, era con 2").
//
// The dives (DevJunior, 22.12.2026: "lanzarse en 4 direcciones (esto para darle más movilidad al sistema de lanzarse
// actual)"; "levantarse, también en movimiento (serviría para levantarse rápido después de lanzarse)"), RE6's, from the
// pack's fists.dat by name (port/tools/re6_moves_pack.py): in place of the roll out of the run, and out of a light step
// by the key once more before the step's cancel frame (so twice while aiming), the way the stick points against his
// facing, which he keeps. He lands on the floor; from the clip's cancel frame on the stick gets him up on the move
// (five clips by the way it points, the rest of the angle turned over the clip) straight into the walk or the run, any
// key or kLieFrames later he gets up on the spot. None in the pack: the roll as before.
//
// Aiming from the floor (DevJunior, 23.12.2026: "el sistema de apuntado y movimiento cuando este hace las volteretas de re6"):
// with the aim key held as he lands he stays on his back and aims, shoots, reloads and pushes himself along with the stick
// (runtime/lying.cpp); the key with the stick to a side or back rolls him over the floor (fists.dat gr_l / gr_r / gr_b);
// the aim let go he gets up as after any dive.
//
// The slips (DevJunior, 23.12.2026, a video: "puedes basarte por aquí en la mecánica de esquive y sus animaciones"): with a foe on his
// feet close before him the same key slips his blow instead of a step or a roll: standing, aiming or the stick sideways, down low
// to the side away from him (or the stick's), and up again facing him; on the move or the stick ahead, bent low past him on his free
// side, and on the way he went. The pack's fists.dat ev_l / ev_r / ev_fl / ev_fr (port/tools/evade_moves.py), the long gun's own.
// A wall on that side: the other one; both, or the stick back: as before. The key again on the way: the dive, as out of a step.
//
// The backflip (DevJunior, 23.12.2026, video 130471: "estaría bueno que al esquivar ese tajo leon de un backflip corto o deje que el
// usuario esquivé hacia atrás por qué aún lo atraviesa"): the remake's own (move.dat 0xF2) from its crouch to its landing, 1.8 m. With
// the stick pulled away from a foe close by, always, also when he has begun to turn that way already; with the stick at rest
// when the foe's blow comes level or he stands too near for the slip. No room behind him: the slip or the step as before. A slip
// beside a foe keeps kApart from him, so that neither goes through the other.
//
// The bullet time (DevJunior, 03.12.2026: "si logro esquivar perfectamente un golpe cuando estoy apuntando y hago el
// esquive se active tiempo bala y me permita regresar con un ataque patada melee"): a perfect dodge of a dodge begun
// while aiming slows the game for the pack's camera.cfg [move] bullet_time game frames (0: never) with the game's own
// slow mode (STA_SLOW, game.cpp gameMainLoop: the enemies, objects and effects move only every n-th frame, its filter
// 08 on the picture; patch 0970 sets n from bullet_slow, and Leon's pace kBulletPace). Meanwhile the knife key throws
// the counter kick (runtime/fists.cpp re4_fists_counter: fists.cfg's [counter], any pack's fists.dat) at the nearest
// foe, out of the dodge or the aim; the bullet time then ends kBulletAfterHit frames after the kick lands. An event,
// a sub screen, a hit or a grab end it at once.
//
// (DevJunior, 03.12.2026 21:57: "el tiempo bala se active cuando esquivas y puedas responder rápido un ataque Melee como
// si lo hubieras aturdido"; 22:52: "que al esquivar como tal no se aturdan los zombies sino que se habilita la opción de
// Melee y que acerque al Leon para realizar dicha acción si está cerca") any perfect dodge starts the bullet time, and
// over the Ganado whose blow went through (the nearest to it, kTargetReach) the game's melee prompt shows (the kick's,
// ACT_KICK) while Leon stands within kMeleeReach of him, without stunning him. The action button (also during the
// dodge) draws Leon to kMeleeGap in front of him over kPullFrames and gives the game's own action of that prompt
// (em10KickAction, patch 0971: the kick, or patch 0904's melee moves, the neck break, the axe). Leon's melee leaves
// kBulletAfterMelee frames of bullet time.
#include "types.h"
#include "global.h"
#include "main.h"
#include "joy.h"
#include "player.h"
#include "pl_sub.h"
#include "pl_wep.h"
#include "motion.h"
#include "item.h"
#include "em.h"
#include "em10.h"
#include "game.h"
#include "act_btn.h"
#include "obj18.h"
#include "atari.h"

#include <math.h>
#include <string.h>

#include <atomic>

extern GLOBAL_WK* pG;
extern cPlayer* pPL;

extern "C" void re4_achv_mod(int what, const void* em);  // runtime/achievements.cpp
extern "C" void re4_log(const char* fmt, ...);
extern "C" void re4_pad_press(unsigned bit);  // runtime/pad.cpp
extern "C" void* re4_move_dodge(int k, unsigned* last, unsigned* cancel, unsigned* safe);  // runtime/locomotion.cpp
extern "C" int re4_free_cam_yaw(float* yaw);  // runtime/free_move.cpp: the free camera's yaw, 0 when it has none
extern "C" int re4_fists_yield(int end);      // runtime/fists.cpp: a blow past its cancel frame (ends for the dodge)
extern "C" float re4_follow_cam_dodge_blur(void);  // runtime/follow_cam.cpp: the perfect dodge's blur, game frames
extern "C" void re4_melee_finish_next(void);   // runtime/melee.cpp: the next stunned prompt plays a finisher
extern "C" void re4_move_carry(int frames);        // runtime/locomotion.cpp: no start / stop clip for a few frames
extern "C" float re4_move_tune(int i);  // runtime/follow_cam.cpp: camera.cfg [move] (4 the dodges' pace, 6 style, 7 rolls)
extern "C" void re4_move_aim_stick(float* x, float* y);  // runtime/move_aim.cpp: "Move and aim"'s left stick
void objMove(cObj* pObj);  // src/game/obj.cpp
extern "C" float re4_bullet_share(void);  // below
extern "C" int re4_net_together(void);     // runtime/netplay.cpp
extern "C" void re4_net_stagger(const Vec* at, f32 radius);
extern "C" void* re4_fists_clip(const char* name, unsigned* last, unsigned* safe, unsigned* cancel);  // runtime/fists.cpp
extern "C" int re4_move_gait(void);         // runtime/locomotion.cpp: 3 the sprint's key held, 2 the jog, 1 the walk, -1 none
extern "C" int re4_fists_long_gun(void);  // runtime/locomotion.cpp
extern "C" int re4_ganado_level_strike(const void* em);  // runtime/react.cpp
extern "C" int re4_lie_can(void);              // runtime/lying.cpp: aiming on his back after a dive
extern "C" int re4_lie_active(void);
extern "C" void re4_lie_begin(void* pl);
extern "C" void re4_lie_end(void);
extern "C" int re4_lie_input(void* pl, int aim);

extern "C" void re4_challenge_dodge(int kind, int up);  // runtime/challenge_foes.cpp
extern "C" int re4_plays_as_leon(void);  // runtime/cheats.cpp: Leon, or HUNK in the story (his skeleton and motions)
namespace {

const int kTapFrames = 14;         // the run key's second press within this many game frames: a dodge (9 before
                                   // 03.12.2026, DevJunior: "algunos esquives no suceden")
// the dodges' pace against their clips' (the forward roll took 2 s; 1.3 until 03.12.2026, DevJunior: "aceleraste
// demasiado las animaciones"); times camera.cfg [move] dodge
const f32 kPace = 1.1f;
const f32 kCRange = 59.0f;         // the C stick's reach
const f32 kEscapeShare = 0.55f;    // of a hit's reaction played before the run key rolls him out
const f32 kRange = 56.0f;          // the main stick's reach after PADClamp
const f32 kDead = 0.35f;           // below this share of the stick: at rest
const u32 kRun = 0x40000000u;      // the run key (B) in Key
const u32 kAim = 0x10u;            // the aim key in Key
const u32 kAct = 0x100u | 0x200u;  // the fire / action keys

enum {
    kBackDuck = 0, kHandspring = 1, kBackflip = 2, kLeft = 3, kRight = 4, kCrouch = 5, kForward = 6, kTurnBack = 7,
    kStepF = 8, kStepB = 9, kStepL = 10, kStepR = 11, kDive = 12,
    kDiveF = 13, kDiveB = 14, kDiveL = 15, kDiveR = 16,
    kSlipL = 17, kSlipR = 18, kPassL = 19, kPassR = 20,
    kFloorB = 21, kFloorL = 22, kFloorR = 23,
};
const char* const kName[24] = {"back (duck)", "back handspring", "backflip", "left", "right", "down on the spot",
                               "forward roll", "forward, turning", "step forward", "step back", "step left",
                               "step right", "dive roll", "dive ahead", "dive back", "dive left", "dive right",
                               "slip to the left", "slip to the right", "past him on the left", "past him on the right",
                               "over the floor back", "over the floor left", "over the floor right"};

const f32 kSlipNear = 2700.0f;    // mm: a foe this near before him: the key slips
const f32 kSlipCone = 1.3f;       // radians to either side of his facing
const f32 kPassGap = 800.0f;      // mm he passes beside him
const f32 kPassMost = 1.0f;       // radians at most out of his way for that
const f32 kSlipWay = 950.0f, kPassWay = 2500.0f;  // the clips' ways: no wall on them
const f32 kApart = 1150.0f;       // mm a slip on the spot keeps from him
const f32 kApartStep = 70.0f;     // at most so much a frame
// the backflip's part of its clip (40 frames: a crouch from 3, off the floor 6 to 18, up again at 34); not hurt to kFlipSafe
const unsigned kFlipFrom = 3, kFlipSafe = 20, kFlipCancel = 25, kFlipLast = 35;
const f32 kFlipNear = 2200.0f;    // mm: a foe this near may be flipped away from
const f32 kFlipClose = 1250.0f;   // mm: too near for a slip
const f32 kFlipAway = 1.0f;       // radians the stick may lie off straight away from him
const f32 kFlipTurn = 2.2f;       // radians he may stand turned from him
const f32 kFlipRoom = 2100.0f;    // mm free behind him
f32 gSlipYaw, gSlipBack;          // the heading past him, the one after it
cEm* gSlipFoe;

const f32 kBulletPace = 1.0f;      // Leon's pace in the bullet time (the game's slow mode: 0.6; 0.8 until DevJunior's
                                   // "nos afecta el tiempo bala, nos alenta", 26.12.2026: only the others are slow)
const int kBulletAfterHit = 14;    // game frames of bullet time left after the counter kick lands
const int kBulletAfterMelee = 12;  // ... after the game's melee (the kick, a finisher) starts
const f32 kTargetReach = 2200.0f;  // mm from the blow within which its Ganado is looked for
const f32 kMeleeReach = 3200.0f;   // mm within which the bullet time's melee prompt shows
const f32 kMeleeGap = 1000.0f;     // mm from the Ganado where Leon's melee starts
const int kPullFrames = 6;         // game frames in which Leon is drawn there
const u64 kActionKey = 0x80000;    // Key: the action button (act_btn.cpp checkButton)
const u32 kKnifeKeyBit = 0x800u;   // Key: the knife key
const u32 kKnifeJoyBit = 0x40u;    // Joy[0]

const f32 kReach = 450.0f;         // mm beyond a blow's sphere that still counts as through him (a perfect dodge)
// Out of a dodge on the move (DevJunior, 03.12.2026: "el movimiento tiene que ser fluido para cuando termine cada esquive
// y voltereta para no detener su movimiento"): the stick pushed from the clip's cancel frame on ends it there and he
// walks on at once (the walk routine, blended over kCarryHokan; it goes on into the run or the sprint as the keys say),
// without standing first and without the remake's start / stop clip (runtime/locomotion.cpp, kCarryFrames)
const int kCarryHokan = 6;
const int kCarryFrames = 8;
// the stick may end it this share of the way from the unhurt part's end to the cancel frame (the clips' cancel frames
// lie near their ends, where Leon stands again: dodge_moves.py marks them where the root stops; the forward roll from
// frame 43 of 59 then, the cancel 58)
const f32 kMoveOutShare = 0.6f;

const int kRanFrames = 10;   // game frames after the run or the jog that still count as running
int gSinceRunning = 1000;    // game frames since he last ran or jogged
bool gRanAtTap;              // he did at the first of two taps
int gSinceRun = 1000;   // game frames since the run key was last pressed
std::atomic<bool> gPress;  // the app's dodge key tapped (any thread), taken by the next re4_dodge_input
std::atomic<int> gAppKey{0};  // the app's mapping has a dodge key of its own (re4_dodge_key)
int gSincePress = 1000;       // game frames since that key's last press

// The app's dodge key for the first time while he runs: nothing yet
bool firstOfTwo(bool appKey, bool aiming, bool hurt, int sinceRunning, int sincePress)
{
    return appKey && !aiming && !hurt && sinceRunning <= kRanFrames && sincePress > kTapFrames;
}
bool gFromAim;             // this dodge began while aiming (a perfect one starts the bullet time)
int gBullet;               // game frames of bullet time left (0: none)
bool gOurSlow;             // STA_SLOW is ours (the bullet time's), not the debug menu's
bool gCounterReady;        // the bullet time's counter kick not thrown yet
bool gTargetDue;           // the perfect dodge's Ganado to be found (at gTargetAt)
Vec gTargetAt;
cEm* gTarget;              // the bullet time's melee target (0 none)
bool gMeleeReady;          // its prompt not taken yet
int gPull;                 // game frames Leon is still drawn to gTarget
void* gKickAction;         // patch 0971: em10KickAction
unsigned gBullets;
bool gPerfect;          // this dodge was a perfect one already
u32 gBlurAt;            // pG->Frame_cnt of the last perfect dodge
f32 gBlurFrames;        // its blur's length (0: none)
f32 gBlurTop = 1.0f;    // how strong it begins
// With two players there is no slow time (DevJunior, 27.12.2026: "si no hay tiempo bala para el online, que cuando esquive se
// haga un blur leve en la cámara y se vea como que se movió rápido el jugador a ojos del otro y permita el aturdimiento de los
// enemigos"): each dodge is quicker, which the other one sees as it is (his pose goes over the net), with a light blur; a
// perfect one goes on quicker still, blurs a little more and the Ganados round him reel, on both devices
const f32 kNetPace = 1.18f, kNetBurst = 1.55f, kNetStagger = 3000.0f;
bool gBurst;
unsigned gPerfects;
void* gMot;
unsigned gLast, gCancel, gSafe;
f32 gPace = kPace;
int gKind = -1;
unsigned gFrame;
unsigned gDodges;
int gSaid;
const f32 kFloorPace = 1.25f;  // the rolls over the floor (RE6's own pace)
const int kLieFrames = 7;   // game frames on the floor without a key before he gets up
bool gUp;                   // a dive's second part: he gets up
bool gUpMoves;              // ... on the move
f32 gUpTurn;                // radians still to turn while he does
unsigned gUps;

// (DevJunior, 22.12.2026: "cuando hace la voltereta se levanta corriendo, no respeta el estado en el que está, ya sea
// caminando o trotando o corriendo") the get-ups on the move are RE6's, into a run. Now they end in the pace he has:
// walking as soon as his hips are kUpWalk over his feet, jogging at kUpJog, their way shortened to that pace; only the
// sprint plays them out
const f32 kUpWalk = 700.0f, kUpJog = 860.0f;
const f32 kWayWalk = 0.55f, kWayJog = 0.85f;

int gait()
{
    const int g = re4_move_gait();
    return (Key.on & kRun) != 0 || g == 3 ? 3 : g == 2 ? 2 : 1;
}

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

// Leon's motions at the game's own pace again after a dodge (as fists.cpp normalPace: the dodge's pace stayed on his
// walk and run; the game sets 1, or its slow mode's pace every frame)
float gPaceSet = 1.0f;

void normalPace(cPlayer* pl)
{
    if (pl->Motion.Seq_speed == gPaceSet) {
        pl->Motion.Seq_speed = 1.0f;
    }
}

bool knifeKey()
{
    return (Key.trg & 0x800) != 0 || (Joy[0].trg & 0x40) != 0;
}

// RE6's clip `name`, the long gun's when he holds one; 0 none in the pack
void* re6Clip(const char* name, unsigned* last, unsigned* safe, unsigned* cancel)
{
    char full[16];
    strncpy(full, name, 11);
    full[11] = 0;
    if (re4_fists_long_gun()) {
        strcat(full, "_ar");
        if (void* m = re4_fists_clip(full, last, safe, cancel)) {
            return m;
        }
    }
    return re4_fists_clip(name, last, safe, cancel);
}

void* diveClip(int side, unsigned* last, unsigned* cancel, unsigned* safe)
{
    static const char* const kClip[4] = {"dv_f", "dv_b", "dv_l", "dv_r"};
    return re6Clip(kClip[side], last, safe, cancel);
}

// The stick's way in the world (the game's yaw) against his facing; false at rest
bool stickWay(cPlayer* pl, f32* rel)
{
    const f32 sx = axis(Key.stickX), sy = axis(Key.stickY);
    if (sqrtf(sx * sx + sy * sy) < kDead) {
        return false;
    }
    f32 cam = pl->ang.y;
    if (!re4_free_cam_yaw(&cam)) {
        cam = pl->ang.y;
    }
    *rel = wrap(wrap(cam - atan2f(sx, sy)) - pl->ang.y);
    return true;
}

// After a dive: up again, the way the stick points (`moves`), else on the spot. false: no clip for it
bool getUp(cPlayer* pl, bool moves, f32 rel, int hokan = 4)
{
    static const char* const kClip[5] = {"gu_f", "gu_l", "gu_r", "gu_bl", "gu_br"};
    static const f32 kTurn[5] = {0.0f, 1.5707963f, -1.5707963f, 3.1415927f, -3.1415927f};
    void* mot = 0;
    gUpTurn = 0.0f;
    if (moves) {
        const f32 a = fabsf(rel);
        const int k = a < 0.785f ? 0 : a < 2.356f ? (rel > 0.0f ? 1 : 2) : rel > 0.0f ? 3 : 4;
        mot = re6Clip(kClip[k], &gLast, &gSafe, &gCancel);
        gUpTurn = rel - kTurn[k];
    }
    gUpMoves = mot != 0;
    if (!mot) {
        mot = re6Clip("gu_up", &gLast, &gSafe, &gCancel);
        gUpTurn = 0.0f;
    }
    if (!mot) {
        return false;
    }
    gUp = true;
    gUps++;
    gFrame = 0;
    MotionSetCore(pl, &pl->Motion, mot, 0, hokan, 1, 0);
    pl->Motion.Seq_speed = gPaceSet = gPace * re4_bullet_share();
    if (gSaid < 24 || gUps % 50 == 0) {
        gSaid++;
        re4_log("dodge: up again %s (%u frames)", gUpMoves ? "on the move" : "on the spot", gLast);
    }
    return true;
}

bool isDive(int kind)
{
    return (kind >= kDiveF && kind <= kDiveR) || kind >= kFloorB;
}

bool isSlip(int kind)
{
    return kind >= kSlipL && kind <= kPassR;
}

// The foe on his feet close before him, the nearest; his way (world yaw) and how far
cEm* slipFoe(cPlayer* pl, f32* way, f32* far)
{
    cEm* best = 0;
    f32 bestD = kSlipNear * kSlipNear;
    for (cEm* em = EmMgr.getActiveWork(); em; em = EmMgr.getNext(em)) {
        // the Ganados; hurt, lying, dying ones (routines 2, 3) strike no blow
        // (and the plaga dogs 0x22: aside from their jump)
        if (em->id < 0x10 || (em->id > 0x20 && em->id != 0x22) || em->hp <= 0 || !em->isAlive() || em->r_no_0 == 2 || em->r_no_0 == 3) {
            continue;
        }
        const f32 dx = em->pos.x - pl->pos.x, dz = em->pos.z - pl->pos.z;
        const f32 d = dx * dx + dz * dz;
        if (d >= bestD || d < 1.0f || fabsf(em->pos.y - pl->pos.y) > 600.0f) {
            continue;
        }
        const f32 yaw = atan2f(dx, dz);
        if (fabsf(wrap(yaw - pl->ang.y)) > kSlipCone) {
            continue;
        }
        best = em;
        bestD = d;
        *way = yaw;
    }
    *far = sqrtf(bestD);
    return best;
}

bool freeWay(cPlayer* pl, f32 yaw, f32 way)
{
    Vec a = {pl->pos.x, pl->pos.y + 900.0f, pl->pos.z};
    Vec b = {a.x + sinf(yaw) * way, a.y, a.z + cosf(yaw) * way};
    return SatMgr.hitCheck(&a, &b, 0, 0, 0, 0) == 0;
}

// The slip for this press (kSlipL ..), its motion and heading; -1 none. `side` the stick's way (0 ahead, 1 back, 2 left, 3 right)
int slipFor(cPlayer* pl, bool still, int side, f32 way, bool moving, void** mot, unsigned* last, unsigned* cancel,
            unsigned* safe)
{
    f32 to = 0.0f, far = 0.0f;
    if (!still && side == 1) {
        return -1;  // back, away from him: the step
    }
    cEm* foe = slipFoe(pl, &to, &far);
    if (!foe) {
        return -1;
    }
    const f32 off = wrap(to - pl->ang.y);          // > 0 he stands to the left
    const bool past = !still && (side == 0 || moving);
    bool left = off < -0.05f;                      // away from him; right when he stands straight ahead
    if (!still && side >= 2 && !past) {
        left = side == 2;
    } else if (past) {
        const f32 lean = wrap(way - to);
        left = fabsf(lean) > 0.12f ? lean > 0.0f : left;
    }
    f32 open = 0.0f;
    if (past) {
        const f32 s = kPassGap / (far > 1.0f ? far : 1.0f);
        open = s >= 0.84f ? kPassMost : asinf(s);
    }
    int found = -1;
    for (int n = 0; n < 2 && found < 0; n++, left = !left) {
        const f32 yaw = past ? wrap(to + (left ? open : -open)) : wrap(pl->ang.y + (left ? 1.5707963f : -1.5707963f));
        if (freeWay(pl, yaw, past ? kPassWay : kSlipWay)) {
            found = past ? (left ? kPassL : kPassR) : left ? kSlipL : kSlipR;
            gSlipYaw = yaw;
        }
    }
    if (found < 0) {
        return -1;
    }
    static const char* const kClip[4] = {"ev_l", "ev_r", "ev_fl", "ev_fr"};
    *mot = re6Clip(kClip[found - kSlipL], last, safe, cancel);
    if (!*mot) {
        return -1;
    }
    gSlipFoe = foe;
    gSlipBack = past ? way : to;
    return found;
}

// The foe to flip back from (`to` his way), 0 none. `away`: the stick's way; still: at rest
cEm* flipFoe(cPlayer* pl, bool still, f32 away, f32* to)
{
    cEm* best = 0;
    f32 bestD = kFlipNear * kFlipNear;
    for (cEm* em = EmMgr.getActiveWork(); em; em = EmMgr.getNext(em)) {
        if (em->id < 0x10 || em->id > 0x20 || em->hp <= 0 || !em->isAlive() || em->r_no_0 == 2 || em->r_no_0 == 3) {
            continue;
        }
        const f32 dx = em->pos.x - pl->pos.x, dz = em->pos.z - pl->pos.z, d = dx * dx + dz * dz;
        if (d >= bestD || d < 1.0f || fabsf(em->pos.y - pl->pos.y) > 600.0f) {
            continue;
        }
        const f32 yaw = atan2f(dx, dz), off = fabsf(wrap(yaw - pl->ang.y));
        if (still ? off > kSlipCone || (d > kFlipClose * kFlipClose && !re4_ganado_level_strike(em))
                  : off > kFlipTurn || fabsf(wrap(away - yaw - 3.1415927f)) > kFlipAway) {
            continue;
        }
        best = em;
        bestD = d;
        *to = yaw;
    }
    return best && freeWay(pl, wrap(*to + 3.1415927f), kFlipRoom) ? best : 0;
}

// Beside a foe, not into him: pushed off as far as kApart asks for
void keepApart(cPlayer* pl)
{
    if (!gSlipFoe || !gSlipFoe->isAlive() || gFrame >= 20) {
        return;
    }
    const f32 dx = pl->pos.x - gSlipFoe->pos.x, dz = pl->pos.z - gSlipFoe->pos.z, d = sqrtf(dx * dx + dz * dz);
    if (d >= kApart || d < 1.0f) {
        return;
    }
    const f32 go = kApart - d < kApartStep ? kApart - d : kApartStep;
    pl->pos.x += dx / d * go;
    pl->pos.z += dz / d * go;
}

// His heading in a slip: past the foe and back on his way; low beside him round to him again
void steerSlip(cPlayer* pl)
{
    const bool past = gKind >= kPassL;
    f32 want = pl->ang.y, share = 0.0f;
    if (past) {
        want = gFrame < 12 ? gSlipYaw : gSlipBack;
        share = gFrame < 12 ? 0.35f : 0.18f;
    } else if (gFrame >= 14) {
        if (gSlipFoe && gSlipFoe->isAlive()) {
            gSlipBack = atan2f(gSlipFoe->pos.x - pl->pos.x, gSlipFoe->pos.z - pl->pos.z);
        }
        want = gSlipBack;
        share = 0.12f;
    }
    pl->ang.y = LIMIT_ANGLE(pl->ang.y + wrap(want - pl->ang.y) * share);
}

void plDodge(cPlayer* pl)
{
    switch (pl->r_no_2) {
    case 0:
        // (out of the lying aim: lying.cpp blends)
        MotionSetCore(pl, &pl->Motion, gMot, 0, gKind >= kFloorB ? 0 : gKind == kBackflip ? 5 : 3, 1,
                      gKind == kBackflip ? (u16) kFlipFrom : 0);
        pl->Motion.Seq_speed = gPaceSet = gPace;
        pl->dmg.set(0, (int) ((f32) gSafe / gPace) + 1);  // not hurt over the dodge's fast part
        gFrame = 0;
        gPerfect = false;
        gBurst = false;
        gUp = gUpMoves = false;
        pl->r_no_2 = 1;
        break;
    case 1: {
        pl->Motion.Seq_speed = gPaceSet = gPace * re4_bullet_share() * (gBurst ? kNetBurst : 1.0f);  // (the game's slow mode sets it every frame)
        // no foot IK on the floor (ik.cpp InverseKinematics puts a foot within the leg's reach on the floor: a step's or a roll's feet
        // was pulled down, the leg bent wrong; DevJunior, 03.12.2026: "algunas piernas se buguean"); player.cpp clears it
        // every frame
        pl->setStatus(EM_STATUS_IK_OFF);
        const Vec from = pl->pos;
        if (isSlip(gKind)) {
            steerSlip(pl);
        } else if (gKind == kBackflip) {
            pl->ang.y = LIMIT_ANGLE(pl->ang.y + wrap(gSlipYaw - pl->ang.y) * 0.45f);  // his back to where he goes
        }
        if (gKind == kSlipL || gKind == kSlipR) {
            keepApart(pl);
        }
        const u32 end = MotionMove(pl, 0);
        const int pace = gait();
        if (isDive(gKind) && gUp && gUpMoves && pace < 3) {
            const f32 share = pace == 2 ? kWayJog : kWayWalk;
            pl->pos.x = from.x + (pl->pos.x - from.x) * share;
            pl->pos.z = from.z + (pl->pos.z - from.z) * share;
        }
        gFrame = (unsigned) pl->Motion.Seq_frame;  // the clip's frame (it plays at gPace)
        const bool act = (Key.on & kAim) || (Key.trg & (kAct | kRun)) || knifeKey();
        const f32 sx = axis(Key.stickX), sy = axis(Key.stickY);
        const bool steer = sqrtf(sx * sx + sy * sy) >= kDead && !(Key.on & kAim);
        bool upright = false;  // up far enough for his own pace
        if (isDive(gKind) && !gUp) {
            // on the floor from the cancel frame on: up as soon as he is asked to, or after a moment
            f32 rel = 0.0f;
            const bool moves = steer && stickWay(pl, &rel);
            if ((end || gFrame >= gCancel) && (Key.on & kAim) && re4_lie_can()) {
                // the aim held: he stays down and aims, the game's own aim routine from here on (runtime/lying.cpp)
                gKind = -1;
                normalPace(pl);
                re4_lie_begin(pl);
                EndPlDamage();
                break;
            }
            if (end || gFrame >= gLast || (gFrame >= gCancel && (act || moves || gFrame >= gCancel + kLieFrames))) {
                if (getUp(pl, moves, rel)) {
                    break;
                }
            } else {
                break;
            }
        } else if (isDive(gKind) && !end && gFrame < gLast) {
            const cParts* hips = pl->getPartsPtr(0);
            upright = gUpMoves && steer && pace < 3 && gFrame >= 10 && hips &&
                      hips->world.y - pl->pos.y >= (pace == 2 ? kUpJog : kUpWalk);
            if (gUpTurn != 0.0f) {
                const unsigned until = pace < 3 ? gLast * 6 / 10 : gLast;  // where he goes on in his own pace
                const f32 left = (f32) (until > gFrame ? until - gFrame : 1) / (gPace > 0.1f ? gPace : 1.0f);
                const f32 now = left > 1.0f ? gUpTurn / left : gUpTurn;
                pl->ang.y = LIMIT_ANGLE(pl->ang.y + now);
                gUpTurn -= now;
            }
            if (!upright && (gFrame < gCancel || !(act || (steer && !gUpMoves)))) {
                break;
            }
        }
        const unsigned moveOut = gSafe + (unsigned) ((f32) (gCancel > gSafe ? gCancel - gSafe : 0) * kMoveOutShare);
        if (end || gFrame >= gLast || (gFrame >= gCancel && act) || (gFrame >= moveOut && steer) || upright) {
            if (gSaid < 12) {
                gSaid++;
                re4_log("dodge: %s over after %u of %u frames%s", kName[gKind], gFrame, gLast,
                        steer ? " (on the move)" : gFrame < gLast ? " (cut short by a key)" : "");
            }
            gKind = -1;
            normalPace(pl);
            EndPlDamage();
            if (steer) {
                // straight on into the walk (the game's walk routine from its start), blended, no stand between
                // (22.12.2026) the jog and the sprint go on as such, not through a walk
                pl->r_no_1 = pace > 1 ? 3 : 1;
                pl->r_no_2 = 0;
                pl->r_no_3 = 4;  // from frame m_Frame, blended over m_Hokan (the walk takes both with 4 alone)
                pl->m_Frame = 0;
                pl->m_Hokan = upright ? 10 : kCarryHokan;
                re4_move_carry(kCarryFrames);
            }
        }
        break;
    }
    }
}

// Lying and aiming (runtime/lying.cpp): the aim let go: up, the way the stick points; the dodge key with the stick: over
// the floor to that side or back, and on aiming. true: this frame's input is done
bool lying(cPlayer* pl, bool press, bool run)
{
    const int state = re4_lie_input(pl, (Key.on & kAim) != 0);
    if (state == 0) {
        return false;
    }
    if (state == 2) {
        f32 rel = 0.0f;
        const bool moves = stickWay(pl, &rel);
        re4_lie_end();
        pl->interrupt();
        gPace = kPace * re4_move_tune(4);
        gKind = kDiveB;
        SetPlDamage(0, plDodge);
        gPerfect = false;
        gFromAim = false;
        if (!getUp(pl, moves, rel, 0)) {
            gKind = -1;
            EndPlDamage();
            return true;
        }
        pl->r_no_2 = 1;
        return true;
    }
    if (pl->r_no_1 != 6) {  // the few frames between a reload's end and the aim: no step from the walk's routines
        Key.stickX = Key.stickY = 0;
        Key.on &= ~(u64) 0xF;
        Key.trg &= ~(u64) 0xF;
        return true;
    }
    if ((!press && !(run && !gAppKey.load())) || pl->r_no_2 == 4) {
        return true;
    }
    f32 x = axis(Key.stickX), y = axis(Key.stickY);
    if (sqrtf(x * x + y * y) < kDead) {
        x = (f32) Key.substickX / kCRange, y = (f32) Key.substickY / kCRange;
        if (sqrtf(x * x + y * y) < kDead) {
            re4_move_aim_stick(&x, &y);
        }
    }
    if (sqrtf(x * x + y * y) < kDead || (y > 0.0f && y > fabsf(x))) {
        return true;
    }
    const int kind = fabsf(x) >= fabsf(y) ? (x < 0.0f ? kFloorL : kFloorR) : kFloorB;
    unsigned last = 0, cancel = 0, safe = 0;
    void* mot = re6Clip(kind == kFloorL ? "gr_l" : kind == kFloorR ? "gr_r" : "gr_b", &last, &safe, &cancel);
    if (!mot) {
        return true;
    }
    re4_lie_end();
    pl->interrupt();
    gMot = mot;
    gLast = last;
    gCancel = cancel;
    gSafe = safe;
    gKind = kind;
    gFromAim = true;
    gPace = kFloorPace * re4_move_tune(4);
    SetPlDamage(0, plDodge);
    Key.trg &= ~(u64) kRun;
    Key.on &= ~(u64) kRun;
    gSinceRun = 1000;
    gDodges++;
    re4_challenge_dodge(gKind, (int) ((f32) gCancel / gPace));
    if (gSaid < 24) {
        gSaid++;
        re4_log("dodge %u: %s, aiming", gDodges, kName[kind]);
    }
    return true;
}

void startDive(cPlayer* pl, int side, void* mot, unsigned last, unsigned cancel, unsigned safe)
{
    gMot = mot;
    gLast = last;
    gCancel = cancel;
    gSafe = safe;
    gKind = kDiveF + side;
    gPace = kPace * re4_move_tune(4);
    SetPlDamage(0, plDodge);
    gDodges++;
    re4_challenge_dodge(gKind, (int) ((f32) gCancel / gPace));
    if (gSaid < 24) {
        gSaid++;
        re4_log("dodge %u: %s out of a step", gDodges, kName[gKind]);
    }
}

// Whether he may dodge now; `hurt`: from a hit's reaction
bool canDodge(cPlayer* pl, bool* hurt)
{
    *hurt = false;
    if (!pG || pG->Rno0 != 3 || !re4_plays_as_leon() || StaFlagChk(pG, STA_EVENT) || StaFlagChk(pG, STA_SUB_SCRN) ||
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

// The Ganado whose blow (at `at`) went through the perfect dodge; 0 none
cEm* targetOf(const Vec* at)
{
    cEm* best = 0;
    f32 bestD = kTargetReach * kTargetReach;
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        if (m->id < 0x10 || m->id > 0x20 || m->id == 0x18 || m->hp <= 0) {
            continue;
        }
        const f32 dx = m->pos.x - at->x, dz = m->pos.z - at->z;
        if (dx * dx + dz * dz < bestD) {
            bestD = dx * dx + dz * dz;
            best = m;
        }
    }
    return best;
}

// gTarget still one of the living Ganados (an enemy's slot may go)
bool targetAlive()
{
    if (!gTarget) {
        return false;
    }
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        if (m == gTarget) {
            return m->hp > 0 && m->id >= 0x10 && m->id <= 0x20 && m->r_no_0 < 3;
        }
    }
    return false;
}

f32 targetDistance(const cPlayer* pl)
{
    const f32 dx = gTarget->pos.x - pl->pos.x, dz = gTarget->pos.z - pl->pos.z;
    return sqrtf(dx * dx + dz * dz);
}

// The prompt's action (the action button, or pressed during the dodge): Leon turns to the Ganado, is drawn in front of
// him and does the game's melee of the kick's prompt
void meleeAction(cEm* em)
{
    cPlayer* pl = pPL;
    if (!pl || !em || em != gTarget || !gMeleeReady || !gKickAction) {
        return;
    }
    gMeleeReady = false;
    pl->ang.y = LIMIT_ANGLE(atan2f(em->pos.x - pl->pos.x, em->pos.z - pl->pos.z));
    gPull = kPullFrames;
    if (gSaid < 24) {
        gSaid++;
        re4_log("dodge: the bullet time's melee on the Ganado id 0x%x (%.0f mm, drawn to %.0f)", (unsigned) em->id,
                (double) targetDistance(pl), (double) kMeleeGap);
    }
    // (DevJunior, 04.12.2026: the RE9 finishers, "hay uno donde esquiva a un zombie y lo mata esquivando y luego
    // apuntándole a la cabeza y disparando": the handgun's c2 begins with that dodge) the counter is a finisher with
    // the weapon in hand whenever one fits (runtime/melee.cpp); else the game's kick
    re4_melee_finish_next();
    ((void (*)(cEm*)) gKickAction)(em);
}

void bulletEnd(const char* why)
{
    if (gOurSlow && pG) {
        StaFlagOff(pG, STA_SLOW);
    }
    gOurSlow = false;
    if (gBullet > 0 && gSaid < 24) {
        gSaid++;
        re4_log("dodge: the bullet time ends (%s)", why);
    }
    gBullet = 0;
    gCounterReady = false;
    gTargetDue = false;
    gTarget = 0;
    gMeleeReady = false;
    gPull = 0;
}

// once a frame in Leon's input: the bullet time kept on or ended
void bulletFrame(cPlayer* pl)
{
    if (gBullet <= 0) {
        if (gOurSlow) {
            bulletEnd("over");
        }
        return;
    }
    if (!pG || pG->Rno0 != 3 || StaFlagChk(pG, STA_EVENT) || StaFlagChk(pG, STA_SUB_SCRN) ||
        pl->stat.check(cPlayer::F_EVENT) || pl->r_no_0 == 1 || pl->r_no_0 == 2 || pl->r_no_0 == 3 || pl->hp <= 0) {
        bulletEnd("an event, a hit or a grab");
        return;
    }
    if (gTargetDue) {
        gTargetDue = false;
        gTarget = targetOf(&gTargetAt);
        if (re4_net_together()) {
            re4_net_stagger(&pl->pos, kNetStagger);
            pl->dmg.set(0, 14);  // (the blows of the same moment)
        }
        gMeleeReady = gTarget != 0 && gKickAction != 0;
        if (gSaid < 24) {
            gSaid++;
            if (gTarget) {
                re4_log("dodge: the melee prompt over the Ganado id 0x%x%s", (unsigned) gTarget->id,
                        gKickAction ? "" : " (no kick action yet: patch 0971)");
            } else {
                re4_log("dodge: no Ganado for the melee prompt");
            }
        }
    }
    if (gTarget && !targetAlive()) {
        gTarget = 0;
        gMeleeReady = false;
        gPull = 0;
    }
    // Leon drawn to the Ganado as his melee starts
    if (gPull > 0 && gTarget) {
        gPull--;
        const f32 d = targetDistance(pl);
        if (d > kMeleeGap && d > 1.0f) {
            const f32 go = (d - kMeleeGap) / (f32) (gPull + 1);
            pl->pos.x += (gTarget->pos.x - pl->pos.x) / d * go;
            pl->pos.z += (gTarget->pos.z - pl->pos.z) / d * go;
        }
        pl->ang.y = LIMIT_ANGLE(atan2f(gTarget->pos.x - pl->pos.x, gTarget->pos.z - pl->pos.z));
    }
    // the melee prompt: the game's own button over him while Leon stands near; pressed during the dodge it acts at once
    if (gMeleeReady && gTarget && targetDistance(pl) <= kMeleeReach) {
        const bool dodging = gKind >= 0 && pl->r_no_0 == 4 && Pl_func_tbl[4] == plDodge;
        if (dodging && (Key.trg & kActionKey)) {
            gKind = -1;  // the melee takes routine 4 over
            Key.trg &= ~kActionKey;
            meleeAction(gTarget);
        } else if (pl->r_no_0 == 0) {
            ActBtn.set(ACT_KICK, 0xB, (void*) meleeAction, gTarget, ACTCTR_WEP_SET_IGNORE, DISP_A_NORMAL,
                       ACT_FUNC_NORMAL, 0);
        }
    }
    // Leon's melee started (the prompt's kick or melee move, a finisher): a little bullet time left
    static bool meleeSeen;
    const bool melee = pl->r_no_0 == 4 && Pl_func_tbl[4] != plDodge;
    if (melee && !meleeSeen && gBullet > kBulletAfterMelee) {
        gBullet = kBulletAfterMelee;
        if (gSaid < 24) {
            gSaid++;
            re4_log("dodge: Leon's melee in the bullet time (%d frames of it left)", gBullet);
        }
    }
    meleeSeen = melee;
    // With two players connected nothing is slowed (26.12.2026): the slow mode is this device's alone, so the villagers and the
    // other player went slow here and on at full pace there. The prompt and the counter kick stay, for the same time.
    if (re4_net_together()) {
        if (gOurSlow) {
            StaFlagOff(pG, STA_SLOW);
            gOurSlow = false;
        }
    } else {
        if (!StaFlagChk(pG, STA_SLOW)) {
            StaFlagOn(pG, STA_SLOW);
        }
        gOurSlow = true;
    }
    gBullet--;
}

bool knifePressed()
{
    return (Key.trg & kKnifeKeyBit) != 0 || (Joy[0].trg & kKnifeJoyBit) != 0;
}

void stripKnifeKey()
{
    Key.on &= ~(u64) kKnifeKeyBit;
    Key.trg &= ~(u64) kKnifeKeyBit;
    Joy[0].on &= ~kKnifeJoyBit;
    Joy[0].trg &= ~kKnifeJoyBit;
}

}  // namespace

extern "C" int re4_fists_counter(cPlayer* pl, float* hitFrames);  // runtime/fists.cpp

extern "C" {

// runtime/free_move.cpp re4_player_input, before the parry and the fists read the knife key: the bullet time and its
// counter kick
void re4_dodge_counter_input(cPlayer* pl)
{
    if (!pl) {
        return;
    }
    bulletFrame(pl);
    if (gBullet <= 0 || !gCounterReady || !knifePressed()) {
        return;
    }
    const bool dodging = gKind >= 0 && pl->r_no_0 == 4 && Pl_func_tbl[4] == plDodge;
    if (!dodging && pl->r_no_0 != 0) {
        return;
    }
    if (dodging) {
        gKind = -1;  // the kick takes routine 4 over
    }
    float hit = 0.0f;
    if (!re4_fists_counter(pl, &hit)) {
        if (gSaid < 24) {
            gSaid++;
            re4_log("dodge: no counter kick (the pack has no fists.dat with a kick)");
        }
        gCounterReady = false;
        return;
    }
    stripKnifeKey();
    gCounterReady = false;
    pl->dmg.set(0, (int) (hit / kBulletPace) + 2);  // not hurt until the kick lands
    const int left = (int) (hit / kBulletPace) + kBulletAfterHit;
    if (gBullet > left) {
        gBullet = left;
    }
    if (gSaid < 24 || gBullets % 50 == 0) {
        gSaid++;
        re4_log("dodge: the counter kick (bullet time %d frames more)", gBullet);
    }
}

// Patch 0970 (game.cpp gameMainLoop, every frame before it reads STA_SLOW): the slow mode's step and Leon's pace;
// the bullet time's while it runs, else the game's own (3, 0.6: the debug menu's slow)
void re4_bullet_time(int* every, float* plSpeed)
{
    if (gOurSlow) {
        const float share = re4_move_tune(9);
        int n = (int) (1.0f / (share > 0.1f ? share : 0.1f) + 0.5f);
        *every = n < 2 ? 2 : n > 4 ? 4 : n;
        *plSpeed = kBulletPace;
    } else {
        *every = 3;
        *plSpeed = 0.6f;
    }
}

// The runtime test: what the bullet time gives while it runs; whether two players are connected
int re4_bullet_test(int* every, float* plSpeed)
{
    const bool was = gOurSlow;
    gOurSlow = true;
    re4_bullet_time(every, plSpeed);
    gOurSlow = was;
    return re4_net_together();
}

// Patch 1018 (game.cpp gameMainLoop, in a frame the slow mode leaves the objects out; DevJunior, 23.12.2026: "en el tiempo bala a
// Leon se le ve trabada la escopeta mientras avanza, no sería mejor hacerle como tal parte del personaje?"): Leon moves in every
// frame of it, at kBulletPace, the weapon in his hand is an object of the room's list and moved in every second one only: its
// reload, its slide and pump fell behind his hands and stood still in between. What he holds goes with him now.
// ("Me refería para las armas en la espalda también") So does what hangs on him: the weapon on his back (runtime/wardrobe.cpp) is
// an event object following his chest (obj18), which kept its place in the room in the frames left out while he went on.
static bool hangsOnLeon(cObj* o)
{
    return o && o->isAlive() && o->kindid == 1 && o->id == cObjMgr::ID_EVENT && OBJ18_WK((cObj18*) o)->pEm_oya == (cModel*) pPL;
}

void re4_weapon_step(void)
{
    if (!pG || !pPL || !pPL->Wep || SpfFlagChk(pG, SPF_OBJ)) {
        return;
    }
    cObjWep* const held[2] = {pPL->Wep->m_pWep, pPL->Wep->m_pWepHand};
    for (cObjWep* w : held) {
        if (w && w->isAlive()) {
            objMove(w);
        }
    }
    const u32 n = ObjMgr.getArrayNum();
    for (u32 i = 0; i < n; i++) {
        cObj* const o = ObjMgr.fastAt(i);
        if (hangsOnLeon(o)) {
            objMove(o);
        }
    }
}

// For the runtime test: how often the weapon moves over 12 frames of the slow mode that moves the objects in every `every`-th
int re4_weapon_step_test(int every)
{
    struct Gun : cObjWep {
        int n;
        void move() { n++; }
    };
    alignas(16) static u8 mem[sizeof(cPlayer)], gunMem[sizeof(Gun)];
    static cPlWep wep;
    cPlayer* const was = pPL;
    cPlayer* const pl = (cPlayer*) mem;
    memset(mem, 0, sizeof mem);
    Gun* const gun = new (gunMem) Gun;
    gun->n = 0;
    pl->Wep = &wep;
    wep.m_pWep = gun;
    wep.m_pWepHand = 0;
    pPL = pl;
    for (int f = 0; f < 12; f++) {
        if (f % every == 0) {
            objMove(gun);  // ObjMgr.move
        } else {
            re4_weapon_step();
        }
    }
    // the back's: an event object on Leon's chest goes with him, one on nobody and one on another do not
    alignas(16) static u8 backMem[sizeof(cObj18)];
    cObj18* const back = new (backMem) cObj18;
    back->id = cObjMgr::ID_EVENT;
    OBJ18_WK(back)->pEm_oya = 0;
    const bool none = hangsOnLeon(back);
    OBJ18_WK(back)->pEm_oya = gun;
    const bool other = hangsOnLeon(back);
    OBJ18_WK(back)->pEm_oya = pl;
    const bool his = hangsOnLeon(back);
    pPL = was;
    return none || other || !his ? -1 : gun->n;
}

// runtime/fists.cpp, dodge.cpp: Leon's own routines' pace share now (the game's slow mode sets his motions' pace
// every frame)
float re4_bullet_share(void)
{
    return gOurSlow ? kBulletPace : 1.0f;
}

// runtime/free_move.cpp re4_player_input (patch 0900, the game thread, every frame of Leon's move before the routines
// read the keys)
void re4_dodge_input(cPlayer* pl)
{
    if (!pl) {
        return;
    }
    // the binoculars and the scope: B is theirs (lowers them), never a dodge that would eat it
    if (pG && (StaFlagChk(pG, STA_BINOCULAR) || StaFlagChk(pG, STA_SCOPE_CAMERA) || pl->stat.check(cPlayer::F_BINOCULAR))) {
        gPress.store(false);
        return;
    }
    if (gKind >= 0 && (pl->r_no_0 != 4 || Pl_func_tbl[4] != plDodge)) {
        if (gSaid < 12) {
            gSaid++;
            re4_log("dodge: %s cut short by another routine (%d/%d)", kName[gKind], (int) pl->r_no_0,
                    (int) pl->r_no_1);
        }
        gKind = -1;  // a grab, a hit, an event took him out of it
        normalPace(pl);
    }
    // the run (the jog, the sprint) of the frames before this press: letting B go between two taps ends the sprint
    if (pl->r_no_0 == 0 && pl->r_no_1 == 3) {
        gSinceRunning = 0;
    } else if (gSinceRunning < 1000) {
        gSinceRunning++;
    }
    const bool run = (Key.trg & kRun) != 0;
    const bool press = gPress.exchange(false);
    const int sincePress = gSincePress;
    gSincePress = press ? 0 : gSincePress < 1000 ? gSincePress + 1 : gSincePress;
    const int since = gSinceRun;
    if (gSinceRun < 1000) {
        gSinceRun++;
    }
    if (run) {
        gSinceRun = 0;
        if (since > kTapFrames) {
            gRanAtTap = gSinceRunning <= kRanFrames;  // the first of two taps: did he run or jog then?
        }
    }
    if (lying(pl, press, run)) {
        return;
    }
    // (DevJunior, 06.12.2026: "el botón X aún funciona como esquivar y no debería") with a dodge key of the app's own
    // (gAppKey: the remake's layout, B) only that key dodges: the run key (R1 there) and the reload while aiming (aim +
    // X reaches the game as R + B) never do, not even with a full magazine (then the game's B did nothing and he dodged)
    if (gAppKey.load() && !press) {
        return;
    }
    // the key once more during a light step: a dive, the stick's way or the step's
    if ((run || press) && ((gKind >= kStepF && gKind <= kStepR) || isSlip(gKind)) && gFrame < gCancel && pl->r_no_0 == 4 &&
        Pl_func_tbl[4] == plDodge) {
        f32 rel = 0.0f;
        int side = isSlip(gKind) ? (gKind >= kPassL ? 0 : gKind == kSlipL ? 2 : 3) : gKind - kStepF;
        if (stickWay(pl, &rel)) {
            side = fabsf(rel) < 0.785f ? 0 : fabsf(rel) > 2.356f ? 1 : rel > 0.0f ? 2 : 3;
        }
        unsigned last = 0, cancel = 0, safe = 0;
        if (void* mot = diveClip(side, &last, &cancel, &safe)) {
            startDive(pl, side, mot, last, cancel, safe);
            Key.trg &= ~(u64) kRun;
            Key.on &= ~(u64) kRun;
            gSinceRun = 1000;
            return;
        }
    }
    bool hurt = false;
    if ((!run && !press) || !canDodge(pl, &hurt)) {
        return;
    }
    const bool aiming = (Key.on & kAim) != 0 && pl->r_no_0 == 0 && pl->r_no_1 == 6;
    if (press && firstOfTwo(gAppKey.load() != 0, aiming, hurt, gSinceRunning, sincePress)) {
        return;
    }
    if (press) {
        gSincePress = 1000;  // (used up: a third press begins anew)
    }
    bool relStick = false;  // the stick read against his facing (the aim's other sticks), not against the camera
    if (!press && !aiming && !hurt && since > kTapFrames) {
        return;  // the first press: he runs as ever
    }
    f32 sx = axis(Key.stickX), sy = axis(Key.stickY);
    bool still = sqrtf(sx * sx + sy * sy) < kDead;
    if (still && aiming) {
        // the left stick while aiming: on the C stick ("alternate controls") or "Move and aim"'s own; both x right,
        // y forward against where he aims (the main stick's way at ang.y)
        f32 cx = (f32) Key.substickX / kCRange, cy = (f32) Key.substickY / kCRange;
        if (sqrtf(cx * cx + cy * cy) < kDead) {
            re4_move_aim_stick(&cx, &cy);
        }
        if (sqrtf(cx * cx + cy * cy) >= kDead) {
            sx = cx > 1.0f ? 1.0f : cx < -1.0f ? -1.0f : cx;
            sy = cy > 1.0f ? 1.0f : cy < -1.0f ? -1.0f : cy;
            still = false;
            relStick = true;
        }
    }
    if (!press && aiming && (gAppKey.load() || still) && pl->Wep && pl->Wep->m_pWep && pl->Wep->m_pWep->reloadable()) {
        // (DevJunior, 05.12.2026: "no puedo recargar con el X mientras estoy apuntando": the remake layout's reload,
        // aim + X, reaches the game as R + B, the run key while aiming, and ducked him back instead) the run key while
        // aiming with the stick at rest is the game's reload whenever the gun takes shells; the dodge then wants the
        // stick pushed or the app's dodge key. (20:55: "me ando moviendo mientras apunto": with a dodge key of the app's
        // own, gAppKey, the run key while aiming reloads moving too)
        return;
    }
    f32 camYaw = pl->ang.y;
    if (!re4_free_cam_yaw(&camYaw)) {
        camYaw = pl->ang.y;
    }
    // the stick's way in the world (the game's yaw)
    const f32 way = relStick ? wrap(pl->ang.y - atan2f(sx, sy)) : wrap(camYaw - atan2f(sx, sy));
    // ... and against his facing: 0 ahead, 1 back, 2 left, 3 right (right = a smaller angle)
    const f32 rel = wrap(way - pl->ang.y);
    const int side = still ? 1 : fabsf(rel) < 0.785f ? 0 : fabsf(rel) > 2.356f ? 1 : rel > 0.0f ? 2 : 3;
    const bool steps = re4_move_tune(6) < 0.5f;
    // (DevJunior, 22.12.2026: "la voltereta debería ser trotar o correr y doble pulsación a la B") running or jogging as
    // the first tap came: the roll. Until then the second tap asked whether he ran at that very frame: the sprint had
    // ended with B let go (a step instead), and from a walk the first tap had just begun one (a roll). The app's dodge
    // key and the run key while aiming: as he moves now
    const bool running = press || aiming ? gSinceRunning <= kRanFrames : gRanAtTap;
    int kind;
    f32 face = pl->ang.y;
    if (steps && !hurt && !(running && !still && re4_move_tune(7) >= 0.5f)) {
        // the remake's light step the stick's way; he keeps facing where he aims or looks
        kind = kStepF + side;
    } else if (aiming) {
        // where he aims stays ahead: the clip by the stick's way against it
        // the stick at rest: the quick duck back (before 03.12.2026 down on the spot; DevJunior: "se agacha cuando no
        // debe de hacer eso en un enfrentamiento")
        static const int kRoll[4] = {kForward, kBackDuck, kLeft, kRight};
        kind = kRoll[side];
    } else if (still) {
        kind = kBackDuck;
    } else {
        kind = kForward;
        face = way;  // a roll the way he is pushed
    }
    unsigned last = 0, cancel = 0, safe = 0;
    // (11.12.2026, DevJunior: "necesito cambiar la animación de cuando se rueda … una donde se lanzaba por el aire y
    // rodaba en el suelo … para un escape rápido") the dive roll (move.dat 0xFC) in the forward roll's place, when the
    // pack has it
    // (22.12.2026) RE6's dive in its place while he runs, any of its four ways
    void* mot = 0;
    f32 foeWay = 0.0f;
    if (!hurt && flipFoe(pl, still, way, &foeWay) && (mot = re4_move_dodge(kBackflip, &last, &cancel, &safe)) != 0) {
        if (last >= kFlipLast) {
            last = kFlipLast, cancel = kFlipCancel, safe = kFlipSafe;
            kind = kBackflip;
            face = pl->ang.y;
            gSlipYaw = foeWay;
        } else {
            mot = 0;  // another clip than the remake's
        }
    }
    const int slip = hurt || mot ? -1 : slipFor(pl, still, side, way, running, &mot, &last, &cancel, &safe);
    if (slip >= 0) {
        kind = slip;
        face = pl->ang.y;
    }
    if (!mot && !hurt && !still && running && (kind == kForward || kind == kLeft || kind == kRight) &&
        (mot = diveClip(side, &last, &cancel, &safe)) != 0) {
        kind = kDiveF + side;
        face = side == 0 && !aiming ? way : pl->ang.y;
    }
    if (!mot && kind == kForward && re4_move_dodge(kDive, &last, &cancel, &safe)) {
        kind = kDive;
    }
    if (!mot) {
        mot = re4_move_dodge(kind, &last, &cancel, &safe);
    }
    if (!mot && kind >= kStepF && kind != kDive) {
        // a pack without the steps: the rolls of before
        static const int kRoll[4] = {kForward, kBackDuck, kLeft, kRight};
        kind = aiming || still ? kRoll[side] : kForward;
        face = aiming || still ? pl->ang.y : way;
        if (kind == kForward && re4_move_dodge(kDive, &last, &cancel, &safe)) {
            kind = kDive;
        }
        mot = re4_move_dodge(kind, &last, &cancel, &safe);
    }
    if (!mot && kind != kBackDuck) {
        kind = kBackDuck;  // a pack with only some of them
        face = pl->ang.y;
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
    gFromAim = aiming;
    gPace = kPace * re4_move_tune(4);
    if (re4_net_together()) {
        gPace *= kNetPace;
        gBlurFrames = 8.0f;
        gBlurTop = 0.35f;
        gBlurAt = pG->Frame_cnt;
    }
    pl->ang.y = face;
    SetPlDamage(0, plDodge);
    if (run) {
        Key.trg &= ~(u64) kRun;  // the press is the dodge's, not a run's or the camera's
        Key.on &= ~(u64) kRun;
    }
    gSinceRun = 1000;
    gDodges++;
    re4_challenge_dodge(gKind, (int) ((f32) gCancel / gPace));
    if (gSaid < 12 || gDodges % 50 == 0) {
        gSaid++;
        re4_log("dodge %u: %s (%s; %u frames, cut short from %u, not hurt to %u)", gDodges, kName[kind],
                hurt ? "out of a hit's reaction" : press ? "the dodge key" : aiming ? "aiming, the run key"
                                                                                    : "the run key twice", last, cancel,
                safe);
    }
}

// Patch 0971 (em10.cpp em10_R0_Move, every Ganado's frame of normal life): the kick prompt's action
void re4_ganado_kick_action(void* action)
{
    gKickAction = action;
}

// runtime/aim_options.cpp (any thread): the app's dodge key tapped
// The runtime test: when that key wants a second press; 0, else what is wrong
int re4_dodge_twice_probe(void)
{
    int bad = 0;
    bad |= !firstOfTwo(true, false, false, 0, 1000) || firstOfTwo(true, false, false, 0, 8) ? 1 : 0;   // running: the second
    bad |= firstOfTwo(true, false, false, 1000, 1000) || firstOfTwo(true, true, false, 0, 1000) ? 2 : 0;  // standing, aiming: at once
    bad |= firstOfTwo(true, false, true, 0, 1000) || firstOfTwo(false, false, false, 0, 1000) ? 4 : 0;    // hurt; the touch's own button
    return bad;
}

// runtime/aim_options.cpp (any thread): the app's mapping has a dodge key of its own
void re4_dodge_key(int on)
{
    gAppKey.store(on ? 1 : 0);
}

void re4_dodge_press(void)
{
    // (DevJunior, 18.12.2026, report salirbinoculares-nobotonB: with the remake's layout B is the dodge key, the game's
    // B (its cancel) the run key R1, so B did not lower the binoculars of r101) in the binoculars and the scope the
    // key is the game's B
    if (pG && (StaFlagChk(pG, STA_BINOCULAR) || StaFlagChk(pG, STA_SCOPE_CAMERA) ||
               (pPL && pPL->stat.check(cPlayer::F_BINOCULAR)))) {
        re4_pad_press(0x0200);
        static int said;
        if (said++ < 3) {
            re4_log("dodge: the dodge key as B (the binoculars or the scope up)");
        }
        return;
    }
    gPress.store(true);
}

// 1 while Leon dodges (runtime/follow_cam.cpp: the camera follows him faster)
int re4_dodge_active(void)
{
    cPlayer* pl = pPL;
    return pl && gKind >= 0 && pl->r_no_0 == 4 && Pl_func_tbl[4] == plDodge;
}

// Patch 0968 (game/em_sub.cpp EmAtkHitCk2): an enemy's blow (its sphere at `pos`, `radius`) Leon's unhurt time let
// through; inside the dodge's unhurt part and reaching him: a perfect dodge
void re4_dodge_through(const Vec* pos, f32 radius)
{
    cPlayer* pl = pPL;
    if (!pos || !pl || !pG || gPerfect || !re4_dodge_active() || gFrame >= gSafe) {
        return;
    }
    const cParts* part = pl->getPartsPtr(0);
    if (!part) {
        return;
    }
    const Vec& hips = part->world;
    const f32 dx = pos->x - hips.x, dy = pos->y - hips.y, dz = pos->z - hips.z;
    const f32 reach = radius + kReach;
    // the body from the feet to over the head: the blow's height against the hips' within a metre
    if (dx * dx + dz * dz > reach * reach || dy > 1000.0f + radius || dy < -1000.0f - radius) {
        return;
    }
    gPerfect = true;
    gPerfects++;
    re4_achv_mod(1, 0);
    gBlurFrames = re4_follow_cam_dodge_blur();
    gBlurTop = 1.0f;
    if (re4_net_together()) {
        gBurst = true;
        gBlurTop = 0.6f;
    }
    gBlurAt = pG->Frame_cnt;
    const int bullet = (int) re4_move_tune(8);
    if (bullet > 0 && gBullet <= 0) {
        gBullet = bullet;
        gCounterReady = true;
        gBullets++;
        // the Ganado is looked for at Leon's next input (not inside his own attack's routine, which called here)
        gTargetAt = *pos;
        gTargetDue = true;
        if (gSaid < 24 || gBullets % 50 == 0) {
            gSaid++;
            re4_log("dodge: bullet time %u, %d frames%s (the knife key: the counter kick)", gBullets, bullet,
                    gFromAim ? ", aiming" : "");
        }
    }
    if (gSaid < 12 || gPerfects % 50 == 0) {
        gSaid++;
        re4_log("dodge: a perfect %s (a blow %.0f mm off on frame %u of %u unhurt): blur %.0f frames", kName[gKind],
                (double) sqrtf(dx * dx + dz * dz), gFrame, gSafe, (double) gBlurFrames);
    }
}

// runtime/dof.cpp: the perfect dodge's blur now, 1 at its start down to 0 (none)
float re4_dodge_blur(void)
{
    if (!pG || !(gBlurFrames > 0.0f)) {
        return 0.0f;
    }
    const f32 t = (f32) (u32) (pG->Frame_cnt - gBlurAt) / gBlurFrames;
    if (t >= 1.0f) {
        gBlurFrames = 0.0f;
        return 0.0f;
    }
    return gBlurTop * (1.0f - t * t);
}

}  // extern "C"
