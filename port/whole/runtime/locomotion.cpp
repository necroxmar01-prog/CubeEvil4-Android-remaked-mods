// Leon's movements of the 2023 remake (wish of DevJunior, 13.11.2026: "remaster Leon's movements"; phase 1: stand, walk,
// run, walk back). Compiled with the game's flags into libre4_main (re4_gamehooks_obj). The app's "Remake movement"
// (the third aim word's bit 14, on by default) switches it; it needs a mod pack's melee/move.dat
// (port/tools/re9_finisher_pack.py --move: one seamless cycle of each movement from the PC mod's cha0_general).
//
// Patch 0923 (pl_wep.cpp cPlayer::weaponInit, after the weapon's module filled the motion table m_MotTbl) asks
// re4_move_table: with bare hands (weapon 0, the quick slots' "weapon put away"), a handgun (em_sub.cpp HandgunCk) or a
// grenade the
// table's stand (0 / 1), walk (2 / 3), run (6 / 7) and back step (8 / 9) take the remake's motion and a sequence made
// here, in the hurt pairs (life under two thirds: m_MotTbl 0x5F..) too. The remake's motions are unarmed ones: with a
// rifle or shotgun in both hands the game's own stay, their legs the remake's (heavyLegs); the turns in place and
// everything else stay the game's.
// The game's speed stays: per movement the game's own motion tells how far Leon goes a frame (its root joint, kind 1,
// over its sequence's frames); the remake's cycle is played faster or slower by the square root of the ratio (its
// sequence maps frames in 10.6 fixed point; at most kTimeMin..kTimeMax) and its root motion scaled by the rest, so the
// feet slide as little as the game's pace allows. The footstep sounds are the game's own two of that movement, on the
// frames the remake's feet strike.
//
// The transitions (wish of DevJunior, 16.11.2026: "starts, stops and turns as in the remake"; Leon still turns his body
// to where he goes): move.dat's clips (codes 0x80..0x87 in its table) play between the game's own motions. A frame
// hook (before the routines) sees the game set a movement's motion and puts the remake's clip first: setting off
// into a walk or a run from standing, stopping into the stand from a walk or a run; when a clip ends the movement's
// loop follows (hokan kLoopHokan). With "Free movement" (runtime/free_move.cpp asks re4_move_turn before it turns
// Leon toward the stick) a stick pointing back (beyond kTurnStart) turns him about with the remake's turn: running,
// the jog's 180-degree turn, standing, the turn in place; their root turn (joint kind 0x40) turns Leon, free_move
// leaves his heading alone meanwhile. The clips play at their loop's pace (the walk's or the run's speed and root
// scale; the turns kTurnSpeed); any routine change of the game cuts them (its own motion replaces the clip).
//
// Crouching (Mods, 03.12.2026, DevJunior: "para complementar el sistema de sigilo, falta el estado agachado y que se
// pueda mover con el"; his button: B, as the remake, in the app's remake layout; R3 tapped without a mapping): the
// app's crouch key (re4_move_crouch_press) toggles a state. Crouched, the table's stand and walk (and their hurt pairs)
// take the remake's crouched stand and walk (move.dat 0xA4 / 0xA5, port/tools/crouch_moves.py), the walk at
// kCrouchPace of the game's walk; going down and getting up standing play the remake's switch (0xA6 / 0xA7), moving
// the motions blend. Running, aiming, the knife, a dodge, a hit or an event get him up (the state ends); stealth
// (runtime/finisher.cpp re4_stealth_unheard) hears him less (re4_move_crouched).
#include "shop_file.h"
#include "types.h"
#include "global.h"
#include "main.h"
#include "dvd.h"
#include "re4_runtime.h"
#include "player.h"
#include "motion.h"
#include "em.h"
#include "em_sub.h"
#include "pl_wep.h"
#include "item.h"
#include "snd.h"

#include <atomic>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" void* re4_fists_clip(const char* name, unsigned* last, unsigned* safe, unsigned* cancel);  // fists.cpp
extern "C" int re4_move_holds(void);
extern "C" unsigned re4_pad_frame(void);  // runtime/pad.cpp
extern "C" void re4_log(const char* fmt, ...);
extern "C" void re4_add_play_hook(void (*hook)(unsigned));  // core_bridge.cpp: not while a room is torn down
extern "C" void* re4_mod_motions_place(int slot, unsigned long size, const char* what);  // runtime/mod_place.cpp
extern "C" unsigned re4_mod_try(void);  // runtime/mod_place.cpp: the number of the room, a pack not read is tried again in the next
extern "C" const char* re4_mod_move_path(void);              // runtime/dvd.cpp
extern "C" int re4_free_move_on(void);                       // runtime/aim_options.cpp
extern "C" int re4_cover_peek(void* pl);                       // runtime/cover.cpp
extern "C" int re4_cover_return(void* pl, int aims, int free, int ends);
extern "C" float re4_move_tune(int i);                       // runtime/follow_cam.cpp: camera.cfg [move]
extern "C" int re4_move_tune_version(void);
extern cPlayer* pPL;
extern "C" int re4_shells_test(void* pl, void* gun, int level, int need, int* in, float* most);  // runtime/shells.cpp

extern "C" int re4_plays_hunk(void);
extern "C" int re4_plays_as_leon(void);  // runtime/cheats.cpp: Leon, or HUNK in the story (his skeleton and motions)
namespace {

const int kMoves = 4;
const int kSlots[kMoves] = {0, 2, 6, 8};  // m_MotTbl: stand, walk, run, back step (the sequence in the next slot)
// their hurt pairs (cPlayer::motionSet takes them while dmMotCk() is 0: life under two thirds; wish of DevJunior,
// 18.11.2026: "the movement animations do not work when hurt"): the same remake motions
const int kHurt[kMoves] = {0x5F, 0x61, 0x65, 0x63};
const char* const kNames[kMoves] = {"stand", "walk", "run", "back step"};
// The head's turn toward an enemy (cPlNeck) blends the body with the game's own "looking right / left" variant of the
// stand, the walk and the run (m_MotTbl 0x3F / 0x39 / 0x41 and the next slot): two different walks mixed, out of step
// (device report 13.11.2026: the walk hitched and repeated). With the remake's motion in a slot its variants are
// taken out (cPlNeck::init leaves invalid ones alone) and the blend's rate held at zero.
const int kNeck[kMoves] = {0x3F, 0x39, 0x41, 0};
const f32 kTimeMin = 0.75f, kTimeMax = 1.35f;
// RE6's walk with bare hands (his film of 28.12.2026: "a veces van aceleradas o el ritmo es muy rápido al caminar"): played at
// 0.97, but its steps are shorter than the remake's, so the game's walk of 58 mm a frame took 128 of them a minute, 103 with
// a gun. A calmer walk, and its clip slowed by all of the difference (the feet do not slide): 110 a minute
const f32 kBarePace = 0.88f;
const unsigned kMaxBytes = 0x300000;  // (pack v23 with the shotgun: 0.5 MB, one over the 0x80000 before 23.11.2026)
const int kSeqMax = 255;
const u32 kEntries = 208;  // move.dat's entries (96 until 21.12.2026: the whole shotgun made 101, 176 until 26.12.2026)

const int kStepsMax = 24;

struct Move {
    u8* mot;        // the remake's motion (0 none)
    u8 flags;       // 1: matched to the game's speed
    u16 last;       // its last frame (the first pose again)
    u16 foot[2];    // the frames the right and the left foot strike (0xFFFF none)
    u8 nSteps;      // every footstep (move.dat's "STK1": frame, 0x4000 the left foot; 0 none: foot[] only)
    u16 steps[kStepsMax];
    u8 se[2];       // the game's footstep sounds of this movement (right, left) as fit() found them
    f32 scale;      // the scale its root motion has now
    f32 time;       // its playing speed (1: the remake's own)
    void* orig;     // the game's motion and sequence it stands in for now
    void* origSeq;
    void* origH;    // and the hurt pair's (kHurt)
    void* origHSeq;
    void* neck[2];  // the game's looking variants taken out
    bool neckOut;
    u16 seq[2 + 2 * (kSeqMax + 1)];
};

std::atomic<int> gOn(-1);  // the app's switch; -1 none sent yet (the PC: RE4_REMAKE_MOVE, else on)
char gLoaded[1600];
u8* gPlace;
Move gMove[kMoves];
int gCount;
// the transitions' clips: 0 / 1 setting off into / stopping from a walk, 2 / 3 a run, 4 / 5 the run's turn about to the
// left / right, 6 / 7 the turn about standing (move.dat codes 0x80 + i)
// 8..11 the sprint: its loop, setting off into it from standing, stopping from it, going into it from the jog
// 12..15 the side steps while aiming (Mods, 21.11.2026): walking left, right, forward-left, back-right (re4_move_strafe)
const int kClips = 16;
const char* const kClipNames[kClips] = {"walk start",   "walk stop",      "run start",  "run stop",
                                        "run turn left", "run turn right", "turn left",  "turn right",
                                        "sprint",        "sprint start",   "sprint stop", "sprint from the jog",
                                        "side step left", "side step right", "side step forward-left",
                                        "side step back-right"};
// The sprint (wish of DevJunior, 17.11.2026: "jog with the stick, really run with the run button, as the remake"):
// with the remake's movements and Free movement the stick walks; the left stick pressed (L3, the app's "Jog" action,
// a toggling bit of the aim words: re4_move_jog_press) while he walks makes him jog (the game's run routine: the
// remake's jog) until he stops or L3 is pressed again (device report 18.11.2026: "to jog you press the left stick while
// walking"; until then the stick pushed beyond 0.6 jogged: a stick near it switched walk and run back and forth, the
// run looked cut and Leon went forward and back); the run key sprints (its dash, its own start, stop and the way into
// it from the jog). aim_options.cpp re4_run_held asks re4_move_sprint.
// The jog at kJogPace of the game's run (device report 18.11.2026: "lower the speed by at least 10 %": the jog 140 a frame
// then, the sprint 1.1 times its pace, its own strides 1.2 times as long: 180); the sprint at the jog's pace and its own
// longer strides (about 143 a frame, the game's run); (Mods, 21.11.2026, DevJunior: "lower the running speed by 5 %")
// the sprint played 5 % slower: about 136 a frame; (Mods, 1.12.2026, DevJunior: "increase the running speed by 3 %") 3 %
// faster again: 0.95 * 1.03, about 140 a frame
const f32 kJogPace = 0.85f;
const f32 kSprintSpeed = 0.9785f;
const f32 kLongStart = 0.84f;  // the other set's start scaled as its loop (0.92), played at its pace (0.91)
const f32 kRunStart = 133.6f, kSprintStart = 158.9f;  // the remake's starts, mm a frame; RE6's go 74 and 91
const f32 kShortStart = 110.0f;  // below it a start is one of RE6's
// (DevJunior, 23.12.2026: "cambia la animación de correr con pistola y sin arma por la de re6") the sprint's way a frame
// against the jog's of its set: the remake's 1.2, the long guns' too; RE6's over the remake's jog 1.23, played so much slower
const f32 kSprintWay = 1.2f;
bool gSprintKey;  // the run key held (the sprint)
int gDodgeCarry;  // frames out of a dodge on the move (re4_move_carry): no start or stop clip
std::atomic<int> gJogPresses(0);  // L3 presses not yet seen (any thread)
bool gJog;                        // he jogs (L3 while walking)
int gJogIdle;                     // frames he has stood (gJog ends after kJogIdle)
const int kJogIdle = 6;
Move gClip[kClips];
// (Mods, 21.11.2026) Leon's own weapon motions of the remake: the shotgun's reload per level (move.dat codes 0x90 +
// level; re4_move_reload, patch 0944)
u8* gReload[3];
u16 gReloadLast[3];
// (Mods, 25.11.2026, DevJunior: "the other weapons' animations", handguns first) the handguns' reload per level in two
// sets of lengths (move.dat 0xB0 + level: 52/45/28 frames, wep01/02/04; 0xB4 + level: 56/47/29, wep06), taken by the
// game motion's own length (pl_handgun.cpp wep02_r2_reload, patch 0955)
u8* gHgReload[2][3];
u16 gHgReloadLast[2][3];
// (Mods, 26.12.2026, DevJunior: the RE9 reloads) the same with rounds left in the gun (rows 0xB3 / 0xB7, flags = level),
// and beside each the magazine's way (flags 16 + 4 * kind + level; kind 0 from empty, 1 rounds left; runtime/mag_hand.cpp)
u8* gHgTactical[2][3];
u8* gHgMagazine[2][2][3];  // set, kind, level
// (Mods, 29.11.2026, DevJunior: "the submachine gun's and the sniper's animations") the long guns' reload per level:
// set 0 the TMP (move.dat 0xD0 + level, pl_machine.cpp wep11_r2_reload, patch 0961), 1 the bolt-action rifle (0xD4 +
// level, weapon_no 9), 2 the semi-automatic rifle (0xD8 + level, weapon_no 0xA; pl_rifle.cpp wep09_r2_reload, patch
// 0962); re4_move_long_reload, taken only for a game motion as long as the one each was made for
u8* gLongReload[3][3];
u16 gLongReloadLast[3][3];
// (Mods, 26.11.2026, DevJunior: "the Remake's weapon animations") the handguns' aim idle and fire, down / level / up
// (pl_handgun.cpp mot3: PL_ARC 0x26..0x28, 0x29..0x2B), the remake's body with the game's arms: set 0 (move.dat 0xB8 +
// k aim, 0xBC + k fire; wep01..04, 38: fire 21 frames), set 1 (0xC0 + k, 0xC4 + k; wep05, 06: fire 23); re4_move_hg_pose,
// patch 0956
// (20.12.2026, video 129641 of DevJunior: "sigue habiendo un reacomodo en el cuerpo y en los brazos") k = 3: the draw
// (aim half: WEP 0x22, wep02_r3_ready00; move.dat 0xBB / 0xC3) that ends in the remake's aim, and the lowering (fire
// half: WEP 0x24, wepDown; 0xBF / 0xC7) that starts in it, so neither jumps between the game's body and the remake's
u8* gHgPose[2][2][4];      // set, 0 aim / 1 fire, k (3: the draw / the lowering)
u16 gHgPoseLast[2][2][4];
// (Mods, 13.12.2026, DevJunior: "que cuando tenga la tmp siempre apunte como en la imagen y no desde la cadera ... dentro
// del paquete de animaciones") the TMP's aim down / level / up (pl_machine.cpp mot3: WEP 0x1B / 0x1F / 0x21, fired from
// 0x1C / 0x20 / 0x22) before the chest with both hands: move.dat 0xDC + k (port/tools/tmp_aim_rows.py); re4_move_tmp_aim,
// patch 0983. (14.12.2026, video 125851: "sigue haciendo el paso de la animación, no pasa directo a apuntado") 0xDF:
// the draw (WEP 0x1A, wep11_r3_ready00) into that aim, k = 3 (a row 0x70 of the Studio did not take: its checksum
// missed the archive the game reads); (video 125869: "al dejar de apuntar sigue usando la cadera") 0xDB: the lowering
// (WEP 0x1D, wep11_r2_down) from it, k = 4
u8* gTmpAim[8];  // (22.12.2026) 5..7: 0xFD..0xFF, the shots over 0xDC..0xDE (the remake's recoil)
// (Mods, 13.12.2026, DevJunior: "no puedo editar las animaciones de las demás armas … y falta las poses idle de las
// armas") any weapon's draw / aim / fire pose as the Studio edited it: move.dat rows 0x70 (+6 / +8 the FNV-1a checksum
// of the weapon archive's motion's first 256 bytes it stands for, +1 the pose, +10 the archive's number); cMot3::set
// asks re4_move_wep_pose for each motion it blends (patch 0984)
struct WepPose {
    u32 sum;
    u8* mot;
};
const int kWepPoses = 96;
WepPose gWepPose[kWepPoses];
int gWepPoses;
// (Mods, 23.11.2026) the shotgun's three aim poses (move.dat codes 0x94..0x96 for the game's WEP entries 0x16, 0x1C,
// 0x1E: PL_ARC 0x1A, 0x20, 0x22 of wep07_r3_set00 / fire00), the remake's hold loop with the gun on the game's line;
// re4_move_aim, patch 0950
// (21.12.2026, DevJunior, picture 129949: "quiero que sean muy similares ... la escopeta no la toma bien") all of it
// together now, the remake's body with the gun's butt in the shoulder's hollow (port/tools/shotgun_full_body.py): 3..5
// the shots (0x9C..0x9E for WEP 0x1E, 0x21, 0x23), 6 the draw (0x97, WEP 0x18), 7 the lowering (0x9F, WEP 0x1F); patch
// 0998. A shotgun of the disc has motions of kAimDisc frames; a modded gun with motions of its own, made for its stock,
// has them one frame off and keeps them
const int kAims = 8;
u8* gAim[kAims];
const u16 kAimDisc[kAims] = {60, 60, 60, 45, 45, 45, 11, 16};
const int kAimWep[kAims] = {0x1A, 0x20, 0x22, 0x1E, 0x21, 0x23, 0x18, 0x1F};
// (Mods, 23.11.2026) the remake's way of carrying the shotgun on the move: its arm layer over the stand, walk, jog and
// back step (move.dat 0x98 + k, k as gMove, the same frames as gMove[k]); heavyUpper plays them on the upper body in
// place of the game's own while the shotgun is out
Move gCarry[kMoves];
// (Mods, 29.11.2026, DevJunior, device video 120668: "he does not run as in the remake with the TMP or the sniper") the
// same carry for the TMP (set 0, weapon_no 0xB), the bolt-action rifle (1, 9) and the semi-automatic rifle (2, 0xA),
// each gun as the game holds it: move.dat 0xE0 + 4 * set + k, the frames of gMove[k]
Move gLongCarry[3][kMoves];
// (Mods, 02.12.2026, DevJunior: "the dodge at any time") the remake's escapes (the PC mod Dodge Roll's clips; move.dat
// 0xF0 + k, port/tools/dodge_moves.py): the motion, its last frame, the frame from which another action may cut it
// short and the last frame he cannot be hurt (the row's two u16 after the frames); re4_move_dodge, runtime/dodge.cpp
struct Dodge {
    u8* mot;
    u16 last, cancel, safe;
};
// (03.12.2026) and the remake's light steps (cha0_general 0330..0333; move.dat 0xF8 + k - 8, k 8..11: forward, back,
// left, right), dodge.cpp's default
// (11.12.2026) and the dive roll (cha0_general 0372_window_Jumpout, the PC mod "Dodge Roll and Sprint"'s roll; 0xFC,
// k 12): dodge.cpp plays it in the forward roll's place
const int kDodges = 13;
Dodge gDodge[kDodges];
// (Mods, 26.11.2026, DevJunior: "while the pistol is equipped, the classic stance with the remake's torso, hips and
// legs") the handguns' high ready (the "Classic Stance" mod's pose: cha0_wp4000M arm_1 held at its frame 60, the gun
// up before the chest) as an arm layer over the stand, walk, jog and back step (move.dat 0xC8 + k, the frames of
// gMove[k]); heavyUpper plays it on the arms while a handgun is out and not aimed
Move gPistolCarry[kMoves];
// HUNK's own way with a handgun (move.dat 0x74 + k, port/tools/hunk_pack.py, 25.12.2026): low at his side, the other arm free
Move gHunkCarry[kMoves];
// (DevJunior, 28.12.2026: "quisiera sus animaciones de danado / poca vida [RE6] donde caminan esteticamente, se ven
// geniales incluso con armas largas ... solo afecta si caminan o trotan e incluso sin arma, pero no tocan las de correr")
// hurt (dmMotCk: under two thirds of his life) as in RE6 (move.dat 0x71, second byte set * 4 + k, port/tools/re6_hurt_walk.py): from the waist up over the
// movement that plays; the sets: bare hands, a handgun, a long gun
Move gHurtWalk[3][kMoves];
const Move* gHurtSet;  // RE6's one, 0 the game's (as it was while he was hurt: a weapon change fades that one out)
// (the same day: "tambien quiero la animacion de caminata de re6 que usa para no estar herido cuando no tiene arma") RE6's
// walk with nothing in his hands, its start and stop (move.dat 0x78..0x7A, port/tools/re6_bare_walk.py): while Leon holds
// no weapon they lie in gMove[1], gClip[0] and gClip[1], and those of the other set here (swapBare)
// (DevJunior, 31.12.2026: "falta modificar las animaciones con las nuevas, las de caminar e idle tanto sin arma como con las
// pistolas") his stand and back step too (0x7B, 0x72), and with a handgun the same ones, RE6's low hold of it in both hands
// over them from the waist up (0x7C + k; port/tools/re6_stand_walk.py). A pack without them: as before
const int kBare = 5;
const u8 kBareCode[kBare] = {0x78, 0x79, 0x7A, 0x7B, 0x72};
Move gBare[kBare];
bool gBareOn;
bool gLowSet;  // the pack has all of them
Move gLowCarry[kMoves];
const int kIdles = 3;
u8* gIdle[kIdles];  // his long idles with a handgun (0x35 id_pb, 0x36 id_p1, 0x37 id_p2; port/tools/re6_long_idle.py)
u16 gIdleLast[kIdles];
int bareRow(u8 code)
{
    for (int i = 0; i < kBare; i++) {
        if (kBareCode[i] == code) {
            return i;
        }
    }
    return -1;
}
const Move* handgunCarry()
{
    if (gBareOn && gLowSet) {
        return gLowCarry;
    }
    return gHunkCarry[0].mot && re4_plays_hunk() ? gHunkCarry : gPistolCarry;
}
// (Mods, 21.11.2026, DevJunior: "add the animation of taking objects") the remake's hand reaching for an item, on the
// upper body (move.dat codes 0xA0 on the move, 0xA1 standing for a low item, 0xA2 at a table's height; re4_move_pickup)
Move gPick[3];
// (Mods, 04.12.2026, DevJunior: "falta aplicar las animaciones cuando utiliza granadas") the remake's hand grenade
// (port/tools/grenade_moves.py): move.dat 0xA8 the draw, 0xA9..0xAB the aim down / level / up, 0xAC the throw;
// re4_move_grenade (patch 0972, wep/pl_grenade.cpp) gives them for the game's grenade motions
u8* gGren[6];  // (23.12.2026) 5: 0xAD, lowered again
u16 gGrenLast[6];
int gPickNow = -1;     // the one playing, -1 none
f32 gPickFrame;        // its frame
// its frames per game frame: the taking is over within kPickFrames game frames, never slower than kPickLeast (DevJunior,
// 23.12.2026: "aumenta la velocidad con la que recoges con las animaciones que sean algo lentas"; 0.85 for all before)
const f32 kPickFrames = 24.0f;
const f32 kPickLeast = 1.1f;
f32 gPickSpeed = kPickLeast;
const f32 kPickFade = 4.0f;    // frames its share takes in and out
int gPlaying = -1;     // the clip Leon plays (-1 none)
Move gGlance;     // a look about or a long idle of the stand (glance)
bool gGlancing;
int gWasMoving = 0;    // the movement he was in (1 walk, 3 run; 0 none): the stop's clip
// a start cut by a few frames of standing (DevJunior, report 74ffab72, 21.12.2026: "un ligero frame que hace que se
// mueva hacia atrás y hacia delante al ir caminando"; the walk start 0x80 cut at its frame ~19 by one frame of the
// stand, then begun again at frame 0: he stopped for three frames and swung back): the clip, its frame, frames since
int gCutClip = -1;
f32 gCutFrame = 0.0f;
int gCutAge = 99;
f32 gClipFrame = 0.0f;  // the frame of the clip playing, last seen
const f32 kTurnStart = 2.4f;   // radians the stick points away from him for a turn about (about 140 degrees)
// the turns' speed against the remake's own (its 0.9 / 1.5 s too slow beside the game; 1.35 before 03.12.2026,
// DevJunior: "los giros tardan mucho en reponerse quitando la sensación de movimiento fluido")
// (1.8 on 03.12.2026, then 1.5 the same day, DevJunior: "aceleraste demasiado las animaciones"; camera.cfg [move] turn
// scales it, CubeEvil4 Studio's Camera page)
const f32 kTurnSpeed = 1.5f;
// the turn in place standing (Mods, 19.11.2026, DevJunior: "standing among enemies the turn on the spot is slow, it
// left me exposed"): faster still (2.1 before 03.12.2026)
const f32 kTurnInPlace = 2.3f;  // 2.6 on 03.12.2026 morning
// a turn about left for the walk or the run once this share of it is played (its root has turned by then; the rest
// is the remake's settling back into its stride), the loop blending in over kLoopHokan
const f32 kTurnLeave = 0.5f;  // the root turn is done by 43 % (run) and 40 % (standing) of the clips
const int kClipHokan = 5;      // frames a clip blends in
const int kLoopHokan = 6;      // frames the loop after it blends in
// (Mods, 21.11.2026, DevJunior: "the change from jog to run and from walk to run smooth, for the eye, but without it
// getting slow") into the sprint while moving and out of it: the loop at the frame with the same foot forward, its pose
// blended over kSprintBlend frames and its speed too (Mot_attr 0x400: MotionMoveCore blends the step from the last
// motion's), from the first frame on: no waiting, no foot that jumps
const int kSprintBlend = 8;
// (DevJunior, 22.12.2026: "quería cambiar la animación de correr con las armas largas para usar la animación de re6 y también la
// de caminar") a second set of movements, RE6's with a long gun (move.dat 0x10.. / 0x20.. / 0x2C.., port/tools/
// re6_long_gun_moves.py): while a long gun other than the TMP is out it lies in gMove / gClip / gCarry / gLongCarry[2] and
// the other weapons' set here (chooseSet, before the table is made)
struct MoveSet {
    Move move[kMoves], clip[kClips], carry[2][kMoves];  // carry: 0 the shotgun's arms, 1 the semi-automatic rifle's
};
MoveSet gOther;
bool gLongSet;   // the long guns' set is the one in use
bool gHasLong;   // the pack has one
int gPassing = -1;  // the movement he was in as the sets changed
// (the same day: "la recarga especial debe de ser con todas las skins de escopeta no tendrán animación propia todavía") the
// shotgun's handling of port/tools/shotgun_tactical.py for the gun whatever its skin: move.dat 0x40 + k, the motion for the
// weapon archive's entry kTacFirst + k (Leon's and the gun's); the archive's table points to them while they are there
const int kTac = 0x1B, kTacFirst = 0x14;
u8* gTac[kTac];
void* gTacArc;          // the archive whose table points here (0 none)
u32 gTacWas[kTac];

int gApplied = -1;         // what the table holds: 1 the remake's, 0 the game's, -1 unknown
// crouching (see the head): 0 the stand, 1 the walk (as gMove[0] / [1]); the switches down and up
Move gCrouchMv[2];
Move gCrouchClip[2];
const char* const kCrouchNames[2] = {"crouched stand", "crouched walk"};
const char* const kCrouchClipNames[2] = {"going down", "getting up"};
const f32 kCrouchPace = 0.8f;    // the crouched walk's speed against the game's walk (0.55 until 18.12.2026: "va algo lento")
const int kCrouchHokan = 8;      // frames the crouched loops blend in and out on the move
bool gCrouched;
int gCrouchClipNow = -1;         // the switch playing (-1 none)
std::atomic<int> gCrouchPresses(0);  // the app's presses not yet seen (any thread)

u32 be32At(const u8* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

u16 be16At(const u8* p)
{
    return (u16) (p[0] << 8 | p[1]);
}

u16 get16(const u8* p)
{
    u16 v;
    memcpy(&v, p, 2);
    return v;
}

f32 keyF32(const u8* p)
{
    const u32 u = be32At(p);
    f32 v;
    memcpy(&v, &u, 4);
    return v;
}

void putKeyF32(u8* p, f32 v)
{
    u32 u;
    memcpy(&u, &v, 4);
    p[0] = (u8) (u >> 24), p[1] = (u8) (u >> 16), p[2] = (u8) (u >> 8), p[3] = (u8) u;
}

int keyBytes(int fmt)
{
    static const int kBytes[16] = {12, 8, 6, 0, 10, 6, 4, 0, 9, 5, 3, 0, 0, 0, 0, 4};
    return kBytes[fmt & 15];
}

bool on()
{
    int v = gOn.load();
    if (v < 0) {
        const char* env = getenv("RE4_REMAKE_MOVE");
        v = env ? atoi(env) != 0 : 1;
    }
    return v != 0;
}

// The root position's curve of a converted motion (its joint of kind 1: three axes of u16 count, u16 frames, keys whose
// values stay big-endian), 0 without one; the offsets are relative until the game first plays the motion
u8* rootCurve(u8* m, int* fmt)
{
    const unsigned n = m[2];
    const u32 table = (3 + n * 3 + 3) & ~3u;
    for (unsigned j = 0; j < n; j++) {
        const u16 kind = get16(m + 3 + j * 2);
        if ((kind & 0xFF) != 1) {
            continue;
        }
        u32 off;
        memcpy(&off, m + table + 4 + j * 4, 4);
        *fmt = kind >> 12;
        return (s32) off >= 0 ? m + off : (u8*) (unsigned long) off;
    }
    return 0;
}

// How far the root goes over the motion on the floor (x, z: the last key against the first); false when it cannot be read
bool travel(u8* m, f32* dx, f32* dz)
{
    int fmt = 0;
    u8* p = m ? rootCurve(m, &fmt) : 0;
    if (!p || fmt > 2) {
        return false;
    }
    f32 d[3] = {0.0f, 0.0f, 0.0f};
    for (int axis = 0; axis < 3; axis++) {
        const unsigned count = get16(p);
        if (count == 0 || count > 0x400) {
            return false;
        }
        const u8* keys = p + 2 + count * 2;
        d[axis] = keyF32(keys + (count - 1) * keyBytes(fmt)) - keyF32(keys);
        p = (u8*) keys + count * keyBytes(fmt);
    }
    *dx = d[0], *dz = d[2];
    return d[0] == d[0] && d[2] == d[2] && fabsf(d[0]) < 100000.0f && fabsf(d[2]) < 100000.0f;
}

// The remake's root motion (ours: f32 keys with f32 slopes) scaled on the floor
void scaleRoot(Move& mv, f32 to)
{
    int fmt = 0;
    u8* p = rootCurve(mv.mot, &fmt);
    if (!p || fmt != 0 || mv.scale <= 0.0f || to <= 0.0f || to == mv.scale) {
        return;
    }
    const f32 k = to / mv.scale;
    for (int axis = 0; axis < 3; axis++) {
        const unsigned count = get16(p);
        u8* keys = p + 2 + count * 2;
        if (axis != 1) {
            for (unsigned i = 0; i < count * 3; i++) {
                putKeyF32(keys + i * 4, keyF32(keys + i * 4) * k);
            }
        }
        p = keys + count * 12;
    }
    mv.scale = to;
}

// The place of a row of the long guns' set (0 none)
Move* longRow(MoveSet& s, u8 code)
{
    for (int k = 0; k < kMoves; k++) {
        if (code == 0x10 + kSlots[k]) {
            return &s.move[k];
        }
    }
    if (code >= 0x20 && code < 0x2C) {
        return &s.clip[code - 0x20];
    }
    return code >= 0x2C && code < 0x34 ? &s.carry[(code - 0x2C) / kMoves][(code - 0x2C) % kMoves] : 0;
}

// A layer's sequence: a key a frame
void plainSeq(Move& m)
{
    memset(m.seq, 0, sizeof(m.seq));
    m.seq[0] = m.last;
    SEQUENCE_DATA* key = (SEQUENCE_DATA*) (m.seq + 2);
    for (int k = 0; k < m.last; k++) {
        key[k].Frame = (u16) (k * 64);
    }
}

// (DevJunior, 23.12.2026, video 130422: "hay un bug de animación con la escopeta" - upright in his right hand, the stock in his
// face, until he took another weapon and it again) The tactical reload turns the gun in his hand (its part 0). The gun's
// resting motion was taken from its archive before the pack's went into the table, and the disc's says nothing of that
// part: a reload cut short left the gun as it lay then. Its rest is the pack's too now, which lays part 0 straight.
const int kGunRest = 0x31 - 4 - kTacFirst;
int gPumpIn;  // frames to the pump's sound of a reload he left (0 none)

cObjWep* shotgun()
{
    return pPL && pPL->Wep && pG && pG->weapon_no == 7 ? (cObjWep*) pPL->Wep->m_pWep : 0;
}

// The shotgun's own motions back into its archive's table (their place goes)
void tacticalOff()
{
    if (gTacArc && pG && (void*) pG->pWep == gTacArc) {
        cObjWep* gun = shotgun();
        if (gun && gTac[kGunRest] && gTacWas[kGunRest]) {
            if ((u8*) gun->motReset[0] == gTac[kGunRest]) {
                gun->resetMotion();  // straight in his hand, then its own rest
            }
            gun->motReset[0] = (u8*) pG->pWep + gTacWas[kGunRest];
            gun->resetMotion();
        }
        for (int k = 0; k < kTac; k++) {
            if (gTac[k] && (u8*) WEP_ARC_PTR(kTacFirst + 4 + k) == gTac[k]) {
                pG->pWep->ofs[kTacFirst + 4 + k] = gTacWas[k];
            }
        }
    }
    gTacArc = 0;
}

// A shotgun just taken in hand: its archive's motions are the pack's. Not one with such handling of its own (its shot is no
// 45 frames, the disc's) and none without the disc's five parts, which the gun's motions move
void tactical()
{
    if (!pG || pG->weapon_no != 7 || !pG->pWep || !on()) {
        return;
    }
    const int kShot = 0x2C - kTacFirst;
    if (!gTac[kShot] || (gTacArc == (void*) pG->pWep && (u8*) WEP_ARC_PTR(0x2C + 4) == gTac[kShot])) {
        return;
    }
    const u8* model = (const u8*) WEP_ARC_PTR(1 + 4);
    const unsigned shot = get16((const u8*) WEP_ARC_PTR(0x2C + 4)) & 0x3FFF;
    if (model[0x19] < 5 || (shot != 45 && shot != 44)) {  // (44: an older shotgun_tactical.py in the skin itself)
        re4_log("move: this shotgun keeps its own handling (%d parts, its shot %u frames)", (int) model[0x19], shot);
        return;
    }
    gTacArc = (void*) pG->pWep;
    int n = 0;
    for (int k = 0; k < kTac; k++) {
        if (gTac[k]) {
            gTacWas[k] = pG->pWep->ofs[kTacFirst + 4 + k];
            pG->pWep->ofs[kTacFirst + 4 + k] = (u32) ((unsigned long) gTac[k] - (unsigned long) pG->pWep);
            n++;
        }
    }
    re4_log("move: the shotgun's tactical handling, %d motions, whatever its skin", n);
}

bool tacticalNow()
{
    return pG && pG->weapon_no == 7 && gTacArc && gTacArc == (void*) pG->pWep;
}

// Every frame after his routine; `left`: he left the reload in this one
void gunRest(bool left)
{
    cObjWep* gun = tacticalNow() && gTac[kGunRest] ? shotgun() : 0;
    if (!gun) {
        gPumpIn = 0;
        return;
    }
    if (gPumpIn > 0 && --gPumpIn == 0) {
        SndCall(2, 2, &gun->getPartsPtr(0)->world, 0, 0, 0);
    }
    u8* rest = gTac[kGunRest];
    if ((u8*) gun->motReset[0] != rest) {
        const void* was = gun->motReset[0];
        gun->motReset[0] = rest;
        if (gun->getStat() == cObjWep::S_STAY && (const void*) gun->Motion.pMot == was) {
            gun->motionSet(rest, 0, 0, 1, 0);
        }
        re4_log("move: the shotgun rests by the pack's motion (straight in his hand)");
    }
    if (!left || gun->getStat() != cObjWep::S_RELOAD) {
        return;
    }
    // the shells are in and he is off (walking, running): the gun went on in the reload for a third of a second, turned
    // against a hand that carried it already. It comes round with his arms (m_Hokan 9); the pump is heard as before
    const int lv = pG->weapon_lv_reload;
    const f32 pump = lv == 1 ? 57.0f : lv == 2 ? 40.0f : 66.0f;  // wep07.cpp reloadSe
    const f32 at = gun->Motion.Seq_frame;
    if (ItemMgr.reloadable()) {
        gun->endReload(0);  // cut before the shells: they go in, as the game's interrupt has it
    }
    gun->motionSet(rest, 9, 0, 1, 0);
    gun->Motion.Seq_speed = 1.0f;
    gun->setStat(cObjWep::S_STAY);
    gPumpIn = at < pump ? (int) (pump - at) + 1 : 0;
    static int said;
    if (said < 4) {
        said++;
        re4_log("move: the reload left at the gun's frame %.0f: the shotgun back into his hands", (double) at);
    }
}

unsigned gMissed;  // the room the archive could not be read in (re4_mod_try), 0: it was

void load()
{
    const char* path = re4_mod_move_path();
    if (strcmp(path, gLoaded) == 0 && (!gMissed || gMissed == re4_mod_try())) {
        return;
    }
    tacticalOff();
    memset(gTac, 0, sizeof(gTac));
    memset(&gOther, 0, sizeof(gOther));
    memset(gBare, 0, sizeof(gBare));
    gLongSet = gHasLong = gBareOn = gLowSet = false;
    static int again;
    if (gMissed && *path && again++ < 5) {
        re4_log("mods: %s was not read before: tried again", path);
    }
    gMissed = *path ? re4_mod_try() : 0;  // until it is read whole
    snprintf(gLoaded, sizeof(gLoaded), "%s", path);
    gCount = 0;
    for (Move& m : gMove) {
        m.mot = 0;
    }
    for (Move& m : gClip) {
        m.mot = 0;
    }
    gHurtSet = 0;
    memset(gDodge, 0, sizeof(gDodge));  // (they pointed into the place given back below)
    gPlaying = -1;
    if (gPlace) {
        re4_mod_em_release(gPlace);
        gPlace = 0;
    }
    if (!*path) {
        return;
    }
    FILE* f = re4_mod_fopen(path);
    long size = -1;
    if (f && fseek(f, 0, SEEK_END) == 0) {
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
    }
    if (f && size >= 0x40 && size <= (long) kMaxBytes) {
        gPlace = (u8*) re4_mod_motions_place(0, (unsigned long) size, "Leon's remake movements (melee/move.dat)");
    }
    u8* const base = gPlace;
    const bool whole = base && fread(base, 1, (size_t) size, f) == (size_t) size;
    if (f) {
        fclose(f);
    }
    if (whole) {
        gMissed = 0;
    }
    const u32 count = whole ? be32At(base) : 0;
    bool ok = count >= 2 && count <= kEntries && 0x10 + count * 8 <= (u32) size;
    u32 at[kEntries + 1];
    for (u32 i = 0; ok && i < count; i++) {
        at[i] = be32At(base + 0x10 + i * 4);
        ok = at[i] >= 0x10 + count * 8 && at[i] < (u32) size && !(at[i] & 3) && (i == 0 || at[i] >= at[i - 1]);
    }
    const u8* tab = ok ? base + at[0] : 0;
    const u32 n = ok && at[1] - at[0] >= 8 && memcmp(tab, "MOV1", 4) == 0 ? be32At(tab + 4) : 0;
    // (13.12.2026: 160, the weapons' poses of the Studio, rows 0x70)
    // (26.12.2026: 200, the handguns' reloads with rounds left and their magazine)
    ok = ok && n >= 1 && n <= 200 && 8 + n * 12 <= at[1] - at[0];  // (23.11.2026: 33 rows with the shotgun carried; 32 before)
    Move found[kMoves];
    memset(found, 0, sizeof(found));
    static Move clips[kClips];
    memset(clips, 0, sizeof(clips));
    u8* reload[3] = {0, 0, 0};
    u8* hg[2][3] = {};
    u16 hgLast[2][3] = {};
    u8* hgTac[2][3] = {};
    u16 hgTacLast[2][3] = {};
    u8* hgMag[2][2][3] = {};
    u8* lg[3][3] = {};
    u16 lgLast[3][3] = {};
    u8* lcarry[3][kMoves] = {};
    u16 lcarryLast[3][kMoves] = {};
    u8* hgPose[2][2][4] = {};
    u8* tmpAim[8] = {};
    WepPose wepPose[kWepPoses];
    int nWepPose = 0;
    u16 hgPoseLast[2][2][4] = {};
    u8* aim[kAims] = {};
    u8* carry[kMoves] = {};
    u16 carryLast[kMoves] = {};
    u8* pcarry[3][kMoves] = {};  // Leon's, HUNK's, RE6's low one
    u16 pcarryLast[3][kMoves] = {};
    u8* idle[kIdles] = {};
    u16 idleLast[kIdles] = {};
    u8* hurtWalk[3 * kMoves] = {};
    u16 hurtWalkLast[3 * kMoves] = {};
    u16 reloadLast[3] = {0, 0, 0};
    u8* pick[3] = {0, 0, 0};
    u8* gren[6] = {0, 0, 0, 0, 0, 0};
    u16 grenLast[6] = {0, 0, 0, 0, 0, 0};
    u16 pickLast[3] = {0, 0, 0};
    Dodge dodge[kDodges];
    memset(dodge, 0, sizeof(dodge));
    Move crouch[4];
    memset(crouch, 0, sizeof(crouch));
    static MoveSet other;
    memset(&other, 0, sizeof(other));
    static Move bare[kBare];
    memset(bare, 0, sizeof(bare));
    u8* tac[kTac] = {};
    for (u32 i = 0; ok && i < n; i++) {
        const u8* r = tab + 8 + i * 12;
        const u16 entry = be16At(r + 2), last = be16At(r + 4);
        if (entry == 0 || entry >= count || last < 2 || be16At(base + at[entry]) != last || !base[at[entry] + 2]) {
            ok = false;
            break;
        }
        if (r[0] >= 0x40 && r[0] < 0x40 + kTac) {
            tac[r[0] - 0x40] = base + at[entry];
        }
        const bool isBare = bareRow(r[0]) >= 0;
        if (Move* m = isBare ? &bare[bareRow(r[0])] : longRow(other, r[0]); m && last <= kSeqMax) {
            m->mot = base + at[entry];
            m->flags = r[1];
            m->last = last;
            m->foot[0] = be16At(r + 6);
            m->foot[1] = be16At(r + 8);
            m->scale = m->time = 1.0f;
            if (r[0] >= 0x2C && !isBare) {
                plainSeq(*m);
            }
        }
        if (r[0] >= 0xF0 && r[0] < 0xF0 + kDodges) {
            Dodge& d = dodge[r[0] - 0xF0];
            d.mot = base + at[entry];
            d.last = last;
            d.cancel = be16At(r + 6) <= last ? be16At(r + 6) : last;
            d.safe = be16At(r + 8) <= last ? be16At(r + 8) : last;
        }
        if (r[0] >= 0xA4 && r[0] < 0xA8 && last <= kSeqMax) {
            Move& c = crouch[r[0] - 0xA4];  // the crouched stand, walk; going down, getting up
            c.mot = base + at[entry];
            c.flags = r[1];
            c.last = last;
            c.foot[0] = be16At(r + 6);
            c.foot[1] = be16At(r + 8);
            c.scale = 1.0f;
            c.time = 1.0f;
        }
        if (r[0] >= 0xA0 && r[0] < 0xA3 && last <= kSeqMax) {
            pick[r[0] - 0xA0] = base + at[entry];
            pickLast[r[0] - 0xA0] = last;
        }
        if (r[0] >= 0xA8 && r[0] <= 0xAD) {
            gren[r[0] - 0xA8] = base + at[entry];
            grenLast[r[0] - 0xA8] = last;
        }
        if (r[0] >= 0xC8 && r[0] < 0xC8 + kMoves && last <= kSeqMax) {
            pcarry[0][r[0] - 0xC8] = base + at[entry];
            pcarryLast[0][r[0] - 0xC8] = last;
        }
        if (r[0] >= 0x74 && r[0] < 0x74 + kMoves && last <= kSeqMax) {
            pcarry[1][r[0] - 0x74] = base + at[entry];
            pcarryLast[1][r[0] - 0x74] = last;
        }
        if (r[0] >= 0x35 && r[0] < 0x35 + kIdles && last <= kSeqMax) {
            idle[r[0] - 0x35] = base + at[entry];
            idleLast[r[0] - 0x35] = last;
        }
        if (r[0] >= 0x7C && r[0] < 0x7C + kMoves && last <= kSeqMax) {
            pcarry[2][r[0] - 0x7C] = base + at[entry];
            pcarryLast[2][r[0] - 0x7C] = last;
        }
        if (r[0] == 0x71 && r[1] < 3 * kMoves && last <= kSeqMax) {
            hurtWalk[r[1]] = base + at[entry];
            hurtWalkLast[r[1]] = last;
        }
        if (r[0] >= 0x98 && r[0] < 0x98 + kMoves && last <= kSeqMax) {
            carry[r[0] - 0x98] = base + at[entry];
            carryLast[r[0] - 0x98] = last;
        }
        if (r[0] >= 0x94 && r[0] <= 0x9F && (r[0] < 0x98 || r[0] >= 0x9C)) {
            const int c = r[0];
            aim[c == 0x97 ? 6 : c == 0x9F ? 7 : c < 0x97 ? c - 0x94 : c - 0x9C + 3] = base + at[entry];
        }
        if (r[0] >= 0x90 && r[0] < 0x93) {
            reload[r[0] - 0x90] = base + at[entry];
            reloadLast[r[0] - 0x90] = last;
        }
        if (r[0] == 0x70 && nWepPose < kWepPoses) {
            wepPose[nWepPose].sum = (u32) be16At(r + 6) << 16 | be16At(r + 8);
            wepPose[nWepPose++].mot = base + at[entry];
        }
        if (r[0] >= 0xDC && r[0] < 0xE0) {
            tmpAim[r[0] - 0xDC] = base + at[entry];
        }
        if (r[0] >= 0xFD) {
            tmpAim[5 + r[0] - 0xFD] = base + at[entry];
        }
        if (r[0] == 0xDB) {
            tmpAim[4] = base + at[entry];
        }
        if (r[0] >= 0xB8 && r[0] <= 0xC7) {
            const int c = r[0] - 0xB8, set = c / 8, fire = (c / 4) & 1, k = c & 3;
            hgPose[set][fire][k] = base + at[entry];
            hgPoseLast[set][fire][k] = last;
        }
        if (r[0] >= 0xE0 && r[0] < 0xE0 + 3 * kMoves && last <= kSeqMax) {
            lcarry[(r[0] - 0xE0) / kMoves][(r[0] - 0xE0) % kMoves] = base + at[entry];
            lcarryLast[(r[0] - 0xE0) / kMoves][(r[0] - 0xE0) % kMoves] = last;
        }
        if (r[0] >= 0xD0 && r[0] < 0xDB && (r[0] & 3) != 3) {
            lg[(r[0] - 0xD0) / 4][r[0] & 3] = base + at[entry];
            lgLast[(r[0] - 0xD0) / 4][r[0] & 3] = last;
        }
        if ((r[0] >= 0xB0 && r[0] < 0xB3) || (r[0] >= 0xB4 && r[0] < 0xB7)) {
            const int set = r[0] >= 0xB4 ? 1 : 0, lv = r[0] - (set ? 0xB4 : 0xB0);
            hg[set][lv] = base + at[entry];
            hgLast[set][lv] = last;
        }
        if (r[0] == 0xB3 || r[0] == 0xB7) {
            const int set = r[0] == 0xB7 ? 1 : 0, kind = (r[1] >> 2) & 1, lv = r[1] & 3;
            const u32 end = entry + 1u < count ? at[entry + 1] : (u32) size;
            if (r[1] < 3) {
                hgTac[set][lv] = base + at[entry];
                hgTacLast[set][lv] = last;
            } else if ((r[1] & ~7) == 16 && lv < 3 && memcmp(base + 0x10 + count * 4 + entry * 4, "MOV", 4) == 0 &&
                      // (no motion by its type, so it stays as it is in the file)
                      end - at[entry] >= 4 + (last + 1u) * 48) {
                hgMag[set][kind][lv] = base + at[entry];
            }
        }
        if (r[0] >= 0x80 && r[0] < 0x80 + kClips && last <= kSeqMax) {
            Move& c = clips[r[0] - 0x80];
            c.mot = base + at[entry];
            c.flags = r[1];
            c.last = last;
            c.scale = 1.0f;
            c.time = 1.0f;
        }
        for (int k = 0; k < kMoves; k++) {
            if (kSlots[k] == r[0]) {
                found[k].mot = base + at[entry];
                found[k].flags = r[1];
                found[k].last = last;
                found[k].foot[0] = be16At(r + 6);
                found[k].foot[1] = be16At(r + 8);
                found[k].scale = 1.0f;
            }
        }
    }
    if (!ok) {
        re4_log("move: %s is no archive of Leon's movements (%ld bytes%s): the game's", path, size,
                size > (long) kMaxBytes ? ", larger than the place for it" : !whole ? ", not read" : "");
        return;
    }
    // every footstep, after the rows: "STK1", per row u8 n and n u16 (packs before 18.11.2026: none, foot[] only)
    int nStk = 0;
    const u8* stk = tab + 8 + n * 12;
    const u8* const stkEnd = base + at[1];
    if (stk + 4 <= stkEnd && memcmp(stk, "STK1", 4) == 0) {
        const u8* q = stk + 4;
        for (u32 i = 0; i < n && q < stkEnd; i++) {
            const unsigned c = *q++;
            if (q + c * 2 > stkEnd) {
                break;
            }
            const u8* r = tab + 8 + i * 12;
            Move* m = bareRow(r[0]) >= 0 ? &bare[bareRow(r[0])] : longRow(other, r[0]);
            if (r[0] >= 0x80 && r[0] < 0x80 + kClips) {
                m = &clips[r[0] - 0x80];
            }
            for (int k = 0; k < kMoves; k++) {
                if (kSlots[k] == r[0]) {
                    m = &found[k];
                }
            }
            if (m && m->mot) {
                m->nSteps = (u8) (c < (unsigned) kStepsMax ? c : kStepsMax);
                for (int j = 0; j < m->nSteps; j++) {
                    m->steps[j] = be16At(q + j * 2);
                }
                nStk += m->nSteps;
            }
            q += c * 2;
        }
    }
    DvdHeader h;
    memset(&h, 0, sizeof(h));
    h.type = TRANS_MRAM;
    h.size = (u32) size;
    h.dest = (u32) (unsigned long) base;
    re4_formats_part_loaded("mods/move.drs", 0, 0, &h, (unsigned) (unsigned long) base);
    for (int k = 0; k < kMoves; k++) {
        gMove[k].mot = found[k].mot;
        gMove[k].flags = found[k].flags;
        gMove[k].last = found[k].last;
        gMove[k].foot[0] = found[k].foot[0];
        gMove[k].foot[1] = found[k].foot[1];
        gMove[k].nSteps = found[k].nSteps;
        memcpy(gMove[k].steps, found[k].steps, sizeof(gMove[k].steps));
        gMove[k].scale = 1.0f;
        gMove[k].orig = gMove[k].origSeq = gMove[k].origH = gMove[k].origHSeq = 0;
        if (gMove[k].mot) {
            gCount++;
            re4_log("move: %s: the remake's %s, %u frames", path, kNames[k], (unsigned) gMove[k].last);
        }
    }
    int nReload = 0;
    for (int i = 0; i < 3; i++) {
        gReload[i] = reload[i];
        gReloadLast[i] = reloadLast[i];
        nReload += reload[i] ? 1 : 0;
    }
    if (nReload) {
        re4_log("move: %s: the remake's shotgun reload, %d levels", path, nReload);
    }
    int nHg = 0;
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < 3; i++) {
            gHgReload[k][i] = hg[k][i];
            gHgReloadLast[k][i] = hgLast[k][i];
            // only one as long as the reload from an empty gun (the game's length is asked against that one)
            u8* const t = hgTac[k][i];
            gHgTactical[k][i] = t && hg[k][i] && hgTacLast[k][i] == hgLast[k][i] ? t : 0;
            for (int kind = 0; kind < 2; kind++) {
                u8* const m = hgMag[k][kind][i];
                gHgMagazine[k][kind][i] = m && hg[k][i] && be16At(m) == hgLast[k][i] ? m : 0;
            }
            nHg += hg[k][i] ? 1 : 0;
        }
    }
    if (bare[0].mot && bare[1].mot && bare[2].mot) {
        memcpy(gBare, bare, sizeof(gBare));
        re4_log("move: %s: RE6's walk with bare hands, %u frames, start %u, stop %u", path, (unsigned) bare[0].last,
                (unsigned) bare[1].last, (unsigned) bare[2].last);
    }
    int nLong = 0;
    for (int k = 0; k < 3; k++) {
        for (int i = 0; i < 3; i++) {
            gLongReload[k][i] = lg[k][i];
            gLongReloadLast[k][i] = lgLast[k][i];
            nLong += lg[k][i] ? 1 : 0;
        }
    }
    if (nLong) {
        re4_log("move: %s: the remake's TMP and rifle reloads, %d motions", path, nLong);
    }
    if (nHg) {
        re4_log("move: %s: the remake's handgun reloads, %d motions", path, nHg);
    }
    memcpy(gDodge, dodge, sizeof gDodge);
    for (int k = 0; k < 2; k++) {
        gCrouchMv[k] = crouch[k];
        gCrouchClip[k] = crouch[2 + k];
    }
    if (gCrouchMv[0].mot && gCrouchMv[1].mot) {
        re4_log("move: %s: the remake's crouching, %u / %u frames, switches %s", path, (unsigned) gCrouchMv[0].last,
                (unsigned) gCrouchMv[1].last, gCrouchClip[0].mot && gCrouchClip[1].mot ? "too" : "none");
    }
    {
        int nd = 0;
        for (const Dodge& d : gDodge) {
            nd += d.mot ? 1 : 0;
        }
        if (nd) {
            re4_log("move: %s: the remake's dodges and light steps, %d of %d", path, nd, kDodges);
        }
    }
    memcpy(gHgPose, hgPose, sizeof gHgPose);
    memcpy(gHgPoseLast, hgPoseLast, sizeof gHgPoseLast);
    memcpy(gTmpAim, tmpAim, sizeof gTmpAim);
    memcpy(gWepPose, wepPose, sizeof(WepPose) * nWepPose);
    gWepPoses = nWepPose;
    if (nWepPose) {
        re4_log("move: %s: %d weapon poses of the Studio", path, nWepPose);
    }
    if (gTmpAim[0] && gTmpAim[1] && gTmpAim[2]) {
        re4_log("move: %s: the TMP aimed before the chest (0xDC..0xDE)%s%s", path, gTmpAim[3] ? ", drawn into it (0xDF)" : "",
                gTmpAim[4] ? ", lowered from it (0xDB)" : "");
    }
    int nAim = 0;
    for (int i = 0; i < kAims; i++) {
        gAim[i] = aim[i];
        nAim += aim[i] ? 1 : 0;
    }
    if (nAim) {
        re4_log("move: %s: the remake's shotgun aim, %d poses", path, nAim);
    }
    int nCarry = 0;
    for (int i = 0; i < kMoves; i++) {
        Move& m = gCarry[i];
        memset(&m, 0, sizeof(m));
        m.mot = carry[i];
        m.last = carryLast[i];
        m.scale = m.time = 1.0f;
        if (m.mot) {
            nCarry++;
            m.seq[0] = m.last;
            SEQUENCE_DATA* key = (SEQUENCE_DATA*) (m.seq + 2);
            for (int k = 0; k < m.last; k++) {
                key[k].Frame = (u16) (k * 64);
            }
        }
    }
    if (nCarry) {
        re4_log("move: %s: the remake's shotgun carried on the move, %d movements", path, nCarry);
    }
    int nLongCarry = 0;
    for (int g = 0; g < 3; g++) {
        for (int i = 0; i < kMoves; i++) {
            Move& m = gLongCarry[g][i];
            memset(&m, 0, sizeof(m));
            m.mot = lcarry[g][i];
            m.last = lcarryLast[g][i];
            m.scale = m.time = 1.0f;
            if (m.mot) {
                nLongCarry++;
                m.seq[0] = m.last;
                SEQUENCE_DATA* key = (SEQUENCE_DATA*) (m.seq + 2);
                for (int k = 0; k < m.last; k++) {
                    key[k].Frame = (u16) (k * 64);
                }
            }
        }
    }
    if (nLongCarry) {
        re4_log("move: %s: the remake's TMP and rifles carried on the move, %d movements", path, nLongCarry);
        for (int g = 0; g < 3; g++) {
            re4_log("move:   carried %s: %u / %u / %u / %u frames (the movements' %u / %u / %u / %u)",
                    g == 0 ? "TMP" : g == 1 ? "bolt rifle" : "semi-auto rifle", gLongCarry[g][0].last,
                    gLongCarry[g][1].last, gLongCarry[g][2].last, gLongCarry[g][3].last, gMove[0].last, gMove[1].last,
                    gMove[2].last, gMove[3].last);
        }
    }
    for (int who = 0; who < 6; who++) {
        int have = 0;
        for (int i = 0; i < kMoves; i++) {
            Move& m = who == 5 ? gLowCarry[i] : who > 1 ? gHurtWalk[who - 2][i] : who ? gHunkCarry[i] : gPistolCarry[i];
            memset(&m, 0, sizeof(m));
            m.mot = who == 5 ? pcarry[2][i] : who > 1 ? hurtWalk[(who - 2) * kMoves + i] : pcarry[who][i];
            m.last = who == 5 ? pcarryLast[2][i] : who > 1 ? hurtWalkLast[(who - 2) * kMoves + i] : pcarryLast[who][i];
            m.scale = m.time = 1.0f;
            if (m.mot) {
                have++;
                m.seq[0] = m.last;
                SEQUENCE_DATA* key = (SEQUENCE_DATA*) (m.seq + 2);
                for (int k = 0; k < m.last; k++) {
                    key[k].Frame = (u16) (k * 64);
                }
            }
        }
        if (have) {
            re4_log("move: %s: %s, %d movements", path,
                    who == 5   ? "RE6's handgun held low"
                    : who == 4 ? "RE6's hurt walk with a long gun"
                    : who == 3 ? "RE6's hurt walk with a handgun"
                    : who == 2 ? "RE6's hurt walk, bare hands"
                    : who      ? "HUNK's handgun at his side"
                               : "the handguns' classic stance",
                    have);
        }
    }
    gLowSet = gBare[0].mot && gBare[3].mot && gBare[4].mot;
    for (const Move& m : gLowCarry) {
        gLowSet = gLowSet && m.mot;
    }
    memcpy(gIdle, idle, sizeof gIdle);
    memcpy(gIdleLast, idleLast, sizeof gIdleLast);
    if (gLowSet && idle[0]) {
        re4_log("move: %s: RE6's long idles with a handgun, %u / %u / %u frames", path, idleLast[0], idleLast[1], idleLast[2]);
    }
    memcpy(gGren, gren, sizeof gGren);
    memcpy(gGrenLast, grenLast, sizeof gGrenLast);
    if (gren[0] || gren[1] || gren[4]) {
        re4_log("move: %s: the remake's hand grenade: draw %u, aim %u/%u/%u, throw %u frames", path,
                (unsigned) grenLast[0], (unsigned) grenLast[1], (unsigned) grenLast[2], (unsigned) grenLast[3],
                (unsigned) grenLast[4]);
    }
    int nPick = 0;
    for (int i = 0; i < 3; i++) {
        Move& m = gPick[i];
        memset(&m, 0, sizeof(m));
        m.mot = pick[i];
        m.last = pickLast[i];
        m.scale = m.time = 1.0f;
        if (m.mot) {
            nPick++;
            m.seq[0] = m.last;
            SEQUENCE_DATA* key = (SEQUENCE_DATA*) (m.seq + 2);
            for (int k = 0; k < m.last; k++) {
                key[k].Frame = (u16) (k * 64);
            }
        }
    }
    gPickNow = -1;
    if (nPick) {
        re4_log("move: %s: the remake's taking of items, %d ways", path, nPick);
    }
    int nClips = 0;
    for (int i = 0; i < kClips; i++) {
        gClip[i].mot = clips[i].mot;
        gClip[i].flags = clips[i].flags;
        gClip[i].last = clips[i].last;
        gClip[i].nSteps = clips[i].nSteps;
        memcpy(gClip[i].steps, clips[i].steps, sizeof(gClip[i].steps));
        gClip[i].scale = 1.0f;
        gClip[i].time = 1.0f;
        nClips += gClip[i].mot ? 1 : 0;
    }
    if (nClips) {
        re4_log("move: %s: %d of the remake's transitions (starts, stops, turns)", path, nClips);
    }
    if (nStk) {
        re4_log("move: %s: %d footsteps", path, nStk);
    }
    memcpy(gTac, tac, sizeof(gTac));
    bool whole2 = true;
    for (const Move& m : other.move) {
        whole2 = whole2 && m.mot;
    }
    if (whole2) {
        for (int i = 12; i < kClips; i++) {
            other.clip[i] = gClip[i];  // the side steps while aiming are one for all
        }
        memcpy(&gOther, &other, sizeof(gOther));
        gHasLong = true;
        re4_log("move: %s: the long guns' own movements (stand %u, walk %u, jog %u, back step %u frames)", path,
                (unsigned) other.move[0].last, (unsigned) other.move[1].last, (unsigned) other.move[2].last,
                (unsigned) other.move[3].last);
    }
    gApplied = -1;
}

// The footstep sounds on a made sequence's keys (`perFrame` keys a motion frame): every strike of the pack, else the
// right and the left foot's one (packs before 18.11.2026); se: the right foot's sound, the left one's
void putSteps(const Move& mv, SEQUENCE_DATA* key, int keys, f32 perFrame, const u8 se[2])
{
    if (mv.nSteps) {
        for (int i = 0; i < mv.nSteps; i++) {
            const int at = (int) ((f32) (mv.steps[i] & 0x3FFF) * perFrame + 0.5f);
            key[at >= keys ? keys - 1 : at].Se = se[(mv.steps[i] & 0x4000) ? 1 : 0];
        }
        return;
    }
    for (int foot = 0; foot < 2; foot++) {
        if (mv.foot[foot] != 0xFFFF) {
            const int at = (int) ((f32) mv.foot[foot] * perFrame + 0.5f);
            key[at >= keys ? keys - 1 : at].Se = se[foot];
        }
    }
}

// The walk start's way made even (DevJunior, video 129937, 21.12.2026: "un esfuerzo raro de querer avanzar después de
// una pierna del inicio de la caminata"): the remake's start pushes off each leg (30 to 50 mm a picture and back,
// twice over). Its sequence, not its root, is bent towards an even way after a short rise: pose and way stay together,
// the planted foot does not slide.
// (the same evening: "sigue ocurriendo ese impulso, en la tercera pisada") the third step is where the walk's loop takes
// over: from the start's 45 mm to 69, back to 46, 73. The start now rises all along to the loop's pace (kStartKeys of
// its keys) and the loop goes nearly even too: 23 -> 58 mm, then 55..63.
const f32 kEvenStart = 0.8f;   // the start's share of the even way (1 = quite even)
const f32 kEvenLoop = 0.7f;    // the walk's loop's
const f32 kStartKeys = 0.93f;  // the start's keys against its loop's pace

// the way's pace at key k of `span`: a start's rise to the loop's, the loop's even
f32 evenPace(bool start, int k, int span)
{
    if (!start) {
        return 1.0f;
    }
    const f32 x = (f32) k / ((f32) span * 0.8f);
    return x >= 1.0f ? 1.0f : 0.38f + 0.62f * powf(x, 0.7f);
}

// `span`: the keys the whole motion takes (a loop's keys, one less for a motion played once)
void evenWay(Move& c, SEQUENCE_DATA* key, int keys, int span, bool start)
{
    const f32 share = start ? kEvenStart : kEvenLoop;
    int fmt = 0;
    u8* p = rootCurve(c.mot, &fmt);
    const int last = c.last;
    if (!p || fmt != 0 || last < 8 || last > kSeqMax || keys < 14 || span > kSeqMax) {
        return;
    }
    for (int axis = 0; axis < 2; axis++) {
        p += 2 + get16(p) * 14;
    }
    const int n = get16(p);
    const u8* v = p + 2 + n * 2;
    if (n < 2 || n > 0x400) {
        return;
    }
    // the way at every frame (keys: value, slope in, slope out, each over its own stretch), never backwards
    static f32 way[kSeqMax + 1];
    for (int f = 0, i = 0; f <= last; f++) {
        while (i < n - 2 && f > get16(p + 2 + (i + 1) * 2)) {
            i++;
        }
        const f32 f0 = (f32) get16(p + 2 + i * 2), f1 = (f32) get16(p + 2 + (i + 1) * 2);
        const f32 t = f1 > f0 ? ((f32) f - f0) / (f1 - f0) : 0.0f, t2 = t * t, t3 = t2 * t;
        const u8 *k0 = v + i * 12, *k1 = k0 + 12;
        way[f] = (2 * t3 - 3 * t2 + 1) * keyF32(k0) + (t3 - 2 * t2 + t) * keyF32(k0 + 8) +
                 (3 * t2 - 2 * t3) * keyF32(k1) + (t3 - t2) * keyF32(k1 + 4);
        if (f && !(way[f] > way[f - 1])) {
            return;
        }
    }
    f32 sum = 0.0f;
    for (int k = 0; k < span; k++) {
        sum += evenPace(start, k, span);
    }
    f32 at = 0.0f, least = 1e9f, most = 0.0f, before = 0.0f;
    static f32 bent[kSeqMax + 1];
    bent[0] = 0.0f;
    for (int k = 1, f = 0; k < keys; k++) {
        at += evenPace(start, k - 1, span);
        const f32 want = way[0] + (way[last] - way[0]) * at / sum;
        while (f < last - 1 && way[f + 1] < want) {
            f++;
        }
        f32 even = (f32) f + (want - way[f]) / (way[f + 1] - way[f]);
        even = even > (f32) last ? (f32) last : even;
        const f32 linear = (f32) k * (f32) last / (f32) span;
        bent[k] = linear + (even - linear) * share;
        const int g = (int) bent[k] < last ? (int) bent[k] : last - 1;
        const f32 now = way[g] + (way[g + 1] - way[g]) * (bent[k] - (f32) g);
        least = now - before < least ? now - before : least;
        most = now - before > most ? now - before : most;
        before = now;
    }
    // the footsteps with their frames
    u8 se[kSeqMax + 1] = {};
    for (int k = 0; k < keys; k++) {
        if (key[k].Se) {
            const f32 f = (f32) k * (f32) last / (f32) span;
            int to = 0;
            while (to < keys - 1 && bent[to] < f - 0.5f) {
                to++;
            }
            se[to] = key[k].Se;
        }
    }
    for (int k = 0; k < keys; k++) {
        key[k].Frame = (u16) (bent[k] * 64.0f + 0.5f);
        key[k].Se = se[k];
    }
    re4_log("move: the walk%s way made even: %.1f..%.1f mm a frame (its way %.0f mm scaled %.2f, %d "
            "keys)", start ? " start's" : "'s", (double) least, (double) most, (double) (way[last] - way[0]), (double) c.scale, keys);
}

// The remake's movement k in place of the game's (`mot`, `seq`): its root motion scaled and its sequence made; `mvp` a
// crouched one (its pace kCrouchPace of the game's walk), else gMove[k]
void fit(int k, void* mot, void* seq, Move* mvp = 0)
{
    Move& mv = mvp ? *mvp : gMove[k];
    const f32 frames = (f32) mv.last;
    f32 time = 1.0f, scale = 1.0f, pace = 0.0f, own = 0.0f;
    if (mv.flags & 1) {
        f32 gx = 0.0f, gz = 0.0f, ox = 0.0f, oz = 0.0f;
        const u8* gm = (const u8*) mot;
        const unsigned gFrames = seq ? get16((const u8*) seq) : (unsigned) (get16(gm) & 0x3FFF);
        scaleRoot(mv, 1.0f);
        if (gFrames && travel((u8*) mot, &gx, &gz) && travel(mv.mot, &ox, &oz)) {
            pace = sqrtf(gx * gx + gz * gz) / (f32) gFrames;
            own = sqrtf(ox * ox + oz * oz) / frames;
        }
        if (k == 2) {
            pace *= kJogPace;  // the jog slower than the game's run (the sprint is the fast one)
        }
        // the pack's camera.cfg [move] (CubeEvil4 Studio): the walk (and the back step), the jog, the crouched walk
        pace *= mvp ? kCrouchPace * re4_move_tune(5) : k == 2 ? re4_move_tune(1) : k == 0 ? 1.0f : re4_move_tune(0);
        if (pace > 5.0f && own > 5.0f) {
            const bool bare = k == 1 && !mvp && gBareOn;
            pace *= bare ? kBarePace : 1.0f;
            time = bare ? pace / own : sqrtf(pace / own);
            time = time < kTimeMin ? kTimeMin : time > kTimeMax ? kTimeMax : time;
        }
    }
    int keys = (int) (frames / time + 0.5f);
    keys = keys < 2 ? 2 : keys > kSeqMax ? kSeqMax : keys;
    if (pace > 5.0f && own > 5.0f) {
        scale = pace * (f32) keys / (own * frames);
        scaleRoot(mv, scale);
    }
    mv.time = time;
    // the footsteps: the game's own two sounds of this movement, in their order
    u8 se[2] = {(u8) (k == 1 ? 3 : 1), (u8) (k == 1 ? 4 : 2)};
    if (seq) {
        const u8* s = (const u8*) seq;
        int got = 0;
        for (unsigned i = 0; i < get16(s) && got < 2; i++) {
            if (s[4 + i * 4 + 2]) {
                se[got++] = s[4 + i * 4 + 2];
            }
        }
    }
    memset(mv.seq, 0, sizeof(mv.seq));
    mv.seq[0] = (u16) keys;
    SEQUENCE_DATA* key = (SEQUENCE_DATA*) (mv.seq + 2);
    for (int i = 0; i < keys; i++) {
        key[i].Frame = (u16) ((f32) i * frames / (f32) keys * 64.0f + 0.5f);
    }
    mv.se[0] = se[0];
    mv.se[1] = se[1];
    if (k != 0) {
        putSteps(mv, key, keys, (f32) keys / frames, se);
    }
    if (k == 1 && !mvp) {
        evenWay(mv, key, keys, keys, false);
    }
    re4_log("move: the remake's %s for weapon %d: the game's pace %.0f a frame, the cycle's %.0f: played at %.2f (%d "
            "frames), its steps scaled %.2f",
            mvp ? kCrouchNames[k] : kNames[k], (int) pG->weapon_no, (double) pace, (double) own, (double) time, keys,
            (double) scale);
}

// A transition's clip at its loop's pace (the walk's for 0 / 1, the run's for 2..5, kTurnSpeed for the turns): its
// root motion scaled as the loop's, its sequence made (no events)
void fitClip(int i)
{
    Move& c = gClip[i];
    if (!c.mot) {
        return;
    }
    if (i >= 12) {
        // the side steps: at their own pace (runtime/free_move.cpp plays them on the legs at the aiming walk's speed)
        scaleRoot(c, 1.0f);
        const int keys = c.last < 2 ? 2 : c.last > kSeqMax ? kSeqMax : c.last;
        c.time = 1.0f;
        memset(c.seq, 0, sizeof(c.seq));
        c.seq[0] = (u16) keys;
        SEQUENCE_DATA* key = (SEQUENCE_DATA*) (c.seq + 2);
        for (int k = 0; k < keys; k++) {
            key[k].Frame = (u16) ((f32) k * (f32) c.last / (f32) keys * 64.0f + 0.5f);
        }
        return;
    }
    const Move* base = i < 2 ? &gMove[1] : i < 6 || i >= 8 ? &gMove[2] : 0;
    f32 time = base && base->mot ? base->time : 1.0f;
    if (i >= 4 && i < 6) {
        time *= kTurnSpeed * re4_move_tune(3);
    } else if (i >= 6 && i < 8) {
        time *= kTurnInPlace * re4_move_tune(3);
    }
    if (i == 8 || i == 9 || i == 11) {
        time *= kSprintSpeed * re4_move_tune(2);
    }
    scaleRoot(c, base && base->mot ? base->scale : 1.0f);
    const f32 frames = (f32) c.last;
    if (i == 0) {
        time /= kStartKeys;
    }
    if (i == 2 || i == 9) {
        // (DevJunior, 23.12.2026, video 130327: "avanzo más con la pistola o desarmado que con las armas largas, descompensa
        // mucho") the loops go equally fast in both sets, RE6's starts (2 m in 22 frames, the remake's 4.9 m in 31) did
        // not: played as fast as their way needs for the same pace, their steps not made longer
        f32 lx = 0.0f, lz = 0.0f;
        const f32 was = c.scale;
        scaleRoot(c, 1.0f);
        const f32 way = travel(c.mot, &lx, &lz) ? sqrtf(lx * lx + lz * lz) : 0.0f;
        if (way > 1.0f && way < kShortStart * frames) {
            const f32 quick = (i == 2 ? kRunStart : kSprintStart) * kLongStart * frames / way;
            time = quick < time ? time : quick > 1.7f ? 1.7f : quick;
        } else {
            scaleRoot(c, was);
        }
    }
    if (i == 8 || i == 11) {
        f32 lx = 0.0f, lz = 0.0f, jx = 0.0f, jz = 0.0f;
        if (base && base->mot && base->last && travel(c.mot, &lx, &lz) && travel(base->mot, &jx, &jz)) {
            const f32 r = sqrtf(lx * lx + lz * lz) / frames / (sqrtf(jx * jx + jz * jz) / (f32) base->last);
            if (r > kSprintWay && r < 1.3f) {  // (the remake's way into the sprint from the jog, 1.43, stays)
                time *= kSprintWay / r;
            }
        }
    }
    int keys = (int) (frames / time + 0.5f);
    {
        // the walk start's keys so that its even rise (evenPace) ends at the loop's own pace, whatever the pack's start
        // is long (RE6's, 21.12.2026: 1.7 m; the remake's 2.3 m: 50 keys as before)
        f32 sx = 0.0f, sz = 0.0f, lx = 0.0f, lz = 0.0f;
        if (i == 0 && base && base->mot && base->seq[0] > 1 && travel(c.mot, &sx, &sz) &&
            travel(base->mot, &lx, &lz)) {
            const f32 pace = sqrtf(lx * lx + lz * lz) / (f32) base->seq[0];
            if (pace > 5.0f) {
                const int k = (int) (sqrtf(sx * sx + sz * sz) / (pace * 0.796f) + 1.5f);
                keys = k < keys * 2 / 3 ? keys * 2 / 3 : k > keys * 3 / 2 ? keys * 3 / 2 : k;
            }
        }
    }
    keys = keys < 2 ? 2 : keys > kSeqMax ? kSeqMax : keys;
    c.time = frames / (f32) keys;
    memset(c.seq, 0, sizeof(c.seq));
    c.seq[0] = (u16) keys;
    SEQUENCE_DATA* key = (SEQUENCE_DATA*) (c.seq + 2);
    // a loop (the sprint's, flags 1) leaves its last frame out: it is its first again, played twice it stood one
    // frame still at every turn of the loop (device report 19.11.2026: the run "looks choppy, as if it repeats");
    // the others end on their last frame
    const bool loop = (c.flags & 1) || i == 8;
    const int span = loop ? keys : keys - 1;
    for (int k = 0; k < keys; k++) {
        key[k].Frame = (u16) ((f32) k * frames / (f32) span * 64.0f + 0.5f);
    }
    // its footsteps with the sounds of its movement (the walk's for the walk's start and stop and the turns in place,
    // the run's for the rest; device report 18.11.2026: "no footsteps are heard" while sprinting)
    const Move& snd = i < 2 || i == 6 || i == 7 ? gMove[1] : gMove[2];
    if (snd.mot && snd.se[0]) {
        putSteps(c, key, keys, (f32) span / frames, snd.se);
    }
    if (i == 0) {
        evenWay(c, key, keys, span, true);
    }
}

// The throwables (read.cpp groups them for the other characters: hand, incendiary and flash grenades, the eggs), held in
// one hand as a handgun is (wish of DevJunior, 13.11.2026: "with grenades the remake's movements go away")
bool throwable(int no)
{
    return no == 0x13 || no == 0x16 || no == 0x17 || no == 0x19 || no == 0x1F || no == 0x20;
}

// A handgun, or (DevJunior, 03.12.2026: "la animación de movimiento de la handcannon no queda bien con las del remake":
// its game upper body over the remake's legs) a magnum, held in one hand as the remake does: the Broken Butterfly (5),
// the Killer7 (6), the Handcannon (0x0F)
bool pistolLike(int no)
{
    return HandgunCk(no) || no == 0x05 || no == 0x06 || no == 0x0F;
}

// Leon with bare hands, a handgun or a throwable: the remake's motions as they are
bool light()
{
    return pG && re4_plays_as_leon() && (pG->weapon_no == 0 || pistolLike(pG->weapon_no) || throwable(pG->weapon_no));
}

// The remake's movements for every weapon of Leon's: with a big one (rifle, shotgun, TMP, launcher) its upper body is
// the game's (heavyUpper; device report 19.11.2026: "with shotguns and long weapons he does not move well" with the
// remake's legs under the game's walk, 18.11: the game's pace and steps, the remake's legs out of step)
bool fits()
{
    return pG && re4_plays_as_leon();
}

// The game's movements back where the table still holds ours
void giveBack(cPlayer* pl)
{
    void** tbl = pl->m_MotTbl;
    for (int k = 0; k < kMoves; k++) {
        Move& mv = gMove[k];
        const int slot = kSlots[k], hurt = kHurt[k];
        const Move* cm = k < 2 ? &gCrouchMv[k] : 0;
        if ((mv.mot && tbl[slot] == mv.mot) || (cm && cm->mot && tbl[slot] == cm->mot)) {
            tbl[slot] = mv.orig;
            tbl[slot + 1] = mv.origSeq;
            if (kNeck[k] && mv.neckOut) {
                tbl[kNeck[k]] = mv.neck[0];
                tbl[kNeck[k] + 1] = mv.neck[1];
            }
        }
        if ((mv.mot && tbl[hurt] == mv.mot) || (cm && cm->mot && tbl[hurt] == cm->mot)) {
            tbl[hurt] = mv.origH;
            tbl[hurt + 1] = mv.origHSeq;
        }
        mv.neckOut = false;
        mv.orig = mv.origSeq = mv.origH = mv.origHSeq = 0;
    }
}

bool longGun(int no)
{
    return no == 7 || no == 8 || no == 9 || no == 0xA || no == 0xC || no == 0xD || no == 0xE || no == 0x21;
}

// Before the movements change places: which of them he is in (gPassing), so that he goes on in it in the other set
void passing(cPlayer* pl)
{
    giveBack(pl);
    const void* cur = (const void*) pl->Motion.pMot;
    int now = -1;
    static const int kGoesOn[12] = {1, 0, 2, 0, 2, 2, 0, 0, 2, 2, 0, 2};
    for (int k = 0; k < kMoves; k++) {
        now = cur && cur == (const void*) gMove[k].mot ? k : now;
    }
    for (int i = 0; i < 12; i++) {
        now = cur && cur == (const void*) gClip[i].mot ? kGoesOn[i] : now;
    }
    gPassing = now;
    gPlaying = gCutClip = -1;
}

// RE6's walk with bare hands (gBare) into the set in use, or out of it
void swapBare(bool on)
{
    Move* const place[kBare] = {&gMove[1], &gClip[0], &gClip[1], &gMove[0], &gMove[3]};
    static Move was;
    for (int i = 0; i < (gLowSet ? kBare : 3); i++) {
        memcpy(&was, place[i], sizeof(was));
        memcpy(place[i], &gBare[i], sizeof(was));
        memcpy(&gBare[i], &was, sizeof(was));
    }
    gBareOn = on;
}

// The set of movements for the weapon in his hands (gOther). The motion he plays goes on in the other set's
void chooseSet(cPlayer* pl)
{
    const bool want = gHasLong && pG && re4_plays_as_leon() && longGun(pG->weapon_no);
    const bool bare = gBare[0].mot && pG && re4_plays_as_leon() && !re4_plays_hunk() &&
                      (pG->weapon_no == 0 || (gLowSet && pistolLike(pG->weapon_no)));
    if ((want == gLongSet && bare == gBareOn) || !pl->m_MotTbl) {
        return;
    }
    passing(pl);
    if (gBareOn && !bare) {
        swapBare(false);
        re4_log("move: weapon %d: the movements with a weapon again", (int) pG->weapon_no);
    }
    if (want != gLongSet) {
        static MoveSet now;
        memcpy(now.move, gMove, sizeof(gMove));
        memcpy(now.clip, gClip, sizeof(gClip));
        memcpy(now.carry[0], gCarry, sizeof(gCarry));
        memcpy(now.carry[1], gLongCarry[2], sizeof(gLongCarry[2]));
        memcpy(gMove, gOther.move, sizeof(gMove));
        memcpy(gClip, gOther.clip, sizeof(gClip));
        memcpy(gCarry, gOther.carry[0], sizeof(gCarry));
        memcpy(gLongCarry[2], gOther.carry[1], sizeof(gLongCarry[2]));
        memcpy(&gOther, &now, sizeof(gOther));
        gLongSet = want;
        re4_log("move: weapon %d: %s movements", (int) pG->weapon_no, want ? "the long guns' (RE6's)" : "the other weapons'");
    }
    if (bare && !gBareOn) {
        swapBare(true);
        re4_log("move: weapon %d: RE6's %s", (int) pG->weapon_no, gLowSet ? "stand and walk" : "walk");
    }
}

// The table's four movements: the remake's (the game's kept aside) or the game's back
void apply(cPlayer* pl, bool fresh)
{
    if (!pl || !pl->m_MotTbl) {
        return;
    }
    load();
    chooseSet(pl);
    const bool want = on() && gCount && fits();
    void** tbl = pl->m_MotTbl;
    for (int k = 0; k < kMoves; k++) {
        Move& mv = gMove[k];
        const int slot = kSlots[k];
        const int hurt = kHurt[k];
        Move* cm = k < 2 && gCrouchMv[0].mot && gCrouchMv[1].mot ? &gCrouchMv[k] : 0;
        const bool ours = (tbl[slot] == mv.mot && mv.mot) || (cm && tbl[slot] == cm->mot);
        const bool oursH = (tbl[hurt] == mv.mot && mv.mot) || (cm && tbl[hurt] == cm->mot);
        if (!ours) {
            mv.orig = tbl[slot];
            mv.origSeq = tbl[slot + 1];
        }
        if (!oursH) {
            mv.origH = tbl[hurt];
            mv.origHSeq = tbl[hurt + 1];
        }
        if (want && mv.mot && mv.orig) {
            fit(k, mv.orig, mv.origSeq);
            Move& use = cm && gCrouched ? *cm : mv;
            if (&use != &mv) {
                fit(k, mv.orig, mv.origSeq, cm);  // crouched: the game's walk's pace, slower
            }
            tbl[slot] = use.mot;
            tbl[slot + 1] = use.seq;
            if (mv.origH) {
                tbl[hurt] = use.mot;  // hurt too (the same movement; the game's hurt ones are slower)
                tbl[hurt + 1] = use.seq;
            }
            if (kNeck[k] && (fresh || !mv.neckOut)) {
                mv.neck[0] = tbl[kNeck[k]];
                mv.neck[1] = tbl[kNeck[k] + 1];
                mv.neckOut = true;
            }
            if (kNeck[k]) {
                tbl[kNeck[k]] = tbl[kNeck[k] + 1] = 0;
            }
        } else {
            // the hurt pair is Leon's own (cPlLeon::setMotion, his archive): a new weapon (weaponInit refills only
            // 0..0x5E) leaves it ours, it goes back to his
            if (oursH) {
                tbl[hurt] = mv.origH;
                tbl[hurt + 1] = mv.origHSeq;
            }
            // the walk's slot and its neck: only when they are still ours. After a new weapon the neck slots hold
            // the new module's, the ones kept aside the old module's, unloaded (device report 19.11.2026: putting
            // them back crashed the game in MotionMoveCore, "Invalid parts 248", on the second change to the shotgun)
            if (ours) {
                tbl[slot] = mv.orig;
                tbl[slot + 1] = mv.origSeq;
                if (kNeck[k] && mv.neckOut) {
                    tbl[kNeck[k]] = mv.neck[0];
                    tbl[kNeck[k] + 1] = mv.neck[1];
                }
            }
            if (ours || fresh) {
                mv.neckOut = false;
            }
        }
    }
    if (want) {
        for (int i = 0; i < kClips; i++) {
            fitClip(i);
        }
    }
    gPlaying = -1;
    gApplied = want ? 1 : 0;
    if (gPassing >= 0) {
        if (want && pl->r_no_0 == 0 && pl->r_no_1 <= 4 && gMove[gPassing].mot) {
            MotionSetCore(pl, &pl->Motion, gMove[gPassing].mot, gMove[gPassing].seq, kSprintBlend, 5, 0);
        }
        gPassing = -1;
    }
    if (want) {
        tactical();
    }
}

bool isClip(const void* m)
{
    for (const Move& c : gClip) {
        if (c.mot && m == (const void*) c.mot) {
            return true;
        }
    }
    return false;
}

bool rightStrike(const Move& m, f32* at);

// The share (0..1) of the step (right foot to right foot) at motion frame `t`; the jog's loop is eight steps long: taken as one,
// the feet jumped between it and the walk or the sprint (DevJunior, 23.12.2026: "pequeños cortes ... al cambiar de estado")
f32 stepShare(const Move& m, f32 t)
{
    f32 first = 0.0f;
    rightStrike(m, &first);
    f32 from = -1.0f, to = -1.0f, last = first;
    for (int i = 0; i < m.nSteps; i++) {
        if (m.steps[i] & 0x4000) {
            continue;
        }
        const f32 at = (f32) (m.steps[i] & 0x3FFF);
        if (at <= t) {
            from = at;
        } else if (to < 0.0f) {
            to = at;
        }
        last = at;
    }
    const f32 whole = (f32) m.last;
    from = from < 0.0f ? last - whole : from;  // before the first one: since the last of the round before
    to = to < 0.0f ? first + whole : to;
    if (to - from < 1.0f) {
        return 0.0f;
    }
    const f32 share = (t - from) / (to - from);
    return share - floorf(share);
}

// The frame of `m` at that share of its first whole step
f32 stepFrame(const Move& m, f32 share)
{
    f32 first = 0.0f;
    rightStrike(m, &first);
    f32 next = first + (f32) m.last;
    for (int i = 0; i < m.nSteps; i++) {
        const f32 at = (f32) (m.steps[i] & 0x3FFF);
        if (!(m.steps[i] & 0x4000) && at > first) {
            next = at;
            break;
        }
    }
    const f32 at = first + share * (next - first);
    return at >= (f32) m.last ? at - (f32) m.last : at;
}

// The key of `dst` with the same foot forward as `from` at its sequence frame `seqFrame` (64ths); -1 when unknown
int phaseKey(const Move& from, u16 seqFrame, const Move& dst)
{
    f32 rf = 0.0f, rt = 0.0f;
    if (!from.last || !dst.last || !rightStrike(from, &rf) || !rightStrike(dst, &rt)) {
        return -1;
    }
    const f32 at = stepFrame(dst, stepShare(from, (f32) seqFrame / 64.0f));
    const int keys = dst.seq[0];
    const int i = (int) (at * (f32) keys / (f32) dst.last + 0.5f);
    return i >= keys ? 0 : i;
}

// Motion `dst` (a loop: gMove or the sprint's clip) taken over from the current one in step, pose and speed blended
void blendInStep(cPlayer* pl, const Move* from, Move& dst)
{
    const int i = from ? phaseKey(*from, pl->Motion.Seq.Frame, dst) : -1;
    MotionSetCore(pl, &pl->Motion, dst.mot, dst.seq, kSprintBlend, 5 | 0x400, i < 0 ? 0 : i);
    if (pl->pMotionB) {
        pl->pMotionB->Brate = 0.0f;
    }
    static int said;
    if (said < 4) {
        said++;
        re4_log("move: %s, at its frame %d of %d (the same foot forward), pose and speed blended over %d frames",
                &dst == &gClip[8] ? "into the sprint" : "out of the sprint into the jog", i, (int) dst.seq[0],
                kSprintBlend);
    }
}

const int kStopHokan = 8;
const bool kStops[12] = {false, true, false, true, false, false, false, false, false, false, true, false};

void play(cPlayer* pl, int i, int hokan = 0)
{
    Move& c = gClip[i];
    // a stop: his speed runs out over the blend (0x400), it broke off in one frame
    MotionSetCore(pl, &pl->Motion, c.mot, c.seq, hokan ? hokan : kStops[i] ? kStopHokan : kClipHokan, kStops[i] ? 5 | 0x400 : 5, 0);
    if (pl->pMotionB) {
        pl->pMotionB->Brate = 0.0f;
    }
    gPlaying = i;
    static int said;
    if (!(said & (1 << i))) {
        said |= 1 << i;
        re4_log("move: the remake's %s (%u frames at %.2f)", kClipNames[i], (unsigned) c.seq[0], (double) c.time);
    }
}

// (DevJunior, 23.12.2026: "al momento de dejar de caminar había un corte brusco al estar idle") The game's routine sets its stand
// (or walk) first and the clip came a frame later, over it: his speed was gone at once, one picture of the loop in between. Here
// the clip is set in the routine's place, before it runs (r_no_2 as it leaves it, its neck): 1 done
bool ahead(cPlayer* pl)
{
    const void* cur = (const void*) pl->Motion.pMot;
    const int r1 = pl->r_no_1;
    const auto is = [cur](const Move& m) { return m.mot && cur == (const void*) m.mot; };
    const bool own = dmMotCk() != 0;
    if (r1 == 0 && pl->r_no_2 == 0) {
        const bool sprints = is(gClip[8]) || is(gClip[9]) || is(gClip[11]);
        const bool jogs = is(gMove[2]) || is(gClip[2]);
        const int i = sprints ? (gClip[10].mot ? 10 : 3) : jogs ? 3 : is(gMove[1]) || is(gClip[0]) ? 1 : -1;
        if (i < 0 || !gClip[i].mot) {
            return false;
        }
        static const int kStarts[3] = {0, 2, 9};
        for (int c : kStarts) {
            if (is(gClip[c])) {  // a start let go: moving again soon goes on in it
                gCutClip = c, gCutFrame = pl->Motion.Seq_frame, gCutAge = 0;
            }
        }
        play(pl, i);
        pl->Neck->init(own ? pl->m_MotTbl[0x3F] : PL_ARC_PTR(pG->pPlayer, 0x40),
                       own ? pl->m_MotTbl[0x40] : PL_ARC_PTR(pG->pPlayer, 0x41), 0);
        pl->r_no_2 = 1;
        gWasMoving = 0;
        return true;
    }
    const bool idles = gGlancing && is(gGlance);
    if (!idles && !is(gMove[0]) && !is(gClip[1]) && !is(gClip[3]) && !is(gClip[10])) {
        return false;
    }
    if ((r1 != 1 || pl->r_no_2 != 0) && (r1 != 3 || (pl->r_no_2 != 0 && pl->r_no_2 != 2))) {
        return false;
    }
    const int i = r1 == 1 ? 0 : gSprintKey && gClip[8].mot ? (gClip[9].mot ? 9 : 2) : 2;
    if (!gClip[i].mot) {
        return false;
    }
    if (gCutAge <= 6 && gCutClip == i) {
        const int keys = gClip[i].seq[0];
        const int k = (int) (gCutFrame + 0.5f);
        MotionSetCore(pl, &pl->Motion, gClip[i].mot, gClip[i].seq, kClipHokan, 5 | 0x400, k >= keys ? keys - 1 : k);
        if (pl->pMotionB) {
            pl->pMotionB->Brate = 0.0f;
        }
        gPlaying = i;
    } else {
        play(pl, i, idles ? 12 : 0);
    }
    gCutClip = -1, gCutAge = 99;
    if (r1 == 1) {
        pl->Neck->init(own ? pl->m_MotTbl[0x39] : PL_ARC_PTR(pG->pPlayer, 0x42),
                       own ? pl->m_MotTbl[0x3A] : PL_ARC_PTR(pG->pPlayer, 0x43), 0);
        pl->r_no_2 = 1;
    } else {
        pl->Neck->init(own ? pl->m_MotTbl[0x41] : PL_ARC_PTR(pG->pPlayer, 0x44),
                       own ? pl->m_MotTbl[0x42] : PL_ARC_PTR(pG->pPlayer, 0x45), 0);
        pl->Waist->reset();
        pl->m_Work0 = 0;
        pl->r_no_2 = 3;
    }
    gWasMoving = i == 9 ? 4 : r1;
    return true;
}

// Before the routines: the clips around the game's own movements (see the head)
void transitions(cPlayer* pl)
{
    const void* cur = (const void*) pl->Motion.pMot;
    const int r1 = pl->r_no_1;
    if (pl->r_no_0 != 0 || r1 > 4) {
        gPlaying = -1;
        gWasMoving = 0;
        return;
    }
    if (gDodgeCarry > 0) {
        // out of a dodge on the move (re4_move_carry): he is moving already, no start clip; standing, no stop clip
        gDodgeCarry--;
        gWasMoving = r1 == 1 || r1 == 3 ? r1 : 0;
        if (gPlaying < 0) {
            return;
        }
    }
    if (gDodgeCarry == 0 && ahead(pl)) {
        return;
    }
    if (gPlaying == 8 && cur == (const void*) gClip[8].mot && (r1 != 3 || !gSprintKey)) {
        // the sprint let go: back to the jog (the run routine), its stop when the game stands him
        if (r1 == 3 && gMove[2].mot) {
            blendInStep(pl, &gClip[8], gMove[2]);
            gPlaying = -1;
            gWasMoving = 3;
            return;
        }
    }
    if (gCutAge < 99) {
        gCutAge++;
    }
    if (gPlaying >= 0) {
        Move& c = gClip[gPlaying];
        if (cur != (const void*) c.mot) {
            if ((gPlaying == 0 || gPlaying == 2 || gPlaying == 9) && cur == (const void*) gMove[0].mot) {
                gCutClip = gPlaying, gCutFrame = gClipFrame, gCutAge = 0;
            }
            gPlaying = -1;  // the game set its own motion: the clip is cut
            if (c.mot == gClip[8].mot) {
                gWasMoving = 4;  // the sprint's stop when the game stands him
            }
        } else {
            gClipFrame = pl->Motion.Seq_frame;
            if (gPlaying == 8) {
                return;  // the sprint's loop plays round until the key or the run ends (below)
            }
            const bool turning = gPlaying >= 4 && gPlaying < 8 && (r1 == 1 || r1 == 3);
            // the last key played, just before the sequence would wrap
            const f32 step = pl->Motion.Seq_speed * pG->Speed;
            const f32 end = (f32) c.seq[0] - (step > 1.0f ? step : 1.0f);
            if (pl->Motion.Seq_frame >= (turning ? (f32) c.seq[0] * kTurnLeave : end)) {
                const int k = r1 == 1 ? 1 : r1 == 3 ? 2 : r1 == 2 ? 3 : 0;
                if (r1 == 3 && gSprintKey && gClip[8].mot) {
                    play(pl, 8);
                    gWasMoving = 4;
                    return;
                }
                if (gMove[k].mot) {
                    // (DevJunior, video 129909, 21.12.2026: "sigue habiendo un momento donde hay un ligero cambio en el
                    // caminado") from key 1, not 0: MotionSetCore takes the key before as the root's last place, so
                    // key 0 gave one picture without any way (50, 0, 51 mm) in the middle of the walk; out of a
                    // start its speed blended in too (0x400)
                    const bool on = !turning && (r1 == 1 || r1 == 3);
                    MotionSetCore(pl, &pl->Motion, gMove[k].mot, gMove[k].seq, kLoopHokan, on ? 5 | 0x400 : 5, 1);
                }
                gPlaying = -1;
                gWasMoving = r1 == 1 || r1 == 3 ? r1 : 0;
            }
            return;
        }
    }
    const bool fresh = pl->Motion.Seq_frame < 3.0f;
    // the start cut by standing a few frames ago and moving again the same way: on from where it was cut
    const int resume = gCutAge <= 6 && fresh && gCutClip >= 0 && gClip[gCutClip].mot && gClip[gCutClip].last
                     ? ((gCutClip == 0 && r1 == 1 && cur == (const void*) gMove[1].mot) ||
                        (gCutClip != 0 && r1 == 3 && cur == (const void*) gMove[2].mot) ? gCutClip : -1)
                     : -1;
    if (resume >= 0) {
        Move& c = gClip[resume];
        const int keys = c.seq[0];
        int k = (int) (gCutFrame + 0.5f);  // Seq_frame: the key
        k = k >= keys ? keys - 1 : k;
        MotionSetCore(pl, &pl->Motion, c.mot, c.seq, kClipHokan, 5, k);
        if (pl->pMotionB) {
            pl->pMotionB->Brate = 0.0f;
        }
        gPlaying = resume;
        gWasMoving = resume == 0 ? 1 : resume == 9 ? 4 : 3;
        gCutClip = -1, gCutAge = 99;
        static int said;
        if (said < 4) {
            said++;
            re4_log("move: the remake's %s cut by standing a moment, on from its frame %.1f", kClipNames[resume],
                    (double) gCutFrame);
        }
        return;
    }
    if (cur == (const void*) gMove[1].mot && gMove[1].mot) {
        if (r1 == 1 && fresh && gWasMoving == 0 && gClip[0].mot) {
            play(pl, 0);
        }
        gWasMoving = 1;
    } else if (cur == (const void*) gMove[2].mot && gMove[2].mot) {
        if (r1 == 3 && gSprintKey && gClip[8].mot) {
            // into the sprint: from standing its start; from the jog or the walk (the game's run routine has just set
            // the jog in step with the walk) the sprint's loop in step, blended (before 21.11.2026: its way in from
            // frame 0, the feet jumped)
            if (fresh && gWasMoving == 0 && gClip[9].mot) {
                play(pl, 9);
            } else {
                blendInStep(pl, &gMove[2], gClip[8]);
                gPlaying = 8;
            }
            gWasMoving = 4;
            return;
        }
        if (r1 == 3 && fresh && gWasMoving == 0 && gClip[2].mot) {
            play(pl, 2);
        }
        gWasMoving = 3;
    } else if (cur == (const void*) gMove[0].mot && gMove[0].mot) {
        if (r1 == 0 && fresh && gWasMoving) {
            const int i = gWasMoving == 4 ? (gClip[10].mot ? 10 : 3) : gWasMoving == 3 ? 3 : 1;
            if (gClip[i].mot) {
                play(pl, i);
            }
        }
        gWasMoving = 0;
    } else {
        gWasMoving = 0;  // another motion (aiming, the back step, an action): no stop's clip after it
    }
}

// The motion frame of a movement's or a clip's first right footstep; false without one
bool rightStrike(const Move& m, f32* at)
{
    for (int i = 0; i < m.nSteps; i++) {
        if (!(m.steps[i] & 0x4000)) {
            *at = (f32) (m.steps[i] & 0x3FFF);
            return true;
        }
    }
    if (!m.nSteps && m.foot[0] != 0xFFFF) {
        *at = (f32) m.foot[0];
        return true;
    }
    return false;
}

// Between the walk and the jog (the run key, L3 or the sprint let go) the game carries the step on: the new motion
// starts at the old one's share of its cycle measured with the run's length for both (pl_R1_Walk / pl_R1_Run: r_no_3
// 4, m_Frame), right for its own walk and run, not for the remake's (the walk's 33 frames, the jog's 181, eight strides,
// the sprint's 18): the feet changed and the motion jumped. Here, before the routine sets it, the remake's motion is
// set at the frame that has the same foot forward, as the routine would (its neck, the run's waist and breath count).
void matchPhase(cPlayer* pl)
{
    if (pl->r_no_0 != 0 || !(pl->r_no_3 & 4)) {
        return;
    }
    const int r1 = pl->r_no_1;
    const int to = r1 == 1 && pl->r_no_2 == 0 ? 1 : r1 == 3 && (pl->r_no_2 == 0 || pl->r_no_2 == 2) ? 2 : 0;
    if (!to || !gMove[to].mot) {
        return;
    }
    const void* cur = (const void*) pl->Motion.pMot;
    const Move* from = cur == (const void*) gMove[1].mot ? &gMove[1] : cur == (const void*) gMove[2].mot ? &gMove[2]
                     : cur == (const void*) gClip[8].mot ? &gClip[8] : 0;
    const Move& dst = gMove[to];
    f32 rf = 0.0f, rt = 0.0f;
    if (!from || from == &dst || !from->last || !dst.last || !rightStrike(*from, &rf) || !rightStrike(dst, &rt)) {
        return;
    }
    const f32 at = stepFrame(dst, stepShare(*from, (f32) pl->Motion.Seq.Frame / 64.0f));
    const int keys = dst.seq[0];
    int i = (int) (at * (f32) keys / (f32) dst.last + 0.5f);
    i = i >= keys ? 0 : i;
    // (23.12.2026: the pose over as many frames as the sprint's, the speed too, not the 5 of the game's own)
    MotionSetCore(pl, &pl->Motion, dst.mot, (void*) dst.seq, kSprintBlend, 5 | 0x400, i);
    const bool own = dmMotCk() != 0;
    if (to == 2) {
        pl->Neck->init(own ? pl->m_MotTbl[0x41] : PL_ARC_PTR(pG->pPlayer, 0x44),
                       own ? pl->m_MotTbl[0x42] : PL_ARC_PTR(pG->pPlayer, 0x45), i);
        pl->Waist->reset();
        pl->m_Work0 = 0;
        pl->r_no_2 = 3;
    } else {
        pl->Neck->init(own ? pl->m_MotTbl[0x39] : PL_ARC_PTR(pG->pPlayer, 0x42),
                       own ? pl->m_MotTbl[0x3A] : PL_ARC_PTR(pG->pPlayer, 0x43), i);
        pl->r_no_2 = 1;
    }
    static int said;
    if (said < 4) {
        said++;
        re4_log("move: %s into the %s at its frame %d of %d (the same foot forward)",
                from == &gMove[1] ? "walk" : from == &gMove[2] ? "jog" : "sprint", to == 2 ? "jog" : "walk", i, keys);
    }
}

// Big weapons (wish of DevJunior, 18.11.2026: "the movement animations do not work with the big weapons"): the
// remake's motions are unarmed; with a rifle or shotgun in both hands Leon moves with the remake's movements (their
// pace, steps, starts, stops, sprint) and his upper body, from the waist up, takes the game's own walk, run, back step
// or stand of that weapon (free_move.cpp re4_legs_overlay with `upper`), in step with the remake's (the first right
// footsteps of both; the sequence's sound of the game's). Until 19.11.2026 the other way round (the game's walk, the
// remake's legs on it): out of step.
extern "C" int re4_legs_overlay(void* pl, void* mot, void* seq, int start, float speed, float at, float legW,
                                float sway, float shift, int upper);
const f32 kHeavyFade = 0.25f;
f32 gHeavyW;
unsigned gCarryFrame;  // the last frame with a gun's carry on his arms
int gCarryKind = -1;    // 0 the TMP's, 1 the shotguns', -1 another
int gHeavyK = 1;

// The share of its cycle where a game's sequence has its first right footstep (its sound 1, 3, 0xE; seqSeCtrl); -1 none
f32 gameStrike(const void* seq)
{
    static const void* last;
    static f32 share = -1.0f;
    if (seq == last) {
        return share;
    }
    last = seq;
    share = -1.0f;
    const u8* s = (const u8*) seq;
    const unsigned n = s ? get16(s) : 0;
    for (unsigned i = 0; i < n; i++) {
        const u8 se = s[4 + i * 4 + 2];
        if (se == 1 || se == 3 || se == 0xE) {
            share = (f32) i / (f32) n;
            break;
        }
    }
    return share;
}

// The movement whose game motion holds the upper body now (0 stand, 1 walk, 2 run, 3 back step), -1 none: one of the
// remake's motions or clips plays in the field's plain routines with a big weapon
// a handgun out with the classic stance loaded (its arms as gPistolCarry)
// (DevJunior, 10.12.2026, a picture of the gun held up before the chest: "con las pistolas quisiera que volviera la
// postura de las manos hacia arriba como en la imagen y solo al caminar y trotar") the classic stance comes back on
// the walk and the jog only (move.dat 0xC9 / 0xCA; pack v71): the stand, the back step and the sprint keep the
// remake's own arms (the sprint with the gun up was the hunched run of 26.11.2026)
bool pistolStance()
{
    return pG && re4_plays_as_leon() && pG->weapon_no != 0 && pistolLike(pG->weapon_no) &&
           (handgunCarry()[1].mot || handgunCarry()[2].mot);
}

// the sprint's clips (its loop, setting off, stopping, from the jog: kClipNames 8..11) play now
bool sprinting(const cPlayer* pl)
{
    for (int i = 8; i < 12; i++) {
        if (gClip[i].mot && (const void*) pl->Motion.pMot == (const void*) gClip[i].mot) {
            return true;
        }
    }
    return false;
}

// Which of the four movements he plays (a clip counts as its own), in the plain routines; -1 none
int playedMove(const cPlayer* pl)
{
    const void* cur = (const void*) pl->Motion.pMot;
    for (int k = 0; k < kMoves; k++) {
        if (cur && cur == (const void*) gMove[k].mot) {
            return k;
        }
    }
    // the clips: the walk's start and stop, the turns in place (the stand), the rest the run's
    // (DevJunior, 22.12.2026, video 130261: "el trotar hace tambalear al final el torso de Leon") the stops (1, 3, 10) are the
    // stand's: with the jog's own the trunk went on jogging over legs that stood already
    static const int kClipMove[kClips] = {1, 0, 2, 0, 2, 2, 0, 0, 2, 2, 0, 2};
    for (int i = 0; i < kClips; i++) {
        if (cur && cur == (const void*) gClip[i].mot) {
            return kClipMove[i];
        }
    }
    return -1;
}

// The motion frame of the movement `mv` that is `left` keys before the one a clip hands over to (its key 1, transitions)
f32 beforeLoop(const Move& mv, f32 left)
{
    const int keys = mv.seq[0];
    if (keys < 2 || !mv.last) {
        return -1.0f;
    }
    f32 at = fmodf(1.0f - left, (f32) keys);
    at = at < 0.0f ? at + (f32) keys : at;
    const int k = (int) at < keys ? (int) at : keys - 1;
    const SEQUENCE_DATA* key = (const SEQUENCE_DATA*) (mv.seq + 2);
    const f32 a = (f32) key[k].Frame / 64.0f, b = k + 1 < keys ? (f32) key[k + 1].Frame / 64.0f : (f32) mv.last;
    const f32 f = a + (b - a) * (at - (f32) k);
    return f < (f32) mv.last ? f : 0.0f;
}

// Where an arm layer of the movement `mv` is: its own frame while it plays; while a clip leads into it (DevJunior, 25.12.2026,
// with the TMP: "al caminar no va sincronizado al principio": the arms ran on by themselves from frame 0 through the walk's start and
// were pulled to the legs' step only as the loop began) so far before it that both come to the loop together; -1 another motion
f32 loopFrame(const cPlayer* pl, const Move& mv)
{
    if ((const void*) pl->Motion.pMot == (const void*) mv.mot) {
        return (f32) pl->Motion.Seq.Frame / 64.0f;
    }
    if (gPlaying < 0 || gPlaying == 8 || gPlaying >= 12 || (const void*) pl->Motion.pMot != (const void*) gClip[gPlaying].mot) {
        return -1.0f;
    }
    const f32 keys = (f32) gClip[gPlaying].seq[0];
    const f32 left = (gPlaying >= 4 && gPlaying < 8 ? keys * kTurnLeave : keys - 1.0f) - pl->Motion.Seq_frame;
    return beforeLoop(mv, left > 0.0f ? left : 0.0f);
}

bool plainRoutine(const cPlayer* pl)
{
    return pl && pl == pPL && pG && gApplied == 1 && on() && gCount && pl->m_MotTbl && pl->r_no_0 == 0 && pl->r_no_1 <= 3;
}

int heavy(cPlayer* pl)
{
    return !plainRoutine(pl) || (light() && !pistolStance()) ? -1 : playedMove(pl);
}

// (DevJunior, 25.12.2026: "no se respeta el estado dañado al cambiar de armas y a veces de lugar") hurt (the game's own
// measure, dmMotCk): the movement whose hurt upper body of the game's (the hand on his wound) goes over the remake's
// legs, whatever he holds and wherever he is; -1 none: whole, crouched, sprinting, another action
const Move* hurtWalk(int k)
{
    const int w = pG->weapon_no;
    if (w == 0xD) {
        return 0;  // the rocket launcher rests on his shoulder: the game's
    }
    const Move& m = gHurtWalk[w == 0 || w == 0x10 ? 0 : pistolLike(w) || throwable(w) ? 1 : 2][k];
    return m.mot && m.last ? &m : 0;
}

int hurtMove(cPlayer* pl)
{
    if (!plainRoutine(pl) || dmMotCk() || gCrouched || !re4_plays_as_leon() || sprinting(pl)) {
        return -1;
    }
    const int k = playedMove(pl);
    if (k >= 0 && hurtWalk(k)) {
        return k;
    }
    return k >= 0 && gMove[k].origH && gMove[k].origHSeq && gMove[k].origH != (void*) gMove[k].mot ? k : -1;
}

// The place in the game's motion (its sequence `seq`) at the remake's step: the remake's share of its cycle from its
// first right footstep, the game's from its own; -1 (the stand and the clips): the game's runs on by itself
f32 inStep(const cPlayer* pl, int k, const Move& mv, const void* seq)
{
    const u8* gseq = (const u8*) seq;
    const unsigned gkeys = gseq ? get16(gseq) : 0;
    const f32 now = loopFrame(pl, mv);
    if (k < 1 || now < 0.0f || !gkeys || !mv.last) {
        return -1.0f;
    }
    f32 rt = 0.0f;
    f32 share = now / (f32) mv.last;
    const f32 gs = gameStrike((void*) seq);
    if (gs >= 0.0f && rightStrike(mv, &rt)) {
        share += gs - rt / (f32) mv.last;
    }
    share -= floorf(share);
    return share * (f32) gkeys;
}

int gHurtK;     // the movement whose hurt upper body is on him
f32 gHurtW;     // how much of it

// The hurt upper body: 1 posed, 0 not hurt (heavyUpper goes on)
int hurtUpper(cPlayer* pl)
{
    const int k = hurtMove(pl);
    if (k >= 0) {
        gHurtK = k;
        gHurtSet = hurtWalk(k);
    } else if (!plainRoutine(pl)) {
        gHurtW = 0.0f;  // the aim, a blow, a door: at once, its first frames are its own
        return 0;
    }
    gHurtW += k >= 0 ? kHeavyFade : -kHeavyFade;
    gHurtW = gHurtW > 1.0f ? 1.0f : gHurtW < 0.0f ? 0.0f : gHurtW;
    const Move& mv = gMove[gHurtK];
    const Move* const re6 = gHurtSet;
    if (gHurtW <= 0.0f || !pl->pList || (!re6 && (!mv.origH || !mv.origHSeq))) {
        gHurtW = 0.0f;
        return 0;
    }
    static int said = -1;
    if (k >= 0 && said != (int) pG->weapon_no) {
        said = pG->weapon_no;
        re4_log("move: hurt (life %d), %s hurt upper body over the %s, weapon %d, r%03x", (int) pG->pl_life,
                re6 ? "RE6's" : "the game's", kNames[k], (int) pG->weapon_no, pG->room_id);
    }
    if (re6) {
        f32 cat = loopFrame(pl, mv);
        if (cat >= 0.0f && mv.last) {
            cat *= (f32) re6->last / (f32) mv.last;
        }
        return re4_legs_overlay(pl, re6->mot, (void*) re6->seq, 0, 1.0f, cat, gHurtW, 0.0f, 0.0f, 1);
    }
    return re4_legs_overlay(pl, mv.origH, mv.origHSeq, 0, 1.0f, inStep(pl, k, mv, mv.origHSeq), gHurtW, 0.0f, 0.0f, 1);
}

// After the routines: the big weapon's upper body (see heavy); 1 when posed
int heavyUpper(cPlayer* pl)
{
    if (hurtUpper(pl)) {
        gHeavyW = heavy(pl) >= 0 ? gHurtW : 0.0f;  // healed: the weapon's own carrying goes on from there
        return 1;
    }
    // a long idle has the handgun's arms in it: the layer waits. At its end he stands as the layer has him, it goes on whole; out
    // of the middle (he walks off) it comes in slowly
    static bool idled, slowly;
    static f32 idleAt;
    if (gGlance.mot && gGlancing && pistolStance() && pl && (const void*) pl->Motion.pMot == (const void*) gGlance.mot) {
        idled = true;
        idleAt = pl->Motion.Seq_frame;
        gHeavyK = 0;
        gHeavyW = 1.0f;
        return 0;
    }
    if (idled) {
        idled = false;
        slowly = idleAt < (f32) gGlance.seq[0] - 5.0f;
        gHeavyW = slowly ? 0.0f : 1.0f;
    }
    int k = heavy(pl);
    // (DevJunior, 22.12.2026: "la animación de moverme con la pistola, que sea algo similar a la del 4 original pero con
    // mejoras") a pack with 0xC8 (port/tools/pistol_original_carry.py): the disc's hold by the shoulder on every movement
    // but the sprint, from the waist up
    const Move* const carried = handgunCarry();
    const bool original = carried[0].mot != 0;
    if (k >= 0 && pistolStance() && ((!original && k != 1 && k != 2) || !carried[k].mot || sprinting(pl))) {
        k = -1;  // the handgun's stance only on the walk and the jog: the arms fade back to the remake's own
    }
    if (k >= 0) {
        gHeavyK = k;
    }
    // (DevJunior, 03.12.2026, a video: "al disparar hay un error de animaciones raro": the classic stance's arms,
    // the gun up, faded out over the aim's first frames) out of the plain routines the stance's arms go at once
    if (k < 0 && pistolStance() && pl && (pl->r_no_0 != 0 || pl->r_no_1 > 3)) {
        gHeavyW = 0.0f;
    }
    slowly = slowly && k >= 0 && gHeavyW < 1.0f;
    const f32 fadeIn = slowly ? 0.1f : kHeavyFade;
    gHeavyW = k >= 0 ? (gHeavyW + fadeIn > 1.0f ? 1.0f : gHeavyW + fadeIn)
                     : (gHeavyW - kHeavyFade < 0.0f ? 0.0f : gHeavyW - kHeavyFade);
    const Move& mv = gMove[gHeavyK];
    if (pistolStance() && gHeavyW > 0.0f && pl && pl->pList && pl->m_MotTbl) {
        // the handgun's classic stance: its arm layer over the remake's movement (the torso, hips and legs the remake's)
        const Move& pm = carried[gHeavyK];
        if (pm.mot && pm.last == mv.last) {
            const f32 cat = loopFrame(pl, mv);
            static bool saidPistol;
            if (!saidPistol) {
                saidPistol = true;
                re4_log("move: the handgun in the classic stance (weapon %d, its %s)", (int) pG->weapon_no,
                        kNames[gHeavyK]);
            }
            return re4_legs_overlay(pl, pm.mot, (void*) pm.seq, 0, 1.0f, cat, gHeavyW, 0.0f, 0.0f, original ? 1 : 2);
        }
        return 0;
    }
    if (gHeavyW <= 0.0f || !pl || !pl->pList || !pl->m_MotTbl || !mv.orig || light()) {
        gHeavyW = 0.0f;
        return 0;
    }
    // the game's motion at the remake's step: the remake's share of its cycle from its first right footstep, the game's
    // from its own; the stand and the clips: the game's runs on by itself
    const f32 at = inStep(pl, k, mv, mv.origSeq);
    // the shotgun: the remake's own carrying (its arm layer over the remake's movement, the same frames: in step)
    // (DevJunior, 18.12.2026, report buganimsniper and video 129404: the bolt-action rifle (9) floated across the hips
    // and over the shoulder with the remake's carry and reload) the bolt-action rifle: the game's upper body and reload
    // (31.12.2026, DevJunior: "utiliza la de la escopeta y sniper del mod") with RE6's set it holds the rifle as the semi-auto one
    // (their grips lie 30 mm apart); the mod has no reload of its own for it, that stays the game's
    const int lset = pG->weapon_no == 0xB ? 0 : pG->weapon_no == 0xA || (pG->weapon_no == 9 && gLongSet) ? 2 : -1;
    const Move& cm = lset >= 0 ? gLongCarry[lset][gHeavyK] : gCarry[gHeavyK];
    // (DevJunior, 10.12.2026: "la Thompson chicago ... quisiera que tenga las animaciones al estilo de la escopeta pero
    // que la animación de disparo y de recargas sean del original") the Chicago Typewriter carried as the shotgun on
    // the move and standing (its arms in both hands); aiming, firing and reloading stay its own. Its weapon_no is 0xC
    // (item 0x34, item.cpp wep_info); 0x21 is the Striker's (item 0x94): until the device report of 10.12.2026 06:59
    // ("las animaciones de la Chicago no son las nuevas ... algo similar con la sniper y armas especiales pesadas") the
    // Chicago had the game's upper body. Now every shotgun (7 the shotgun, 8 the Riot Gun, 0x21 the Striker), the
    // Chicago (0xC) and the heavy special weapons (0xD the rocket launcher, 0xE the mine thrower) carry as the shotgun,
    // the TMP and the rifles their own sets
    const int w = pG->weapon_no;
    // (DevJunior, 10.12.2026, two videos: "hay error en el lanza cohetes y la striker para moverse, trotar y correr e
    // idle") the rocket launcher (0xD, held at its grip over the shoulder) and the Striker (0x21, held at its pistol
    // grip) do not sit in the shotgun's hands: the game's upper body again
    const bool shotgunLike = w == 7 || w == 8 || w == 0xC || w == 0xE;
    static u64 saidWeapon;  // per weapon_no: what it got, once (the device's log names every weapon's path)
    const u64 bit = (u64) 1 << (w & 63);
    if ((shotgunLike || lset >= 0) && cm.mot && cm.last == mv.last) {
        f32 cat = loopFrame(pl, mv);
        gCarryFrame = re4_pad_frame();
        gCarryKind = lset == 0 ? 0 : shotgunLike ? 1 : -1;
        if (gLongSet && gClip[8].mot && gClip[8].last && (const void*) pl->Motion.pMot == (const void*) gClip[8].mot) {
            cat = (f32) pl->Motion.Seq.Frame / 64.0f * (f32) cm.last / (f32) gClip[8].last;  // RE6's sprint and jog: one gait
        }
        if (!(saidWeapon & bit)) {
            saidWeapon |= bit;
            re4_log("move: weapon %d carried as the remake's %s (its %s)", w,
                    lset == 0 ? "TMP carry" : lset == 1 ? "bolt rifle carry" : lset == 2 ? "semi-auto rifle carry"
                                                                                : "shotgun",
                    kNames[gHeavyK]);
        }
        // the arms only (2): the torso, neck and head move with the remake's movement that plays (the sprint, the starts,
        // stops and turns too), the arms hold the gun as the remake's layer does
        return re4_legs_overlay(pl, cm.mot, (void*) cm.seq, 0, 1.0f, cat, gHeavyW, 0.0f, 0.0f, 2);
    }
    if (!(saidWeapon & bit)) {
        saidWeapon |= bit;
        re4_log("move: weapon %d: the remake's movements, the game's upper body (its %s; carry %s, %u frames, the "
                "movement's %u)", w, kNames[gHeavyK], cm.mot ? "loaded" : "missing", (unsigned) cm.last,
                (unsigned) mv.last);
    }
    return re4_legs_overlay(pl, mv.orig, mv.origSeq, 0, 1.0f, at, gHeavyW, 0.0f, 0.0f, 1);
}

// The switch or the pack changed while Leon walks: the table follows (in the field's plain routines only)
// a switch's sequence: its frames at its own pace (two of the remake's frames a game frame), no events
void crouchClipSeq(Move& c)
{
    const int keys = c.last < 2 ? 2 : c.last > kSeqMax ? kSeqMax : c.last;
    memset(c.seq, 0, sizeof(c.seq));
    c.seq[0] = (u16) keys;
    SEQUENCE_DATA* key = (SEQUENCE_DATA*) (c.seq + 2);
    for (int k = 0; k < keys; k++) {
        key[k].Frame = (u16) ((f32) k * (f32) c.last / (f32) (keys - 1) * 64.0f + 0.5f);
    }
}

bool crouchable(cPlayer* pl)
{
    return pl->r_no_0 == 0 && (pl->r_no_1 == 0 || pl->r_no_1 == 1) && !pl->stat.check(cPlayer::F_EVENT) &&
           !StaFlagChk(pG, STA_EVENT) && !StaFlagChk(pG, STA_SUB_SCRN);
}

// The crouch key and the state (see the head); before the routines
void crouch(cPlayer* pl, bool want)
{
    const int presses = gCrouchPresses.exchange(0);
    const bool have = want && gCrouchMv[0].mot && gCrouchMv[1].mot && gApplied == 1;
    bool to = gCrouched;
    if (presses & 1) {
        to = !gCrouched;
        if (to && (!have || !crouchable(pl))) {
            static int said;
            if (said < 4) {
                said++;
                re4_log("move: crouch: not now (%s; routine %d/%d)", have ? "he is busy" : "no crouching in move.dat",
                        (int) pl->r_no_0, (int) pl->r_no_1);
            }
            to = false;
        }
    }
    const bool aims = pl->r_no_0 == 0 && pl->r_no_1 == 6;
    if (gCrouched && (!have || !crouchable(pl))) {
        to = false;  // running, aiming, the knife, a dodge, a hit, an event: up again
        if (have && aims) {
            re4_cover_peek(pl);  // out of low cover to aim over it (runtime/cover.cpp)
        }
    } else if (!gCrouched && have && !to &&
               re4_cover_return(pl, aims, crouchable(pl) && !(Key.on & 0x10), (presses & 1) || (!aims && !crouchable(pl)))) {
        to = true;  // the aim key let go: down behind it again
    }
    if (gCrouchClipNow >= 0) {
        Move& c = gCrouchClip[gCrouchClipNow];
        if ((const void*) pl->Motion.pMot != (const void*) c.mot) {
            gCrouchClipNow = -1;  // the game set its own motion
        } else if (pl->Motion.Seq_frame >= (f32) c.seq[0] - 2.0f && pl->r_no_1 == 0 && pl->m_MotTbl) {
            MotionSetCore(pl, &pl->Motion, pl->m_MotTbl[0], pl->m_MotTbl[1], kLoopHokan, 5, 0);
            gCrouchClipNow = -1;
        }
    }
    if (to == gCrouched) {
        return;
    }
    gCrouched = to;
    if (to) {
        gJog = false;  // crouched he walks
    }
    apply(pl, false);
    gPlaying = -1;
    const int i = to ? 0 : 1;
    if (pl->r_no_0 == 0 && pl->r_no_1 == 0 && gCrouchClip[i].mot) {
        crouchClipSeq(gCrouchClip[i]);
        MotionSetCore(pl, &pl->Motion, gCrouchClip[i].mot, gCrouchClip[i].seq, kClipHokan, 5, 0);
        gCrouchClipNow = i;
    } else if (pl->r_no_0 == 0 && (pl->r_no_1 == 0 || pl->r_no_1 == 1) && pl->m_MotTbl) {
        const int slot = pl->r_no_1 == 1 ? 2 : 0;
        MotionSetCore(pl, &pl->Motion, pl->m_MotTbl[slot], pl->m_MotTbl[slot + 1], kCrouchHokan, 5, 0);
        gCrouchClipNow = -1;
    }
    if (pl->pMotionB) {
        pl->pMotionB->Brate = 0.0f;
    }
    re4_log("move: crouch: %s (%s)", to ? "down" : "up", presses & 1 ? "the key" : "he does something else");
}

// (DevJunior, 31.12.2026: "si, pero que no sea brusco el cambio") with a handgun held low RE6's long idles (id_pb, and id_p1
// going on in id_p2; port/tools/re6_long_idle.py): their first and last pose is the stand's, blended over kGlanceHokan frames;
// walking off out of one goes through the walk's start as from the stand. Not while he is hurt (his hand is on the wound).
// Leon standing with nothing in his hands (DevJunior, 22.12.2026, RE6's: "poses sin arma"): after kGlanceWait frames of the
// remake's stand one of RE6's idles where he looks about (the pack's fists.dat id_b / id_c / id_d,
// port/tools/re6_moves_pack.py), never the last one again; then the stand. Any movement ends it as it does the stand.
const int kGlanceWait = 210;
const int kGlanceHokan = 16;
int gGlanceIdle, gGlanceLast = -1;
bool gGlanceMore;  // id_p1 plays: id_p2 after it

bool glanceClip(cPlayer* pl, const char* name, int hokan)
{
    unsigned last = 0, safe = 0, cancel = 0;
    const int own = strcmp(name, "id_pb") == 0 ? 0 : strcmp(name, "id_p1") == 0 ? 1 : strcmp(name, "id_p2") == 0 ? 2 : -1;
    u8* mot = own >= 0 ? gIdle[own] : (u8*) re4_fists_clip(name, &last, &safe, &cancel);
    last = own >= 0 ? gIdleLast[own] : last;
    if (!mot || last < 10) {
        return false;
    }
    memset(&gGlance, 0, sizeof(gGlance));
    gGlance.mot = mot;
    gGlance.last = (u16) last;
    crouchClipSeq(gGlance);
    MotionSetCore(pl, &pl->Motion, gGlance.mot, gGlance.seq, hokan, 5, 0);
    gGlancing = true;
    static int said;
    if (said < 6) {
        said++;
        re4_log("move: standing, weapon %d: %s, %u frames", (int) pG->weapon_no, name, last);
    }
    return true;
}

void glance(cPlayer* pl, bool want)
{
    const int held = re4_move_holds();
    const bool stands = want && gApplied == 1 && !gCrouched && gCrouchClipNow < 0 && pl->r_no_0 == 0 && pl->r_no_1 == 0 &&
                        pl->m_MotTbl && (held == 0 || (held == 2 && gBareOn && gLowSet)) && dmMotCk() && !StaFlagChk(pG, STA_EVENT) && !StaFlagChk(pG, STA_SUB_SCRN);
    if (gGlancing) {
        if ((const void*) pl->Motion.pMot != (const void*) gGlance.mot) {
            gGlancing = false;  // he does something else
        } else if (!stands || pl->Motion.Seq_frame >= (f32) gGlance.seq[0] - 2.0f) {
            if (stands && gGlanceMore) {
                gGlanceMore = false;
                if (glanceClip(pl, "id_p2", 2)) {
                    return;
                }
            }
            if (pl->m_MotTbl) {
                MotionSetCore(pl, &pl->Motion, pl->m_MotTbl[0], pl->m_MotTbl[1], kGlanceHokan, 5, 0);
            }
            gGlancing = false;
        } else if (pl->pMotionB) {
            pl->pMotionB->Brate = 0.0f;
        }
        gGlanceIdle = 0;
        return;
    }
    if (!stands || !gMove[0].mot || (const void*) pl->Motion.pMot != (const void*) gMove[0].mot) {
        gGlanceIdle = 0;
        return;
    }
    if (++gGlanceIdle < kGlanceWait) {
        return;
    }
    gGlanceIdle = 0;
    static const char* const kClip[3] = {"id_b", "id_c", "id_d"};
    static unsigned seed = 7;
    seed = seed * 1664525u + 1013904223u;
    gGlanceMore = false;
    if (held == 2) {
        static bool two;
        two = !two;
        gGlanceMore = !two;
        glanceClip(pl, two ? "id_pb" : "id_p1", kGlanceHokan);
        return;
    }
    const int k = gGlanceLast < 0 ? (int) ((seed >> 16) % 3u) : (gGlanceLast + 1 + (int) ((seed >> 16) % 2u)) % 3;
    if (glanceClip(pl, kClip[k], kGlanceHokan)) {
        gGlanceLast = k;
    }
}

void watch(unsigned)
{
    if (!pPL || !pG || !re4_plays_as_leon() || gApplied < 0) {
        return;
    }
    load();
    const bool want = on() && fits() && gCount;
    if (gApplied == 1 && pPL->pMotionB) {  // one of the remake's motions plays: no blend with a game's variant
        for (const Move& mv : gMove) {
            if (mv.mot && (void*) pPL->Motion.pMot == (void*) mv.mot) {
                pPL->pMotionB->Brate = 0.0f;
            }
        }
        if (isClip((const void*) pPL->Motion.pMot)) {
            pPL->pMotionB->Brate = 0.0f;
        }
        for (const Move& mv : gCrouchMv) {
            if (mv.mot && (void*) pPL->Motion.pMot == (void*) mv.mot) {
                pPL->pMotionB->Brate = 0.0f;
            }
        }
    }
    // the jog (L3) is a state (DevJunior, 18.11.2026: "pressed it is on, pressed again off, and it goes when you stop
    // completely"): it ends once he has stood (the footwork routine) for a few frames; aiming or reloading on the move
    // keep it
    if (pPL->r_no_0 != 0 || pPL->r_no_1 != 0) {
        gJogIdle = 0;
    } else if (++gJogIdle > kJogIdle) {
        gJogIdle = kJogIdle;
        gJogPresses = 0;
        if (gJog) {
            gJog = false;
            re4_log("move: L3: walk (he stopped)");
        }
    }
    crouch(pPL, want);
    glance(pPL, want);
    // the pack's camera.cfg [move] changed (CubeEvil4 Studio): the movements fitted anew once he stands
    static int tuneSeen = -1;
    const int tune = re4_move_tune_version();
    if (tune != tuneSeen && gApplied == 1 && want && pPL->r_no_0 == 0 && pPL->r_no_1 == 0) {
        if (tuneSeen >= 0) {
            apply(pPL, false);
            pPL->r_no_2 = 0;
            pPL->r_no_3 = 0;
            re4_log("move: camera.cfg [move]: walk %.0f %%, jog %.0f %%, sprint %.0f %%, turns %.0f %%, crouched %.0f %%",
                    (double) (re4_move_tune(0) * 100.0f), (double) (re4_move_tune(1) * 100.0f),
                    (double) (re4_move_tune(2) * 100.0f), (double) (re4_move_tune(3) * 100.0f),
                    (double) (re4_move_tune(5) * 100.0f));
        }
        tuneSeen = tune;
    }
    if (gApplied == 1 && want) {
        matchPhase(pPL);
        if (!gCrouched && gCrouchClipNow < 0) {
            transitions(pPL);  // crouched: no start, stop or turn clips of the upright walk
        }
    } else {
        gPlaying = -1;
        gWasMoving = 0;
    }
    if ((want ? 1 : 0) != gApplied && pPL->r_no_0 == 0 && pPL->r_no_1 == 0) {
        apply(pPL, false);
        pPL->r_no_2 = 0;  // the footwork sets its motion anew
        pPL->r_no_3 = 0;
    }
}

}  // namespace

extern "C" {

// mod_preload.cpp: read now if it is not yet; 1 there, 0 no pack has one, -1 it could not be read (tried again)
int re4_move_preload(void)
{
    load();
    return gMissed ? -1 : gCount > 0;
}

void re4_move_set(int v)
{
    v = v ? 1 : 0;
    if (gOn.exchange(v) != v) {
        re4_log("move: the remake's movements %s (a mod pack's melee/move.dat)", v ? "on" : "off");
    }
}

// Patch 0923 (cPlayer::weaponInit): the weapon's module has filled the motion table
void re4_move_table(void* p)
{
    static bool hooked = false;
    if (!hooked) {
        hooked = true;
        re4_add_play_hook(watch);
    }
    cPlayer* pl = (cPlayer*) p;
    if (!pG || !re4_plays_as_leon()) {
        return;
    }
    apply(pl, true);
}

// free_move.cpp re4_player_input, each frame before his routine. (DevJunior, 23.12.2026: "Leon esta haciendo animaciones de
// movimiento clásicas en las de movimiento de las granadas") With a grenade in hand every interruption (cPlayer::interrupt: a
// dodge, a hit, an event) has the grenade's module fill his movement table again: the game's stand, walk and run until the next
// weapon. The remake's go back in at once
// (DevJunior, 31.12.2026: "volvieron a perderse las animaciones de Leon dañado") The hurt pairs (kHurt) too: they are Leon's
// own, filled by cPlLeon::setMotion, which at a room's start comes after the weapon's module and so after the remake's. Hurt
// before any change of weapon he then walked as the game's hurt Leon, without RE6's
void re4_move_table_check(void* p)
{
    cPlayer* pl = (cPlayer*) p;
    if (!pl || !pl->m_MotTbl || gApplied != 1 || !pG || !re4_plays_as_leon() || !on() || !fits()) {
        return;
    }
    bool gone = false, goneHurt = false;
    for (int k = 0; k < kMoves; k++) {
        for (int h = 0; h < 2; h++) {
            const void* have = pl->m_MotTbl[h ? kHurt[k] : kSlots[k]];
            const bool ours = have == (const void*) gMove[k].mot || (k < 2 && gCrouchMv[k].mot && have == (const void*) gCrouchMv[k].mot);
            (h ? goneHurt : gone) |= gMove[k].mot && have && !ours;
        }
    }
    if (!gone && !goneHurt) {
        return;
    }
    const void* cur = (const void*) pl->Motion.pMot;
    int plays = -1;
    for (int k = 0; k < kMoves; k++) {
        plays = cur && (cur == (const void*) pl->m_MotTbl[kSlots[k]] || cur == (const void*) pl->m_MotTbl[kHurt[k]]) ? k : plays;
    }
    apply(pl, gone);  // (only the hurt ones: the neck's slots stay as they are)
    if (plays >= 0 && pl->r_no_0 == 0 && pl->r_no_1 <= 4 && gMove[plays].mot) {
        MotionSetCore(pl, &pl->Motion, gMove[plays].mot, gMove[plays].seq, kSprintBlend, 5, 0);
    }
    static int said;
    if (said < 6) {
        said++;
        re4_log("move: weapon 0x%x: the game's %s movements were back: the remake's again", (unsigned) pG->weapon_no,
                gone ? "own" : "hurt");
    }
}

// runtime/free_move.cpp (before it turns Leon toward the stick; `diff` the stick's direction against his heading,
// radians, positive to his left; `armed`: the stick held firmly back for a few frames, free_move.cpp): 1 = a turn
// about plays (he keeps his heading, the clip turns him)
// The app's "Remake movement" (runtime/ashley_ladder.cpp: Ashley's own way down ladders goes with it)
int re4_move_on(void) { return on() ? 1 : 0; }

// runtime/free_move.cpp: the shotgun in his hands has move.dat's tactical motions
int re4_move_tactical(void) { return tacticalNow() ? 1 : 0; }
void re4_move_gun_rest(int left) { gunRest(left != 0); }
// runtime/shells.cpp: Leon's motion of the tactical reload at that level (0 none)
void* re4_move_tactical_reload(int level)
{
    return tacticalNow() && level >= 0 && level <= 2 ? gTac[0x26 + 2 * level - kTacFirst] : 0;
}

int re4_move_turn(void* p, float diff, int armed)
{
    cPlayer* pl = (cPlayer*) p;
    if (!pl || gApplied != 1 || !on() || pl->r_no_0 != 0) {
        return 0;
    }
    const void* cur = (const void*) pl->Motion.pMot;
    if (gPlaying >= 0 && gPlaying != 8) {
        return gPlaying >= 4 && gPlaying < 8 && cur == (const void*) gClip[gPlaying].mot;
    }
    if (!armed || fabsf(diff) < kTurnStart) {
        return 0;
    }
    const bool left = diff > 0.0f;
    if (pl->r_no_1 == 3 && gMove[2].mot && gClip[left ? 4 : 5].mot &&
        (cur == (const void*) gMove[2].mot || (gClip[8].mot && cur == (const void*) gClip[8].mot))) {
        play(pl, left ? 4 : 5);
        return 1;
    }
    if (pl->r_no_1 == 0 && gClip[left ? 6 : 7].mot &&
        ((gMove[0].mot && cur == (const void*) gMove[0].mot) || cur == (const void*) gClip[1].mot ||
         cur == (const void*) gClip[3].mot)) {
        play(pl, left ? 6 : 7);
        return 1;
    }
    return 0;
}

// free_move.cpp re4_player_after_routine (after the routines, when "Move while aiming" walks no legs): the remake's
// legs under a big weapon; 1 when they are posed
// runtime/free_move.cpp (the legs while aiming, wish of DevJunior, 21.11.2026: "the movements to the sides"): for
// the move relative to the aim (sx right, sy forward, both -1..1) Leon's own side step of the remake (left, right,
// forward-left, back-right; forward-right and back-left mirrored when his model has the flip table, else the nearest
// one of the others): its motion, sequence, Mot_attr flip (0x40), the speed to play it at for `want` mm a frame, and
// the key to start at with the same foot forward as `cur` at `curFrame` (sequence frames). 0: forward or back (the
// caller's walk and back step), or no side steps.
int re4_move_strafe(void* p, float sx, float sy, float want, const void* cur, float curFrame, void** mot, void** seq,
                    int* flip, float* speed, int* start)
{
    static int last = -1;
    cPlayer* pl = (cPlayer*) p;
    if (!pl || !on() || !gClip[12].mot || !gClip[13].mot) {
        last = -1;
        return 0;
    }
    // 0 forward, 90 right, -90 left, 180 back; a sector of 45 degrees each, kept 10 degrees beyond its edge
    const f32 a = atan2f(sx, sy) * 57.29578f;
    static const f32 kMid[8] = {0.0f, 45.0f, 90.0f, 135.0f, 180.0f, -135.0f, -90.0f, -45.0f};
    int sector = (int) floorf((a + 22.5f) / 45.0f);
    sector = ((sector % 8) + 8) % 8;
    if (last >= 0 && last != sector) {
        f32 d = a - kMid[last];
        d -= d > 180.0f ? 360.0f : d < -180.0f ? -360.0f : 0.0f;
        if (fabsf(d) < 32.5f) {
            sector = last;
        }
    }
    last = sector;
    // sector -> clip (-1: the caller's), mirrored
    static const int kClip[8] = {-1, 14, 13, 15, -1, 15, 12, 14};
    static const bool kFlip[8] = {false, true, false, false, false, true, false, false};
    int c = kClip[sector];
    bool mirror = kFlip[sector];
    if (c >= 0 && mirror && !pl->pXFlip) {
        c = sector == 1 ? 13 : 12;  // forward-right: right; back-left: left
        mirror = false;
    }
    if (c < 0 || !gClip[c].mot) {
        return 0;
    }
    Move& m = gClip[c];
    f32 dx = 0.0f, dz = 0.0f;
    const f32 per = travel(m.mot, &dx, &dz) && m.last ? sqrtf(dx * dx + dz * dz) / (f32) m.last : 0.0f;
    *speed = per > 1.0f ? want / per : 1.0f;
    *speed = *speed < 0.3f ? 0.3f : *speed > 1.6f ? 1.6f : *speed;
    *mot = m.mot;
    *seq = m.seq;
    *flip = mirror ? 0x40 : 0;
    const Move* from = 0;
    for (int i = 12; i < 16; i++) {
        if (gClip[i].mot && cur == (const void*) gClip[i].mot) {
            from = &gClip[i];
        }
    }
    const int k = from && from != &m ? phaseKey(*from, (u16) (curFrame * 64.0f), m) : -1;
    *start = k < 0 ? 0 : k;
    static int said;
    if (!(said & (1 << c))) {
        said |= 1 << c;
        re4_log("move: the remake's %s while aiming%s (%u frames, %.0f mm a frame of its own, played at %.2f)",
                kClipNames[c], mirror ? " (mirrored)" : "", (unsigned) m.last, (double) per, (double) *speed);
    }
    return 1;
}

// (patch 0984) the row 0x70 the Studio made from motion `mot`, 0 none. (14.12.2026) The row names the weapon's motion
// by its WEP index k (+6 0xFF00 | k) and the low half of its place in the archive (+8, PlArc ofs[k]): the motion of the
// weapon in hand at that index and place. The checksum of the disc's bytes the Studio wrote until then never met the
// motion in memory (formats_model.cpp turns it into the host's byte order, MotionSetCore its offsets into pointers;
// DevJunior's report 20261214-011905); such rows stay unused.
u8* studioPose(const void* mot)
{
    if (!mot || gWepPoses == 0 || !pG || !pG->pWep) {
        return 0;
    }
    const PlArc* arc = pG->pWep;
    for (int i = 0; i < gWepPoses; i++) {
        const u32 sum = gWepPose[i].sum;
        if ((sum >> 24) != 0xFF) {
            continue;
        }
        const u32 k = (sum >> 16) & 0xFF;
        const u32 at = arc->ofs[k];
        if ((at & 0xFFFF) == (sum & 0xFFFF) && at != 0 && (const u8*) arc + at == (const u8*) mot) {
            return gWepPose[i].mot;
        }
    }
    return 0;
}

// (patch 0984) cMot3::set's motion `mot` for `model`: Leon's as the mods' move.dat has it edited (a row 0x70 whose
// checksum is this motion's), else itself
void* re4_move_wep_pose(void* model, void* mot)
{
    if (!mot || gWepPoses == 0 || !pG || !re4_plays_as_leon() || model != (void*) pPL || !on()) {
        return mot;
    }
    u8* own = studioPose(mot);
    if (!own) {
        return mot;
    }
    static const void* told[8];
    bool said = false;
    for (const void* t : told) said |= t == own;
    if (!said) {
        for (const void*& t : told) {
            if (t == 0) {
                t = own;
                break;
            }
        }
        re4_log("move: a weapon pose edited in the Studio");
    }
    return own;
}

// (patch 0985, cam_qfps.cpp checkCameraType) the mods' move.dat holds Leon's TMP at the shoulder: the shotgun's camera
int re4_move_tmp_shouldered(void)
{
    return pG && re4_plays_as_leon() && gTmpAim[0] && gTmpAim[1] && gTmpAim[2] && on() ? 1 : 0;
}

// (patch 0983) Leon's TMP: its aim pose k (0 down, 1 level, 2 up; 3 the draw, 4 the lowering, when there) of the mods' move.dat, all
// three or none (a mot3 of two kinds would blend a hip and a chest pose)
void* re4_move_tmp_aim(int weapon, int k, void* mot)
{
    if (k >= 5 && k < 8 && (!gTmpAim[5] || !gTmpAim[6] || !gTmpAim[7])) {
        k -= 5;  // no recoil in the pack: the aim held
    }
    if (weapon != 0xB || k < 0 || k > 7 || (k >= 3 && !gTmpAim[k]) || !mot || !on() || !gTmpAim[0] || !gTmpAim[1] || !gTmpAim[2]) {
        return mot;
    }
    if (studioPose(mot)) {
        return mot;  // (13.12.2026) the TMP's own pose edited in the Studio (patch 0984) wins
    }
    static bool told;
    if (!told) {
        told = true;
        re4_log("move: the TMP aims before the chest (move.dat 0xDC..0xDE)");
    }
    return gTmpAim[k];
}

// Patch 0944 (pl_shotgun.cpp wep07_r2_reload, the game thread): the motion of the shotgun's reload at `level`: the
// remake's (Leon's own, the game's length) for the shotgun (weapon_no 7) when move.dat has it and the remake's movements
// are on, else the game's `mot`. Only when the game's motion is as long as the one it was made for (another disc or
// another pack: the game's).
// Patch 0956 (pl_handgun.cpp wep02_r3_set00, the return from the reload, wep02_r3_fire00): the handgun's aim idle
// (PL_ARC 0x26..0x28) and fire (0x29..0x2B) of the remake for Leon, the set of the weapon (wep05/06 set 1, wep01..04
// and 38 set 0), when the game's motion is as long as the one made for it; else the game's
void* re4_move_hg_pose(int weapon, int index, void* mot)
{
    // 0x22 the draw, 0x24 the lowering (k 3 of the aim / fire half), 0x26..0x28 the aim, 0x29..0x2B the fire
    const bool ends = index == 0x22 || index == 0x24;
    const int fire = ends ? (index == 0x24 ? 1 : 0) : index >= 0x29 ? 1 : 0;
    const int k = ends ? 3 : index - (fire ? 0x29 : 0x26);
    const int set = weapon == 5 || weapon == 6 ? 1 : (weapon >= 1 && weapon <= 4) || weapon == 0x38 ? 0 : -1;
    if (set < 0 || k < 0 || k > 3 || !mot || !on() || !gHgPose[set][fire][k]) {
        return mot;
    }
    const char* what = k == 3 ? (fire ? "lowering" : "draw") : fire ? "fire" : "aim";
    const unsigned own = get16((const u8*) mot) & 0x3FFF;
    static unsigned told;
    const unsigned bit = 1u << (set * 8 + fire * 4 + k);
    if (own != gHgPoseLast[set][fire][k]) {
        if (!(told & (bit << 16))) {
            told |= bit << 16;
            re4_log("move: the handgun's %s 0x%x (weapon %d) is %u frames, the remake's %u: the game's", what, index,
                    weapon, own, (unsigned) gHgPoseLast[set][fire][k]);
        }
        return mot;
    }
    if (!(told & bit)) {
        told |= bit;
        re4_log("move: the remake's handgun %s 0x%x (weapon %d, %u frames)", what, index, weapon, own);
    }
    return gHgPose[set][fire][k];
}

// Patch 0972 (wep/pl_grenade.cpp, Leon's grenade modules wep19/30/41/42/45): the remake's motion for the game's
// grenade motion `index` of its archive (0xF the draw; 0x11 / 0x14 / 0x17 the aim down / level / up; 0x12..0x13,
// 0x15..0x16, 0x18..0x19 the throw), else `mot`. The throw is made with its release on the game's frame 5.
void* re4_move_grenade(int index, void* mot)
{
    if (!mot || !on() || !pG || !re4_plays_as_leon()) {
        return mot;
    }
    int k = -1;
    switch (index) {
    case 0xF: k = 0; break;
    case 0x10: k = 5; break;  // (patch 1009; "a veces las animaciones de granada no eran las remasterizadas")
    case 0x11: k = 1; break;
    case 0x14: k = 2; break;
    case 0x17: k = 3; break;
    case 0x12: case 0x13: case 0x15: case 0x16: case 0x18: case 0x19: k = 4; break;
    default: break;
    }
    if (k < 0 || !gGren[k]) {
        return mot;
    }
    static int told;
    if (!(told & (1 << k))) {
        told |= 1 << k;
        re4_log("move: the remake's hand grenade %s (motion 0x%x, weapon 0x%x, %u frames)",
                k == 0 ? "draw" : k == 4 ? "throw" : k == 5 ? "lowering" : "aim", index, (unsigned) pG->weapon_no, (unsigned) gGrenLast[k]);
    }
    return gGren[k];
}

// runtime/grenade_arc.cpp: 1 when Leon throws with the remake's throw (its release point is another than the game's)
int re4_move_grenade_active(void)
{
    return on() && gGren[4] && pG && re4_plays_as_leon() ? 1 : 0;
}

// runtime-test: the grenade's motions move.dat holds (0, 5 or 6)
int re4_move_grenade_clips(void)
{
    int n = 0;
    for (u8* g : gGren) {
        n += g ? 1 : 0;
    }
    return n;
}

// runtime/mag_hand.cpp: the magazine's way beside the handgun reload `mot` of the active pack (a 3 x 4 matrix of big-endian
// f32 per frame, 0..`last`), 0 none
const u8* re4_move_reload_mag(const void* mot, unsigned* last)
{
    for (int k = 0; mot && k < 2; k++) {
        for (int lv = 0; lv < 3; lv++) {
            const int kind = mot == gHgReload[k][lv] ? 0 : mot == gHgTactical[k][lv] ? 1 : -1;
            if (kind >= 0) {
                *last = gHgReloadLast[k][lv];
                return gHgMagazine[k][kind][lv] ? gHgMagazine[k][kind][lv] + 4 : 0;
            }
        }
    }
    return 0;
}

// runtime-test: the magazine ways move.dat holds (0 or 12)
int re4_move_reload_mags(void)
{
    int n = 0;
    for (int i = 0; i < 12; i++) {
        n += gHgMagazine[i / 6][(i / 3) & 1][i % 3] && (((i / 3) & 1) == 0 || gHgTactical[i / 6][i % 3]) ? 1 : 0;  // (6: one reload for both)
    }
    return n;
}

void* re4_move_reload(int weapon, int level, void* mot)
{
    if (weapon != 7 && level >= 0 && level <= 2 && on() && mot) {
        // a handgun (patch 0955): the set made for a reload as long as the game's
        const unsigned own = get16((const u8*) mot) & 0x3FFF;
        static int told;
        for (int k = 0; k < 2; k++) {
            if (gHgReload[k][level] && gHgReloadLast[k][level] == own) {
                const int left = gHgTactical[k][level] && ItemMgr.bulletNum() ? 1 : 0;
                const int bit = 1 << (k * 3 + level + (left ? 16 : 0));
                if (!(told & bit)) {
                    told |= bit;
                    re4_log("move: the remake's handgun reload (weapon %d, level %d, %u frames%s)", weapon, level, own,
                            left ? ", rounds left" : "");
                }
                return left ? gHgTactical[k][level] : gHgReload[k][level];
            }
        }
        if (!(told & (0x100 << level))) {
            told |= 0x100 << level;
            re4_log("move: the handgun reload (weapon %d, level %d) is %u frames: no remake's reload that long, the "
                    "game's", weapon, level, own);
        }
        return mot;
    }
    if (weapon != 7 || level < 0 || level > 2 || !gReload[level] || !on() || !mot) {
        return mot;
    }
    const unsigned own = get16((const u8*) mot) & 0x3FFF;
    static int said;
    if (own != gReloadLast[level]) {
        if (!(said & (8 << level))) {
            said |= 8 << level;
            re4_log("move: the shotgun's reload at level %d is %u frames on this disc, the remake's was made for %u: "
                    "the game's", level, own, (unsigned) gReloadLast[level]);
        }
        return mot;
    }
    if (!(said & (1 << level))) {
        said |= 1 << level;
        re4_log("move: the remake's shotgun reload (level %d, %u frames)", level, own);
    }
    return gReload[level];
}

// Patches 0961 / 0962 (the game thread): the long guns' reload motion `mot` of reload level `level` (0..2): the
// remake's when move.dat has one for this gun as long as the game's and the remake's movements are on, else `mot`.
// `machine` 1: pl_machine.cpp (the TMP's set for any of its guns), 0: pl_rifle.cpp (weapon_no 9 the bolt-action
// set, 0xA the semi-automatic's; Ada's rifles and the rest: the game's).
// runtime/dodge.cpp: dodge `k` (0..12, move.dat 0xF0 + k; 8..11 the light steps, 12 the dive roll) of the active pack: its motion (0 none) and frames
void* re4_move_dodge(int k, unsigned* last, unsigned* cancel, unsigned* safe)
{
    load();
    if (k < 0 || k >= kDodges || !gDodge[k].mot) {
        return 0;
    }
    *last = gDodge[k].last;
    *cancel = gDodge[k].cancel;
    *safe = gDodge[k].safe;
    return gDodge[k].mot;
}

// Patch 0990 (pl_machine.cpp wep11_r2_reload step 1, the aim held): the TMP's reload of the remake (set 0) ends kTail
// frames before its last (DevJunior, 18.12.2026, video 129426: the remake's reload lowers the TMP to the hip for its last
// 8 frames before he raises it into the aim again: "los 8 cuadros de la tpm"); 1 = end it now (into the aim)
extern "C" int re4_move_reload_tail(void* p)
{
    const cPlayer* pl = (const cPlayer*) p;
    const f32 kTail = 9.0f;
    if (!pl || !pG || pG->weapon_no != 0xB) {
        return 0;
    }
    for (int lv = 0; lv < 3; lv++) {
        if (gLongReload[0][lv] && (const void*) pl->Motion.pMot == (const void*) gLongReload[0][lv]) {
            if (pl->Motion.Seq_frame >= (f32) gLongReloadLast[0][lv] - kTail) {
                static int said;
                if (said++ < 2) {
                    re4_log("move: the TMP's reload ends %.0f frames early, into the aim", (double) kTail);
                }
                return 1;
            }
            return 0;
        }
    }
    return 0;
}

void* re4_move_long_reload(int machine, int weapon, int level, void* mot)
{
    // the Chicago Typewriter (0xC) runs pl_machine.cpp too, but keeps the game's reload (DevJunior, 10.12.2026: "que la
    // animación de disparo y de recargas sean del original"): the TMP's set only for the TMP (0xB)
    const int set = machine ? (weapon == 0xB ? 0 : -1) : weapon == 0xA ? 2 : -1;  // 9: the game's (18.12.2026)
    if (set < 0 || level < 0 || level > 2 || !gLongReload[set][level] || !on() || !mot) {
        return mot;
    }
    static const char* const kGun[3] = {"TMP", "bolt-action rifle", "semi-automatic rifle"};
    const unsigned own = get16((const u8*) mot) & 0x3FFF;
    static int said;
    const int bit = 1 << (set * 3 + level);
    if (own != gLongReloadLast[set][level]) {
        if (!(said & (bit << 12))) {
            said |= bit << 12;
            re4_log("move: the %s's reload (weapon %d, level %d) is %u frames, the remake's was made for %u: the game's",
                    kGun[set], weapon, level, own, (unsigned) gLongReloadLast[set][level]);
        }
        return mot;
    }
    if (!(said & bit)) {
        said |= bit;
        re4_log("move: the remake's %s reload (weapon %d, level %d, %u frames)", kGun[set], weapon, level, own);
    }
    return gLongReload[set][level];
}

// Patch 0950 (pl_shotgun.cpp wep07_r3_set00 / wep07_r3_fire00, the game thread): the shotgun's aim pose of PL_ARC
// `index` (0x1A, 0x20, 0x22: the three of mot3): the remake's (Leon's hold loop, the gun on the game's line) for the
// shotgun (weapon_no 7) when move.dat has it and the remake's movements are on, else the game's `mot`; only when the
// game's motion is as long as the one it was made for.
void* re4_move_aim(int weapon, int index, void* mot)
{
    int i = -1;
    for (int k = 0; k < kAims; k++) {
        if (kAimWep[k] == index) {
            i = k;
        }
    }
    if (weapon != 7 || !pG || !re4_plays_as_leon() || i < 0 || !gAim[i] || !on() || !mot) {
        return mot;
    }
    for (const u8* t : gTac) {
        if (t && t == (const u8*) mot) {
            return mot;  // the tactical handling's own (its shot has the disc's 45 frames)
        }
    }
    const unsigned own = get16((const u8*) mot) & 0x3FFF;
    static int said;
    if (own != kAimDisc[i]) {
        if (!(said & (0x100 << i))) {
            said |= 0x100 << i;
            re4_log("move: the shotgun's motion 0x%x is %u frames, the disc's %u: this gun's own is kept", index, own,
                    (unsigned) kAimDisc[i]);
        }
        return mot;
    }
    if (!(said & (1 << i))) {
        said |= 1 << i;
        re4_log("move: the remake's shotgun motion for 0x%x (%u frames)", index, own);
    }
    return gAim[i];
}

// Patch 0945 (sce_at.cpp sceAtQuickItem, the game thread): an item taken on the move (the remake's quick pick-up):
// Leon's hand reaches for it (on the move the running grab; standing the low one, or the one at a table's height
// when the item lies 60 cm or more above his feet), on his upper body over what he does (re4_move_heavy_legs)
void re4_move_pickup(void* item)
{
    cPlayer* pl = pPL;
    if (!pl || !on() || !gPick[0].mot || pl->r_no_0 != 0 || pl->r_no_1 > 4) {
        return;
    }
    const cModel* m = (const cModel*) item;
    const bool moving = pl->r_no_1 == 1 || pl->r_no_1 == 3;
    const f32 dy = m ? m->pos.y - pl->pos.y : 0.0f;
    const int i = moving ? 0 : (dy >= 600.0f && gPick[2].mot) ? 2 : gPick[1].mot ? 1 : 0;
    gPickNow = i;
    gPickFrame = 0.0f;
    gPickSpeed = (f32) gPick[i].last / kPickFrames;
    gPickSpeed = gPickSpeed < kPickLeast ? kPickLeast : gPickSpeed;
    static int said;
    if (!(said & (1 << i))) {
        said |= 1 << i;
        re4_log("move: the remake's taking of an item (%s, %u frames, played at %.2f)",
                i == 0 ? "on the move" : i == 1 ? "low, standing" : "at a table's height", (unsigned) gPick[i].last,
                (double) gPickSpeed);
    }
}

int re4_move_heavy_legs(void* p)
{
    cPlayer* pl = (cPlayer*) p;
    if (gPickNow >= 0) {
        Move& m = gPick[gPickNow];
        if (!pl || !m.mot || pl->r_no_0 != 0 || pl->r_no_1 > 4 || gPickFrame >= (f32) m.last) {
            gPickNow = -1;  // over, or another action took him
        } else {
            const f32 in = gPickFrame / kPickFade, out = ((f32) m.last - gPickFrame) / (kPickFade * gPickSpeed);
            f32 w = in < out ? in : out;
            w = w > 1.0f ? 1.0f : w < 0.15f ? 0.15f : w;
            const int ok = re4_legs_overlay(pl, m.mot, m.seq, 0, 0.0f, gPickFrame, w, 0.0f, 0.0f, 1);
            gPickFrame += gPickSpeed;
            if (ok) {
                return 1;
            }
            gPickNow = -1;
        }
    }
    return heavyUpper(pl);
}

// runtime/lying.cpp (the posture guard): 1 while a motion that rightly bends him plays in a plain routine: something picked
// up, the crouch
int re4_move_bends(void)
{
    return gPickNow >= 0 || gCrouched || gCrouchClipNow >= 0 ? 1 : 0;
}

// For the tests: the movements the active archive holds
// runtime/dodge.cpp: a dodge ended on the move; for `frames` no start or stop clip
void re4_move_carry(int frames)
{
    gDodgeCarry = frames > 0 ? frames : 0;
}

int re4_move_count(void)
{
    load();
    return gCount;
}

// aim_options.cpp re4_run_held (the game's run checks, patch 0156): -1 without the sprint (the game's / "Always
// run"'s way), else whether Leon runs: the run key (the sprint) or the jog L3 started
int re4_move_sprint(int held)
{
    gSprintKey = held != 0;
    if (gApplied != 1 || !on() || !gClip[8].mot || !re4_free_move_on()) {
        gJog = false;
        gJogPresses = 0;
        return -1;
    }
    if (gJogPresses.exchange(0) & 1) {
        gJog = !gJog;
        gJogIdle = 0;
        re4_log("move: L3: %s", gJog ? "jog" : "walk");
    }
    return held || gJog ? 1 : 0;
}

// runtime/remake_leon.cpp (the Remake's Leon drawn in his place): how he moves with the remake's movements: 3 the
// sprint (the run key), 2 the jog (L3), 1 the walk; -1 without them (his speed alone tells)
int re4_move_gait(void)
{
    if (gApplied != 1 || !on() || !gClip[8].mot || !re4_free_move_on()) {
        return -1;
    }
    return gSprintKey ? 3 : gJog ? 2 : 1;
}

// runtime/remake_leon.cpp: the remake's movement the game's Leon plays now (move.dat code: 0 / 2 / 6 / 8 the stand,
// walk, run, back step, 0x80 + i the transitions) and its frame (MOTION_INFO Mot_frame, game frames of the clip);
// 0x100 added when mirrored; -2 the game's own motion in a movement routine, -1 another motion
int re4_move_now(float* frame)
{
    if (!pPL || gApplied != 1 || !on()) {
        return -1;
    }
    const void* cur = (const void*) pPL->Motion.pMot;
    if (!cur) {
        return -1;
    }
    const int flip = pPL->Motion.Mot_attr & 0x40 ? 0x100 : 0;  // mirrored: 0x100 added
    for (int k = 0; k < kMoves; k++) {
        if (gMove[k].mot && cur == (const void*) gMove[k].mot) {
            *frame = pPL->Motion.Mot_frame;
            return kSlots[k] | flip;
        }
    }
    for (int k = 0; k < kClips; k++) {
        if (gClip[k].mot && cur == (const void*) gClip[k].mot) {
            *frame = pPL->Motion.Mot_frame;
            return (0x80 + k) | flip;
        }
    }
    // the game's own motion in one of his movement routines (its turn on the spot, m_MotTbl 4, the movements the
    // remake has none for; DevJunior's report e9631468: 6 pictures and more): -2
    if (pPL->r_no_0 == 0 && pPL->r_no_1 <= 4) {
        return -2;
    }
    return -1;
}

// runtime/remake_leon.cpp: the game's Leon's arms under a layer of their own (the handgun's classic stance, the big
// weapons carried), not the movement's
float re4_move_arms_layered(void)
{
    return pPL && gApplied == 1 ? (gHurtW > gHeavyW ? gHurtW : gHeavyW) : 0.0f;
}

// runtime/carry_room.cpp: how much of a gun's carry is on his arms this frame; *kind 0 the TMP's, 1 the shotguns', *move as gMove
float re4_move_carried(int* kind, int* move)
{
    if (gHeavyW <= 0.0f || gHurtW > 0.0f || gCarryKind < 0 || re4_pad_frame() - gCarryFrame > 1u) {
        return 0.0f;
    }
    *kind = gCarryKind;
    *move = gHeavyK;
    return gHeavyW;
}

// runtime/remake_leon.cpp: what he holds: 0 nothing, 1 a weapon, 2 a handgun
int re4_move_holds(void)
{
    return !pG || pG->weapon_no == 0 ? 0 : pistolLike(pG->weapon_no) ? 2 : 1;
}

// runtime/fists.cpp: a long gun with a stock in both hands (a shotgun, a rifle, the TMP, not the launchers)
int re4_fists_long_gun(void)
{
    if (!pG) {
        return 0;
    }
    const int no = pG->weapon_no;
    return no >= 0x07 && no <= 0x0B ? 1 : 0;  // wep07 / 08 the shotguns, 09 / 10 the rifles, 11 the TMP
}

// For the tests: the shotgun's motions move.dat holds (0, 3 the aims alone, 8 all of them); with `check` 1 a bit for each
// of them that does not last as long as its use in the game needs (the shot 40 frames, the draw 10)
int re4_move_shotgun_clips(int check)
{
    load();
    int n = 0, bad = 0;
    for (int i = 0; i < kAims; i++) {
        n += gAim[i] ? 1 : 0;
        if (gAim[i]) {
            const int last = get16(gAim[i]) & 0x3FFF;
            bad |= last < (i < 3 ? 2 : i < 6 ? 41 : i == 6 ? 10 : 2) ? 1 << i : 0;
        }
    }
    return check ? bad : n;
}

// runtime/remake_leon.cpp's diagnosis: the game's Leon's routine r_no_0 (0) / r_no_1 (1), -1 none
int re4_move_routine(int which)
{
    if (!pPL) {
        return -1;
    }
    return which ? pPL->r_no_1 : pPL->r_no_0;
}

// For the tests: the two sets of movements change with the weapon and leave the game's table as it was, the shotgun's handling
// goes into its archive's table and out again (bits: what failed; -1: the pack has no such set)
// runtime-test: HUNK's ways with a handgun in the pack (0..4, each as long as its movement), + 0x10 when they are carried now
int re4_move_hunk(void)
{
    load();
    int have = 0;
    for (int k = 0; k < kMoves; k++) {
        have += gHunkCarry[k].mot && gHunkCarry[k].last == gMove[k].last;
    }
    return have | (have && handgunCarry() == gHunkCarry ? 0x10 : 0);
}

int re4_move_set_test(void)
{
    load();
    if (!gHasLong || sizeof(void*) != 4) {
        return -1;
    }
    static void* tbl[0x80];
    static u32 arc[0x60];
    static u8 model[0x40], shot[0x40];
    GLOBAL_WK* const wasG = pG;
    GLOBAL_WK* const g = (GLOBAL_WK*) calloc(1, sizeof(GLOBAL_WK));
    cPlayer* const pl = (cPlayer*) calloc(1, sizeof(cPlayer));
    int bad = 0;
    const int wasOn = gOn.exchange(1);
    u8* const a = gMove[1].mot;
    u8* const b = gOther.move[1].mot;
    void* const game = gClip[0].mot;  // any motion with a way: the game's here
    memset(tbl, 0, sizeof(tbl));
    for (int k = 0; k < kMoves; k++) {
        tbl[kSlots[k]] = tbl[kHurt[k]] = game;
    }
    pl->m_MotTbl = tbl;
    pl->r_no_0 = 9;
    const int kGun = gLowSet ? 0x13 : 2;  // a weapon with the pack's plain movements (a handgun has RE6's when they are there)
    pG = g;
    g->pl_type = 0;
    g->weapon_no = kGun;
    apply(pl, true);
    bad |= tbl[2] != a || tbl[kHurt[1]] != a ? 1 : 0;
    {
        // hurt: the game's hurt walk is found with any weapon in hand; whole, or in another action, none
        cPlayer* const wasPl = pPL;
        pPL = pl;
        for (int k = 0; k < kMoves; k++) {
            gMove[k].origHSeq = game;
        }
        memcpy(&pl->Motion.pMot, &(const void* const&) (const void*) a, sizeof(void*));
        pl->r_no_0 = 0;
        bool found = true;
        static const int kArms[] = {0, 2, 5, 7, 9, 0xB, 0xD, 0x13};
        for (unsigned i = 0; i < sizeof(kArms) / sizeof(kArms[0]); i++) {
            g->weapon_no = (u8) kArms[i];
            g->pl_life = 200;
            found = found && hurtMove(pl) == 1;
            g->pl_life = 1200;
            found = found && hurtMove(pl) == -1;
        }
        // RE6's set by the weapon, the rocket launcher the game's; none loaded: the game's for all
        {
            static Move was[3][kMoves];
            memcpy(was, gHurtWalk, sizeof(was));
            memset(gHurtWalk, 0, sizeof(gHurtWalk));
            g->weapon_no = 7;
            found = found && !hurtWalk(1);
            for (int i = 0; i < 3; i++) {
                gHurtWalk[i][1].mot = a;
                gHurtWalk[i][1].last = 30;
            }
            static const int kSet[][2] = {{0, 0}, {0x10, 0}, {2, 1}, {5, 1}, {0x13, 1}, {7, 2}, {9, 2}, {0xB, 2}, {0xD, -1}};
            for (unsigned i = 0; i < sizeof(kSet) / sizeof(kSet[0]); i++) {
                g->weapon_no = (u8) kSet[i][0];
                found = found && hurtWalk(1) == (kSet[i][1] < 0 ? 0 : &gHurtWalk[kSet[i][1]][1]);
            }
            memcpy(gHurtWalk, was, sizeof(was));
        }
        g->pl_life = 200;
        pl->r_no_0 = 9;
        found = found && hurtMove(pl) == -1;
        re4_log("move: the test's hurt walk: %s", found ? "with every weapon" : "WRONG");
        // the game's hurt walk filled in after the remake's (a room's start): out again, the game's kept aside
        g->weapon_no = kGun;
        tbl[kHurt[1]] = game;
        re4_move_table_check(pl);
        found = found && tbl[kHurt[1]] == a && tbl[2] == a && gMove[1].origH == game;
        bad |= found ? 0 : 32768;
        g->pl_life = 0;
        g->weapon_no = kGun;
        for (int k = 0; k < kMoves; k++) {
            gMove[k].origHSeq = 0;
        }
        pl->Motion.pMot = 0;
        pPL = wasPl;
    }
    g->weapon_no = 0x13;  // a grenade in hand, its module's movements back in the table (cPlayer::interrupt)
    apply(pl, true);
    for (int k = 0; k < kMoves; k++) {
        tbl[kSlots[k]] = game;
    }
    re4_move_table_check(pl);
    bad |= tbl[2] != a || tbl[6] != gMove[2].mot || gMove[1].orig != game ? 16384 : 0;
    g->weapon_no = 7;
    arc[0] = 0x31;
    model[0x19] = 5;
    *(u16*) shot = 45;
    for (int i = 0; i < 0x31; i++) {
        arc[4 + i] = (u32) ((unsigned long) (i == 1 ? model : shot) - (unsigned long) arc);
    }
    memcpy(&g->pWep, &(const void* const&) (const void*) arc, sizeof(void*));
    for (int k = 0; k < 0x5F; k++) {
        tbl[k] = 0;  // (weaponInit)
    }
    for (int k = 0; k < kMoves; k++) {
        tbl[kSlots[k]] = game;
    }
    apply(pl, true);
    bad |= tbl[2] != b || tbl[kHurt[1]] != b || !gLongSet ? 2 : 0;
    bad |= gMove[1].orig != game || gMove[1].origH != game ? 4 : 0;
    bad |= !gTac[0x2C - kTacFirst] || (u8*) WEP_ARC_PTR(0x2C + 4) != gTac[0x2C - kTacFirst] ? 8 : 0;
    bad |= (u8*) WEP_ARC_PTR(0x17 + 4) != shot ? 16 : 0;
    {
        // the gun left in the middle of its reload: turned in his hand, straight again with his arms, and it rests so
        const int kParts = 8;
        cPlayer* const wasPl = pPL;
        alignas(16) static u8 place[kParts * sizeof(cParts)], obj[sizeof(cObjWep)];  // (VALID_PTR: not the heap)
        cParts* const parts = (cParts*) place;
        cObjWep* const gun = new (obj) cObjWep;
        for (int i = 0; i < kParts; i++) {
            parts[i].pList = i + 1 < kParts ? &parts[i + 1] : 0;
            parts[i].pParent = i ? (cCoord*) &parts[0] : (cCoord*) gun;
            parts[i].scale.x = parts[i].scale.y = parts[i].scale.z = 1.0f;
        }
        gun->scale.x = gun->scale.y = gun->scale.z = 1.0f;
        gun->pList = parts;
        gun->nParts = kParts;
        memcpy(&pl->Wep, &(void* const&) (void* const) calloc(1, sizeof(*pl->Wep)), sizeof(void*));
        pl->Wep->m_pWep = gun;
        pPL = pl;
        gun->motReset[0] = shot;
        gunRest(false);
        bad |= (u8*) gun->motReset[0] != gTac[kGunRest] ? 2048 : 0;
        u8* const reload = gTac[0x27 - kTacFirst];
        if (reload) {
            gun->motionSet(reload, 0, 34, 1, 0);
            gun->motionMove();
            gun->setStat(cObjWep::S_RELOAD);
            const f32 turned = parts[0].l_mat[0][2];  // sine of its turn about y
            gunRest(true);
            const int pump = gPumpIn;
            gPumpIn = 0;
            f32 half = 0.0f;
            for (int i = 0; i < 12; i++) {
                gun->motionMove();
                half = i == 4 ? parts[0].l_mat[0][2] : half;
            }
            re4_log("move: the test's shotgun: turned %.2f in the reload, %.2f on the way back, %.3f at rest, the pump in %d",
                    (double) turned, (double) half, (double) parts[0].l_mat[0][2], pump);
            // (RE6's reload, 31.12.2026: the gun lies still in his hand and only his arms turn it: nothing to straighten)
            const bool still = turned == 0.0f && half == 0.0f;
            bad |= (!still && (fabsf(turned) < 0.5f || fabsf(half) < 0.02f || fabsf(half) > fabsf(turned))) ||
                   fabsf(parts[0].l_mat[0][2]) > 0.01f || fabsf(parts[0].l_mat[0][3]) > 0.5f || pump < 20 ? 4096 : 0;
        }
        // shell by shell (runtime/shells.cpp): as many as asked for, each level quicker, no jump in the gun
        int took[3] = {0, 0, 0};
        g->Speed = 1.0f;
        for (int lv = 0; lv < 3 && reload; lv++) {
            int in = 0, one = 0;
            float most = 0.0f, most1 = 0.0f;
            for (int need = 5; need > 0; need -= 4) {
                MotionSetCore(pl, &pl->Motion, gTac[0x26 + 2 * lv - kTacFirst], 0, 0, 5, 0);
                gun->motionSet(gTac[0x27 + 2 * lv - kTacFirst], 0, 0, 0, 0);
                pl->r_no_3 = 1;
                const int n = re4_shells_test(pl, gun, lv, need, need == 5 ? &in : &one, need == 5 ? &most : &most1);
                took[lv] = need == 5 ? n : took[lv];
                re4_log("move: the test's shotgun: %d shells at level %d in %d frames, the gun turns %.2f a frame at most", need,
                        lv, n, (double) (need == 5 ? most : most1));
            }
            bad |= in != 5 || one != 1 || most > 0.45f || fabsf(most - most1) > 0.03f || (lv && took[lv] >= took[lv - 1]) ? 8192 : 0;
        }
        // dodge.cpp's backflip begins on frame 3 of its clip: from there back, no leap by the way before it
        if (gDodge[2].mot && gDodge[2].last >= 35) {
            gun->pos.x = gun->pos.y = gun->pos.z = 0.0f;
            gun->ang.x = gun->ang.y = gun->ang.z = 0.0f;
            MotionSetCore(gun, &gun->Motion, gDodge[2].mot, 0, 0, 1, 3);
            gun->Motion.Seq_speed = 1.0f;
            f32 most = 0.0f, was = 0.0f;
            for (int i = 0; i < 32; i++) {
                MotionMove(gun, 0);
                const f32 d = fabsf(gun->pos.z - was);
                most = d > most ? d : most;
                was = gun->pos.z;
            }
            re4_log("move: the backflip from its frame 3: %.0f mm back, at most %.0f a frame", (double) -gun->pos.z, (double) most);
            bad |= gun->pos.z > -1400.0f || gun->pos.z < -2000.0f || most > 260.0f ? 32768 : 0;
        }
        const f32 sprint = gOther.clip[8].mot ? gOther.clip[8].time : 0.0f;
        re4_log("move: the run key's run: the long guns' at %.3f of %u frames, the other weapons' was at %.3f of %u",
                (double) gClip[8].time, (unsigned) gClip[8].seq[0], (double) sprint, (unsigned) gOther.clip[8].seq[0]);
        pPL = wasPl;
        pl->Wep = 0;
    }
    tacticalOff();
    bad |= (u8*) WEP_ARC_PTR(0x2C + 4) != shot ? 32 : 0;
    g->weapon_no = kGun;
    apply(pl, false);
    bad |= tbl[2] != a || tbl[kHurt[1]] != a || gLongSet ? 64 : 0;
    bad |= gMove[1].orig != game || gMove[1].origH != game ? 128 : 0;
    if (gBare[0].mot) {  // nothing in his hands: RE6's walk; a gun, a long gun and back: each its own
        const u8* const own = gBare[0].mot;
        bool right = true;
        static const int kHeld[] = {0, 2, 0, 7, 2, 0x13, 0, 7, 0, 0x13};
        for (unsigned i = 0; i < sizeof(kHeld) / sizeof(kHeld[0]); i++) {
            g->weapon_no = (u8) kHeld[i];
            apply(pl, false);
            const bool re6 = kHeld[i] == 0 || (kHeld[i] == 2 && gLowSet);
            right = right && tbl[2] == (re6 ? own : kHeld[i] == 7 ? b : a) && gLongSet == (kHeld[i] == 7);
            if (re6 && gLowSet) {  // his stand and back step too, the handgun's layer as long as each
                right = right && handgunCarry() == gLowCarry;
                for (int k = 0; k < kMoves; k++) {
                    right = right && gLowCarry[k].last == gMove[k].last && tbl[kSlots[k]] == (void*) gMove[k].mot;
                }
            }
        }
        re4_log("move: the test's walk with bare hands: %s (pace %.3f)", right ? "right" : "WRONG", (double) gBare[0].time);
        bad |= right ? 0 : 65536;
    }
    if (gLowSet && gIdle[0] && gIdle[1] && gIdle[2]) {  // RE6's long idles with a handgun, each back to the stand; no other weapon
        g->weapon_no = 2;
        g->pl_life = 1200;
        apply(pl, false);
        const s32 wasOn = gApplied;
        gApplied = 1;
        pl->r_no_0 = pl->r_no_1 = 0;
        gGlancing = false;
        gGlanceIdle = 0;
        const auto now = [pl]() { return (const void*) pl->Motion.pMot; };
        MotionSetCore(pl, &pl->Motion, gMove[0].mot, gMove[0].seq, 0, 5, 0);
        const auto waits = [&]() {
            int n = 0;
            for (; n < kGlanceWait * 2 && !gGlancing; n++) {
                glance(pl, true);
            }
            return n;
        };
        const auto ends = [&]() {
            pl->Motion.Seq_frame = (f32) gGlance.seq[0] - 1.0f;
            glance(pl, true);
        };
        bool right = waits() == kGlanceWait;
        for (int turn = 0; turn < 2 && right; turn++) {
            const bool one = now() == (void*) gIdle[0];
            right = one || now() == (void*) gIdle[1];
            ends();
            if (!one) {
                right = right && gGlancing && now() == (void*) gIdle[2];
                ends();
            }
            right = right && !gGlancing && now() == (void*) gMove[0].mot;
            waits();
        }
        ends();
        gGlanceMore = false;
        g->weapon_no = 0x13;
        apply(pl, false);
        MotionSetCore(pl, &pl->Motion, gMove[0].mot, gMove[0].seq, 0, 5, 0);
        gGlancing = false;
        gGlanceIdle = 0;
        right = right && waits() == kGlanceWait * 2;
        gApplied = wasOn;
        re4_log("move: the test's long idles with a handgun: %s", right ? "right" : "WRONG");
        bad |= right ? 0 : 131072;
        g->pl_life = 0;
    }
    // the jog's loop: every right footstep begins a step, whichever of the eight (RE6's jog, 23.12.2026: it has the one)
    int rights = 0;
    for (int i = 0; i < gMove[2].nSteps; i++) {
        if (!(gMove[2].steps[i] & 0x4000)) {
            rights++;
            bad |= stepShare(gMove[2], (f32) (gMove[2].steps[i] & 0x3FFF)) > 0.01f ? 512 : 0;
        }
    }
    bad |= rights < 1 || stepFrame(gMove[2], 0.5f) > (f32) gMove[2].last * 0.5f ? 1024 : 0;
    giveBack(pl);
    bad |= tbl[2] != game || tbl[kHurt[1]] != game ? 256 : 0;
    pG = wasG;
    gOn.store(wasOn);
    gApplied = -1;
    free(pl);
    free(g);
    return bad;
}

// The runtime test: the walk start's sequence made (fitClip): 1 its frames only go on, from the first to the last, the
// most between two keys at most 1.6 times the even pace; 0 not; -1 no such clip
int re4_move_start_test(void)
{
    load();
    Move& c = gClip[0];
    if (!c.mot) {
        return -1;
    }
    gMove[1].time = 0.91f;
    scaleRoot(gMove[1], 0.91f);
    const int loop = 35;  // the walk's loop as on the device (report 3a726f95), its frames logged
    memset(gMove[1].seq, 0, sizeof(gMove[1].seq));
    gMove[1].seq[0] = loop;
    SEQUENCE_DATA* lk = (SEQUENCE_DATA*) (gMove[1].seq + 2);
    for (int k = 0; k < loop; k++) {
        lk[k].Frame = (u16) ((f32) k * (f32) gMove[1].last / (f32) loop * 64.0f + 0.5f);
    }
    evenWay(gMove[1], lk, loop, loop, false);
    fitClip(0);
    for (int k = 1; k < loop; k++) {
        if (lk[k].Frame <= lk[k - 1].Frame) {
            return 0;
        }
    }
    // the arm layers come to the loop with the clip: its end is the loop's key 1, the picture before key 0, then the last key
    const f32 one = beforeLoop(gMove[1], 0.0f), zero = beforeLoop(gMove[1], 1.0f), last = beforeLoop(gMove[1], 2.0f);
    if (fabsf(one - (f32) lk[1].Frame / 64.0f) > 0.02f || fabsf(zero) > 0.02f || fabsf(last - (f32) lk[loop - 1].Frame / 64.0f) > 0.02f) {
        return 0;
    }
    const int keys = c.seq[0];
    const SEQUENCE_DATA* key = (const SEQUENCE_DATA*) (c.seq + 2);
    f32 most = 0.0f;
    bool good = key[0].Frame == 0 && key[keys - 1].Frame == (u16) (c.last * 64);
    for (int k = 1; k < keys; k++) {
        const f32 d = (f32) (key[k].Frame - key[k - 1].Frame) / 64.0f;
        good = good && key[k].Frame > key[k - 1].Frame;
        most = d > most ? d : most;
    }
    return good && most <= 1.6f * (f32) c.last / (f32) (keys - 1) ? 1 : 0;
}

// The app's crouch key (CoreBridge.toggleCrouch; any thread): down / up (see the head)
void re4_move_crouch_press(void)
{
    gCrouchPresses.fetch_add(1);
}

// runtime/finisher.cpp (stealth): 1 while Leon crouches
int re4_move_crouched(void)
{
    return gCrouched ? 1 : 0;
}

// Patch 0986 (em2a.cpp em2aTrap2HitCkPL, the game thread): Leon inside a tripwire's box, the wire `above` his feet:
// 1 when he crouches and the wire clears his crouched head (the remake's crouched walk: its top about 1100 above the
// feet; DevJunior, video 125912: "el agachado no me permite pasar ciertas trampas")
int re4_trap_ducked(float above)
{
    const float kClear = 1150.0f;
    const bool ducked = gCrouched && above >= kClear;
    static int told;
    if (gCrouched && told < 6) {
        told++;
        re4_log("move: crouched at a tripwire %.0f above his feet: %s", (double) above,
                ducked ? "he passes under it" : "too low, it goes off");
    }
    return ducked ? 1 : 0;
}

// For the tests: whether the active archive has the crouched stand and walk
int re4_move_crouch_clips(void)
{
    load();
    return (gCrouchMv[0].mot ? 1 : 0) + (gCrouchMv[1].mot ? 1 : 0) + (gCrouchClip[0].mot ? 1 : 0) +
           (gCrouchClip[1].mot ? 1 : 0);
}

// The app (L3, the third aim word's toggling bit 16 through re4_aim_set; any thread): jog / walk
void re4_move_jog_press(void)
{
    gJogPresses.fetch_add(1);
}

// For the tests: the transitions' clips the active archive holds
int re4_move_clips(void)
{
    load();
    int n = 0;
    for (const Move& c : gClip) {
        n += c.mot ? 1 : 0;
    }
    return n;
}

}  // extern "C"
