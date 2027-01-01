// Leon's melee with his fists and feet (wish of DevJunior, 02.12.2026: "mejorar el sistema melee para ya no usar el
// cuchillo/hacha, diría que podemos hacerlo una opción", with Leon's own Resident Evil 6 animations (PlayerBase.arc;
// since 03.12.2026 directly from there, no GTA San Andreas port any more); "todo debe de ser posible en el estudio y
// asegurar 99% de que sea similar en el juego"). Compiled with the game's flags into libre4_main (re4_gamehooks_obj).
//
// With the app's "Fists and kicks" on (bit 11 of the third aim word, runtime/aim_options.cpp; until chosen: on with such a pack) and a mod pack's melee/fists.dat
// (port/tools/fists_pack.py: a library of strikes fitted to Leon) a tap of the knife key (released within kTap game
// frames) strikes with the next blow of the combo instead of the hatchet's slash; the key held is the knife's stance
// as ever (the game sees the press kTap frames late), and the parry (runtime/parry.cpp) keeps its knife. The combo's
// places and every blow's frames, kind, reach, travel and pace come from the pack's melee/fists.cfg
// (runtime/fists_cfg.h; CubeEvil4 Studio writes it and shows the hit where the game puts it), read again when it
// changes.
//
// A blow is a routine of Leon's own (SetPlDamage: routine 4, as the dodge's): his gun and knife hidden meanwhile and
// shown again at its end (or by the frame hook when something cut it short), the clip's root motion moving him by
// `step` of its travel, at `speed`. Until the hit he turns to the nearest foe within `magnet` in front (or where the
// stick points). On the hit frame: a punch hurts as the knife's slash does (PlWepHitCheck2, the knife 0x10) along
// his arm from the chest past the fist by `reach`; a kick as the kick does (PlWepHitCheck3, 0x14 only for the counter
// since 10.12.2026, else 0x10; the foes within
// `reach` of the foot stagger or fall). From the cancel frame a tap goes on to the next blow, aiming, running or the
// stick end it. Only Leon (pl_type 0), not while aiming (the knife's quick slash stays).
//
// The counter kick (DevJunior, 03.12.2026: after a perfect dodge while aiming "se active tiempo bala y me permita
// regresar con un ataque patada melee"; runtime/dodge.cpp re4_fists_counter): fists.cfg's [counter] (by default
// re6_AcA_005, RE6's high side kick with the gun kept in the hand), with any pack's fists.dat whether or not "Fists and
// kicks" is on: he turns at once to the nearest foe all round within kCounterReach, the gun stays shown, no blow after
// it. It plays at its pace times the bullet time's (runtime/dodge.cpp re4_bullet_share).
//
// (DevJunior, 03.12.2026 evening: "los golpes son demasiado lentos"; his log: 1 s from the tap to the first blow, and
// nearly every blow in the air) a blow starts kLead frames before its hit (fists_cfg.h startFrame, the RE6 wind-up
// left out), at 150 % by default, and until the hit he closes in on the foe he turned to, up to kApproach mm a frame,
// until it stands within the blow's reach (as RE6's melee draws Leon to his target).
#include "shop_file.h"
#include "types.h"
#include "global.h"
#include "main.h"
#include "dvd.h"
#include "re4_runtime.h"
#include "player.h"
#include "pl_body.h"
#include "pl_sub.h"
#include "pl_wep.h"
#include "motion.h"
#include "math_sub_decl.h"
#include "snd.h"
#include "game.h"
#include "em.h"
#include "joy.h"
#include "fists_cfg.h"
#include "act_btn.h"

#include <atomic>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

extern "C" int re4_blow_sound(void);  // cheats.cpp
extern "C" void re4_log(const char* fmt, ...);
extern "C" void* re4_mod_motions_place(int slot, unsigned long size, const char* what);  // runtime/mod_place.cpp
extern "C" unsigned re4_mod_try(void);  // runtime/mod_place.cpp: the number of the room, a pack not read is tried again in the next
extern "C" const char* re4_mod_fists_path(void);              // runtime/dvd.cpp
extern "C" void re4_add_play_hook(void (*hook)(unsigned));  // core_bridge.cpp: not while a room is torn down
extern "C" void re4_fists_cam_frame(const char* name, f32 frame, int last);  // runtime/finisher_cam.cpp
extern "C" float re4_bullet_share(void);  // runtime/dodge.cpp: Leon's pace in the bullet time (1 outside it)
extern "C" unsigned re4_pad_frame(void);  // runtime/pad.cpp
extern "C" int re4_move_holds(void);       // runtime/locomotion.cpp
extern "C" int re4_fists_long_gun(void);   // runtime/locomotion.cpp: a shotgun, a rifle or the TMP
extern "C" int re4_finish_takedown(void);             // runtime/finisher.cpp
extern "C" int re4_finish_ground_ready(void* em);  // runtime/finisher.cpp
extern cPlayer* pPL;
extern GLOBAL_WK* pG;

extern "C" int re4_elite_guard(int before);  // runtime/challenge_foes.cpp
extern "C" int re4_plays_hunk(void);
extern "C" int re4_plays_as_leon(void);  // runtime/cheats.cpp: Leon, or HUNK in the story (his skeleton and motions)
extern "C" void re4_dog_low(Vec* at);  // runtime/dogs.cpp

namespace {

using re4fists::kSlots;
using re4fists::kCounter;
const f32 kCounterReach = 3500.0f;  // mm all round within which the counter kick turns him to a foe
const int kRows = 96;
const unsigned kMaxBytes = 0x200000;
const int kTap = 8;                 // a press of the knife key at most this long is a tap: a blow
const int kQueue = 1;               // a tap during a blow: the next blow from its cancel frame
const u32 kKnifeKey = 0x800u;       // Key
const u32 kKnifeJoy = 0x40u;        // Joy[0]
const u32 kAim = 0x10u;
const u32 kRun = 0x40000000u;
const f32 kMagnetCone = 1.0f;       // radians either side of where he (or the stick) points
const f32 kMagnetTurn = 0.2f;       // radians a frame at most
const f32 kSteerTurn = 0.12f;
const f32 kApproach = 55.0f;        // mm a frame at most that he closes in on his foe before the hit
const f32 kPunchBall = 420.0f;      // mm round the middle of the fist's reach a punch hurts
const f32 kGlassPast = 150.0f;      // mm the line for the glass (strike) reaches past the fist or the foot
const int kHitFrames = 4;           // motion frames after the hit frame a missing blow still lands
const f32 kBodyGap = 350.0f;        // mm of the foe's body inside the blow's reach

struct Row {
    u8* mot;
    u16 last, hit, cancel, travel;
    u8 slot, part;
    char name[re4fists::kNameLen];
};

std::atomic<int> gOn(-1);  // the app's switch; -1 none sent yet (the PC: RE4_FISTS, else off: the knife's)
char gLoaded[1600];
u8* gPlace;
Row gRow[kRows];
int gRows;
int gUse[kSlots];  // the combo: rows (-1 none)
int gCounterRow = -1;  // the counter kick's row (-1 none)
// (DevJunior, 06.12.2026: "en el re6 viene una animación para hacer golpes rápidos a los que están en el suelo";
// "algunos zombies tirados no les puedo hacer ataques de remate supongo que por la vida") the blow on a Ganado lying on
// the floor, whatever his life (the finishers there want him worn down): fists.cfg's [ground] (re4fists::kGroundClip,
// RE6's stomp) instead of the combo while one lies within kGroundReach in front (or where the stick points). The
// lying ones are those em10's DownWakeWait asks about each frame (patch 0928, runtime/finisher.cpp re4_ground_prompt
// notes them here: re4_fists_lying). He turns and steps to the body's hips (kGroundStand from them), the foot hurts
// as the knife does (0x10, round the foot and the line through it: the knife hurts the ones on the floor), the blow
// ends at its cancel frame (no kneel after the stomp); a press meanwhile stomps again while one lies there.
int gGroundRow = -1;
// (DevJunior, 09.12.2026, a video: the stomp in the air, the Ganado 3 m away getting up on his knees: "tiene que ser
// solo con los enemigos en el suelo") only one flat on the floor (his hips at most kGroundFlat over his feet' ground)
// and near (kGroundReach, until then 2200)
const f32 kKickPush = 700.0f;      // mm past a kick's ball: the others it knocks back (DevJunior, 09.12.2026)
// (DevJunior's device report 10.12.2026: "los pisotones a enemigos tirados con suficiente vida" do not come: a kick
// throws the Ganado back past 1.4 m, every press there was the combo's kick) 1900 mm again, with the step to the
// body at kGroundApproach a frame (the stomp's foot comes down about 12 frames after its start)
const f32 kGroundReach = 1900.0f;  // mm from Leon to the hips of one lying
const f32 kGroundApproach = 110.0f;  // mm a frame at most that he closes in on the body before the stomp
const f32 kGroundFlat = 450.0f;    // mm: the hips' most over the floor (kneeling or getting up: higher)
const f32 kGroundStand = 520.0f;   // mm from the hips where he stands for the stomp
const f32 kGroundCone = 1.1f;      // radians either side
struct Lying {
    cEm* em;
    unsigned frame;
};
Lying gLying[8];
cEm* gGroundFoe;  // the one the ground blow is for
int gUsed;
re4fists::Tuning gTune;
// The blows with the weapon in the hands (DevJunior, 21.12.2026: "ocupamos ... el melee con armas"), from the pack's
// library by name (port/tools/re6_movement_pack.py, RE6's own): with a long gun two blows of the stock and a
// roundhouse, on one lying the stock down on him; with a handgun RE6's two side kicks and the roundhouse, the gun kept.
// The weapon stays shown. A combo set up in the Studio (fists.cfg, a [strike n]) goes before the handgun's.
// (the TMP's own, both hands on its grips: the pack's wp_tmp_*, else the long guns')
const int kArms = 3;
const char* const kArmClips[kArms][3] = {{"wp_long_1", "wp_long_2", "wp_kick_3"},
                                         {"wp_kick_1", "wp_kick_2", "wp_kick_3"},
                                         {"wp_tmp_1", "wp_tmp_2", "wp_kick_3"}};
// HUNK's own combo with a handgun or nothing in the hands (port/tools/hunk_pack.py, 25.12.2026): RE6's front kick, the right arm
// brought down with a long step (the gun in it), the roundhouse Leon has too; without them in the pack Leon's
const char* const kHunkClips[3] = {"hk_kick_1", "hk_blow_2", "wp_kick_3"};
int gHunkRow[3] = {-1, -1, -1};
const char* const kArmGround[kArms] = {"wp_long_ground", 0, "wp_tmp_ground"};
int gArmRow[kArms][3] = {{-1, -1, -1}, {-1, -1, -1}, {-1, -1, -1}};
int gArmGroundRow[kArms] = {-1, -1, -1};
// (DevJunior, 22.12.2026: "quisiera que hubiera más animaciones cuando atacas a los enemigos en el suelo") more blows on
// one lying, RE6's own (port/tools/re6_combat_pack.py --fists): the stomp, the low kick into the body, the fist down on
// him (with nothing in the hands). One of them and the ground blow of before at random, never the last one again; a
// [ground] of the pack's fists.cfg is still the only one
const int kGroundMore = 3;
const char* const kGroundClips[kGroundMore] = {"gd_stomp", "gd_kick", "gd_punch"};
int gGroundMore[kGroundMore] = {-1, -1, -1};
int gGroundPick = -1;   // the row drawn for this ground blow (-1: the one of before)
int gGroundLast = -2;
u32 gGroundSeed = 0x5EED;
re4fists::Strike gGroundTune;
// (DevJunior, 22.12.2026: "tacleada (solo sería al correr + el botón de melee)"; "ataques por la espalda") two blows of RE6's
// outside the combo (port/tools/re6_moves_pack.py): the tackle out of the run, which throws the ones it meets off their
// feet, and the turning blow on one close behind Leon with nobody in front. kSpecial is their place in gSlot.
const int kSpecial = 64;
const char* const kTackle = "mv_tackle";
const char* const kBehind = "mv_back";
const f32 kBehindReach = 1500.0f;  // mm
const f32 kSpecialBall = 650.0f;   // mm round the shoulder / the striking limb
int gSpecialRow = -1;
bool gSpecialTurns;                // the clip turns him itself: no steering
re4fists::Strike gSpecialTune;
int gArm;  // the blows now: 0 the combo, 1 a long gun's, 2 a handgun's, 3 the TMP's
re4fists::Strike gArmTune, gArmGroundTune;
char gCfgPath[1600];
long long gCfgStamp = -2;
unsigned gCfgCalls;

int gHeld;          // frames the knife key is down (fists' own count)
bool gRawDown;      // the knife key before the parry's input touched it
int gQueued;        // a tap waiting for the blow's cancel frame
// (DevJunior, 04.12.2026, 22:50: "al usar el gatillo derecho sin apuntar sea el combo mele de re6 y así el botón de
// cuchillo puede hacer el ataque del hacha Melee y el parry cómodamente") the app's fire key pressed without aiming
// throws the blows (re4_fists_press, the fourth aim word's bit 7) while gKeyMode (its bit 8: the app's mapping has a
// fire key of its own); the knife key's taps are then the hatchet combo's (runtime/melee.cpp), its hold the knife
std::atomic<int> gKeyMode{0};
std::atomic<int> gPresses{0};
int gOffer;          // game frames an action the game offered (act_btn.cpp) still counts
const u16 kActionJoy = 0x100;  // A
f32 gPaceSet = 1.0f; // Leon's motion pace as a blow set it last
int gSlot = -1;     // the combo's place playing (-1 none)
int gRowNow = -1;
bool gHit, gHidden;
bool gFirst;        // the blow's first frame (its start frame's root offset is not a move)
u32 gSaid;
unsigned gStrikes;
unsigned gBegan;     // the pad's frame when the first blow of a row began
bool gFresh;         // no other blow since

u32 be32At(const u8* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

u16 be16At(const u8* p)
{
    return (u16) (p[0] << 8 | p[1]);
}

f32 wrapPi(f32 a)
{
    while (a > 3.1415927f) {
        a -= 6.2831853f;
    }
    while (a < -3.1415927f) {
        a += 6.2831853f;
    }
    return a;
}

bool switchedOn()
{
    int v = gOn.load();
    if (v < 0) {
        const char* env = getenv("RE4_FISTS");
        v = env ? atoi(env) != 0 : 0;
    }
    return v != 0;
}

int rowNamed(const char* name)
{
    for (int r = 0; r < gRows; r++) {
        if (strcmp(gRow[r].name, name) == 0) {
            return r;
        }
    }
    return -1;
}

// What he fights with now: runtime/locomotion.cpp re4_move_holds (0 nothing, 1 a weapon, 2 a handgun)
int armNow()
{
    const int holds = re4_move_holds();
    if (holds == 1 && re4_fists_long_gun() && gArmRow[0][0] >= 0) {
        return pG->weapon_no == 0xB && gArmRow[2][0] >= 0 ? 3 : 1;
    }
    bool set = false;
    for (int k = 0; k < kSlots; k++) {
        set = set || gTune.strikes[k].set;
    }
    // (DevJunior, 22.12.2026, video 130054: "cuando está desarmado ponle el mismo combo que cuando tiene pistola")
    // with nothing in his hands the handgun's blows too. (28.12.2026: "quería las puras patadas también para estar sin arma":
    // the fists still came with the knife alone (0x10), a grenade or a launcher, which are neither no weapon nor a handgun)
    return !set && gArmRow[1][0] >= 0 ? 2 : 0;
}

// The library's row and the tuning of the combo's place `slot` (or the counter's, the ground's) with what he holds
int rowOf(int slot)
{
    if (slot == kCounter) {
        return gCounterRow;
    }
    if (slot == kSpecial) {
        return gSpecialRow;
    }
    if (slot == re4fists::kGround) {
        if (gGroundPick >= 0) {
            return gGroundPick;
        }
        return gArm && gArmGroundRow[gArm - 1] >= 0 ? gArmGroundRow[gArm - 1] : gGroundRow;
    }
    if (gArm == 2 && slot >= 0 && slot < 3 && gHunkRow[slot] >= 0 && re4_plays_hunk()) {
        return gHunkRow[slot];
    }
    return gArm ? (slot < 3 ? gArmRow[gArm - 1][slot] : -1) : gUse[slot];
}

const re4fists::Strike& tuneOf(int slot)
{
    if (slot == re4fists::kGround && gGroundPick >= 0) {
        return gGroundTune;
    }
    if (slot == kSpecial) {
        return gSpecialTune;
    }
    return gArm && slot < kSlots ? gArmTune
         : slot == re4fists::kGround && gArm && gArmGroundRow[gArm - 1] >= 0 ? gArmGroundTune : gTune.strikes[slot];
}

// The weapon stays in his hands during this blow
bool armed(int slot)
{
    if (slot == kSpecial) {
        return true;
    }
    return gArm && (slot < kSlots || (slot == re4fists::kGround && gGroundPick >= 0) || (slot == re4fists::kGround && gArmGroundRow[gArm - 1] >= 0));
}

// Out of the aim (DevJunior, 21.12.2026: "tenemos que darle más movilidad al sistema"): with a gun aimed the knife
// key's tap strikes with it, from the set stance or a shot's recovery (not drawing, lowering, reloading; not through a
// rifle's scope); the aim key still held he aims again from the blow's cancel frame on (plFist)
bool fromAim(cPlayer* pl)
{
    if (!gArm || pl->r_no_0 != 0 || pl->r_no_1 != 6 || !(Key.on & kAim) || pG->weapon_no == 9 || pG->weapon_no == 10) {
        return false;
    }
    return pl->r_no_2 == 1 || (pl->r_no_2 == 2 && pl->Motion.Seq_frame >= 10.0f);
}

void build()
{
    {
        int have = 0;
        for (int a = 0; a < kArms; a++) {
            for (int k = 0; k < 3; k++) {
                gArmRow[a][k] = rowNamed(kArmClips[a][k]);
                have += gArmRow[a][k] >= 0;
            }
        }
        for (int a = 0; a < kArms; a++) {
            gArmGroundRow[a] = kArmGround[a] ? rowNamed(kArmGround[a]) : -1;
        }
        int hunk = 0;
        for (int k = 0; k < 3; k++) {
            gHunkRow[k] = rowNamed(kHunkClips[k]);
            hunk += gHunkRow[k] >= 0;
        }
        if (hunk == 3) {
            re4_log("fists: HUNK's own combo is in the pack");
        } else {
            gHunkRow[0] = gHunkRow[1] = gHunkRow[2] = -1;  // an older pack: Leon's, not a mix
        }
        re4fists::Tuning d;
        re4fists::defaults(&d);
        gArmTune = d.strikes[0];
        gArmGroundTune = d.strikes[re4fists::kGround];
        gArmGroundTune.start = gArmGroundTune.hit = gArmGroundTune.cancel = -1;  // the library's own frames
        gArmGroundTune.speed = 1.3f;
        gGroundTune = gArmGroundTune;
        gGroundTune.speed = 1.25f;
        gGroundTune.step = 0.0f;  // the approach alone takes him to the body
        int more = 0;
        for (int k = 0; k < kGroundMore; k++) {
            gGroundMore[k] = rowNamed(kGroundClips[k]);
            more += gGroundMore[k] >= 0;
        }
        gGroundPick = -1;
        if (more) {
            re4_log("fists: %d more blows on one lying (RE6's stomp, low kick, fist)", more);
        }
        if (have) {
            re4_log("fists: the blows with a weapon in the hands: %d of 9, on one lying %s", have,
                    gArmGroundRow[0] >= 0 ? "too" : "none");
        }
    }
    gUsed = 0;
    for (int k = 0; k < kSlots; k++) {
        gUse[k] = -1;
        const re4fists::Strike& s = gTune.strikes[k];
        if (s.set && s.clip[0]) {
            if (strcmp(s.clip, "none") == 0) {
                continue;
            }
            for (int r = 0; r < gRows; r++) {
                if (strcmp(gRow[r].name, s.clip) == 0) {
                    gUse[k] = r;
                }
            }
            if (gUse[k] < 0) {
                re4_log("fists: strike %d: %s is not in fists.dat", k + 1, s.clip);
            }
        } else {
            for (int r = 0; r < gRows; r++) {
                if (gRow[r].slot == k) {
                    gUse[k] = r;
                }
            }
        }
        gUsed += gUse[k] >= 0;
    }
    // the ground blow: the file's clip, else kGroundClip (none: the combo also on the floor)
    gGroundRow = -1;
    {
        const re4fists::Strike& gs = gTune.strikes[re4fists::kGround];
        const char* g = gs.set && gs.clip[0] ? gs.clip : re4fists::kGroundClip;
        for (int r = 0; strcmp(g, "none") != 0 && r < gRows; r++) {
            if (strcmp(gRow[r].name, g) == 0) {
                gGroundRow = r;
            }
        }
        // (DevJunior, 09.12.2026: "habilitar los pisotones de Resident Evil 6 porque siguen sin funcionar"; his pack's
        // fists.dat had 29 strikes, the stomp came with the 30th) said plainly, so a pack without it is found at once
        if (gGroundRow < 0 && strcmp(g, "none") != 0) {
            re4_log("fists: the blow on one lying: %s is not in fists.dat (%d strikes; RE9 Finishers v69 and later have "
                    "RE6's stomp): no stomp, the combo also on the floor", g, gRows);
        }
    }
    // the counter kick: the file's clip, else kCounterClip, else the library's first kick
    gCounterRow = -1;
    const re4fists::Strike& cs = gTune.strikes[kCounter];
    const char* want = cs.set && cs.clip[0] ? cs.clip : re4fists::kCounterClip;
    if (strcmp(want, "none") != 0) {
        for (int r = 0; r < gRows; r++) {
            if (strcmp(gRow[r].name, want) == 0) {
                gCounterRow = r;
            }
        }
        for (int r = 0; gCounterRow < 0 && r < gRows; r++) {
            if (gRow[r].part == 20 || gRow[r].part == 24) {
                gCounterRow = r;
            }
        }
    }
}

void tuning(const char* dat)
{
    char path[1600];
    path[0] = 0;
    if (*dat) {
        snprintf(path, sizeof(path), "%s", dat);
        char* slash = strrchr(path, '/');
        snprintf(slash ? slash + 1 : path, sizeof(path) - (size_t) (slash ? slash + 1 - path : 0), "fists.cfg");
    }
    const bool again = strcmp(path, gCfgPath) != 0;
    if (again) {
        snprintf(gCfgPath, sizeof(gCfgPath), "%s", path);
        gCfgStamp = -2;
    }
    if (!again && ++gCfgCalls < 30) {
        return;
    }
    gCfgCalls = 0;
    struct stat st;
    const long long stamp = *gCfgPath && stat(gCfgPath, &st) == 0
                                ? ((long long) st.st_mtime * 1000000000LL + st.st_mtim.tv_nsec) ^ (long long) st.st_size
                                : -1;
    if (stamp == gCfgStamp) {
        return;
    }
    gCfgStamp = stamp;
    re4fists::defaults(&gTune);
    FILE* f = stamp != -1 ? re4_mod_fopen(gCfgPath) : 0;
    if (f) {
        static char text[16 * 1024];
        const size_t n = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
        text[n] = 0;
        re4fists::parse(text, (unsigned long) n, &gTune);
    }
    build();
    re4_log("fists: the tuning %s: %s, %d blows in the combo", gCfgPath, f ? "read" : "none (the defaults)", gUsed);
    for (int k = 0; k <= re4fists::kGround; k++) {
        const int row = k == kCounter ? gCounterRow : k == re4fists::kGround ? gGroundRow : gUse[k];
        if (row >= 0) {
            const Row& r = gRow[row];
            const re4fists::Strike& s = gTune.strikes[k];
            re4_log("fists: %s %d %s: %s, hit on %d, cancel from %d of %d, reach %.0f mm, step %.0f %%, pace %.0f %%",
                    k == kCounter ? "the counter kick, place" : k == re4fists::kGround ? "the blow on one lying, place"
                                                                        : "blow", k + 1, r.name, re4fists::kicks(s, r.part) ? "kick" : "punch", re4fists::hitFrame(s, r.hit, r.last),
                    re4fists::cancelFrame(s, r.hit, r.cancel, r.last), (int) r.last,
                    (double) re4fists::reachOf(s, r.part), (double) (s.step * 100.0f), (double) (s.speed * 100.0f));
        }
    }
}

unsigned gMissed;  // the room the archive could not be read in (re4_mod_try), 0: it was

void load()
{
    const char* path = re4_mod_fists_path();
    if (strcmp(path, gLoaded) == 0 && (!gMissed || gMissed == re4_mod_try())) {
        tuning(path);
        return;
    }
    static int again;
    if (gMissed && *path && again++ < 5) {
        re4_log("mods: %s was not read before: tried again", path);
    }
    gMissed = *path ? re4_mod_try() : 0;  // until it is read whole
    snprintf(gLoaded, sizeof(gLoaded), "%s", path);
    gRows = gUsed = 0;
    gCfgPath[0] = 0;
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
        gPlace = (u8*) re4_mod_motions_place(1, (unsigned long) size, "Leon's strikes with fists and feet (melee/fists.dat)");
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
    bool ok = count >= 2 && count <= 128 && 0x10 + count * 8 <= (u32) size;
    static u32 at[129];
    for (u32 i = 0; ok && i < count; i++) {
        at[i] = be32At(base + 0x10 + i * 4);
        ok = at[i] >= 0x10 + count * 8 && at[i] < (u32) size && !(at[i] & 3) && (i == 0 || at[i] >= at[i - 1]);
    }
    const u8* tab = ok ? base + at[0] : 0;
    const u32 room = ok ? at[1] - at[0] : 0;
    const u32 n = ok && room >= 8 && memcmp(tab, "FST1", 4) == 0 ? be32At(tab + 4) : 0;
    ok = ok && n >= 1 && n <= kRows && 8 + n * 48 <= room;
    for (u32 i = 0; ok && i < n; i++) {
        const u8* r = tab + 8 + i * 48;
        const u16 entry = be16At(r + 2);
        // the motion's own length (device report 03.12.2026: a strike cut in the Studio before it wrote the table's
        // length too turned the whole archive down); the hit and cancel frames within it
        const u16 last = entry && entry < count ? be16At(base + at[entry]) : 0;
        ok = entry && entry < count && last >= 2 && base[at[entry] + 2] &&
             (r[1] == 10 || r[1] == 16 || r[1] == 20 || r[1] == 24);
        if (ok && last != be16At(r + 4)) {
            re4_log("fists: %s: %s is %u frames long, the table says %u: its own taken", path, (const char*) (r + 16),
                    (unsigned) last, (unsigned) be16At(r + 4));
        }
        if (ok) {
            Row& w = gRow[gRows++];
            w.mot = base + at[entry];
            w.slot = r[0];
            w.part = r[1];
            w.last = last;
            w.hit = be16At(r + 6) > last ? last : be16At(r + 6);
            w.cancel = be16At(r + 8) > last ? last : be16At(r + 8);
            w.travel = be16At(r + 10);
            memcpy(w.name, r + 16, sizeof(w.name) - 1);
            w.name[sizeof(w.name) - 1] = 0;
        }
    }
    if (!ok) {
        gRows = 0;
        re4_log("fists: %s is no archive of strikes (%ld bytes): the knife's", path, size);
        return;
    }
    DvdHeader h;
    memset(&h, 0, sizeof(h));
    h.type = TRANS_MRAM;
    h.size = (u32) size;
    h.dest = (u32) (unsigned long) base;
    re4_formats_part_loaded("mods/fists.drs", 0, 0, &h, (unsigned) (unsigned long) base);
    re4_log("fists: %s: a library of %d strikes", path, gRows);
    tuning(path);
}

bool active()
{
    if (!switchedOn() || !pG || !re4_plays_as_leon()) {
        return false;
    }
    load();
    return gUsed > 0;
}

void stripKnife()
{
    Key.on &= ~(u64) kKnifeKey;
    Key.trg &= ~(u64) kKnifeKey;
    Joy[0].on &= ~kKnifeJoy;
    Joy[0].trg &= ~kKnifeJoy;
}

// Leon's motions at the game's own pace again (DevJunior, 04.12.2026: "después de realizarlo camina y corre muy
// rápido": the blow's pace stayed on his walk and run; the game sets 1, or its slow mode's pace every frame)
void normalPace(cPlayer* pl)
{
    if (pl->Motion.Seq_speed == gPaceSet) {
        pl->Motion.Seq_speed = 1.0f;
    }
}

void showWeapon(cPlayer* pl)
{
    if (gHidden) {
        gHidden = false;
        setWepTrans(pl, 1);
    }
}

// The next place of the combo after `slot` with a blow (-1 none: the first)
int nextSlot(int slot)
{
    for (int k = 1; k <= kSlots; k++) {
        const int s = (slot + k) % kSlots;
        if (slot < 0 && s != (k - 1)) {
            continue;
        }
        if (rowOf(s) >= 0) {
            return s;
        }
    }
    return -1;
}

// One lying on the floor in front (or where the stick points) within kGroundReach of his hips, noted this frame or the
// last (0 none)
cEm* groundTarget(cPlayer* pl, bool press = true)
{
    if (gGroundRow < 0) {
        return 0;
    }
    static int said = 0;
    const unsigned now = re4_pad_frame();
    const f32 sx = (f32) Key.stickX / 56.0f, sy = (f32) Key.stickY / 56.0f;
    const bool stick = sx * sx + sy * sy > 0.3f * 0.3f;
    const f32 aim = stick ? LIMIT_ANGLE(pl->ang.y - atan2f(sx, sy)) : pl->ang.y;
    cEm* best = 0;
    f32 bestD = kGroundReach * kGroundReach;
    for (Lying& l : gLying) {
        if (!l.em || now - l.frame > 2u || l.em->hp <= 0 || !(l.em->be_flag & 1)) {
            continue;
        }
        const cParts* hip = l.em->getPartsPtr(0);
        const f32 dx = hip ? hip->world.x - pl->pos.x : 0.0f, dz = hip ? hip->world.z - pl->pos.z : 0.0f;
        const f32 d = dx * dx + dz * dz;
        const f32 turn = fabsf(wrapPi(atan2f(dx, dz) - aim));
        const char* why = 0;
        if (!hip || fabsf(l.em->pos.y - pl->pos.y) > 600.0f) {
            why = "not on Leon's floor";
        } else if (hip->world.y - l.em->pos.y > kGroundFlat) {
            why = "not flat (kneeling or getting up)";
        } else if (d >= kGroundReach * kGroundReach) {
            why = "too far";
        } else if (turn >= kGroundCone) {
            why = "not in front";
        }
        // (10.12.2026) why a press near one lying was no stomp, for the device's log
        if (why && press && said < 40) {
            said++;
            re4_log("fists: the stomp not on %#x (hp %d/%d, %.0f mm away, hips %.0f mm up, %.0f deg off): %s",
                    (unsigned) l.em->id, (int) l.em->hp, (int) l.em->hp_max, (double) sqrtf(d),
                    hip ? (double) (hip->world.y - l.em->pos.y) : -1.0, (double) (turn * 57.29578f), why);
        }
        if (why || d >= bestD) {
            continue;  // (or one nearer already)
        }
        bestD = d;
        best = l.em;
    }
    if (best && press && said < 40) {
        said++;
        re4_log("fists: the stomp on %#x (hp %d/%d), %.0f mm to his hips", (unsigned) best->id, (int) best->hp,
                (int) best->hp_max, (double) sqrtf(bestD));
    }
    return best;
}

// (DevJunior, 22.12.2026: "hace los otros ataques melee ... para atacar a los zombies en el suelo seguido, tal vez porque no
// permite matarlos asi") one worn down was left to the finisher's prompt, and the key struck a standing combo at nothing:
// now it is the blow on the floor for him too, and that one ends him
void lastBlow(cEm* foe)
{
    if (foe && foe->hp > 1 && re4_finish_ground_ready(foe)) {
        re4_log("fists: the blow on one lying, worn down (life %d): his last", (int) foe->hp);
        foe->hp = 1;
    }
}

// The tackle through a window (DevJunior, 22.12.2026: "la tacleada no puede romper vidrios"): windows and glass (cEmWindow, id
// 0x46) ignore a kick's hurt and the tackle had no other. While he runs in it, one near before him gets the knife's line
extern "C" int re4_box_ram(void);  // runtime/melee.cpp

void tackleGlass(cPlayer* pl)
{
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        if (m->id != 0x46 || m->hp <= 0) {
            continue;
        }
        const f32 dx = m->pos.x - pl->pos.x, dz = m->pos.z - pl->pos.z;
        if (dx * dx + dz * dz > 2200.0f * 2200.0f || fabsf(m->pos.y - pl->pos.y) > 2500.0f) {
            continue;
        }
        const f32 s = sinf(pl->ang.y), c = cosf(pl->ang.y);
        u32 hits = 0;
        for (int k = 0; k < 3 && !hits; k++) {
            Vec a = {pl->pos.x, pl->pos.y + 900.0f + 350.0f * (f32) k, pl->pos.z};
            Vec b = {a.x + s * 1150.0f, a.y, a.z + c * 1150.0f};
            hits = PlWepHitCheck2(pl, &a, &b, 0x10, 1 | 2, 6000.0f);
        }
        if (hits && gSaid < 24) {
            gSaid++;
            re4_log("fists: the tackle into a window (%.0f mm away): %u", (double) sqrtf(dx * dx + dz * dz), (unsigned) hits);
        }
        return;
    }
}

// A blow with the gun (DevJunior, 24.12.2026: "cuando hago Melee con la escopeta no puedo romper cosas o ventanas"): strike's
// line ends at the hand, the stock and the barrel reach past it, and it runs at the chest's height, over crates and barrels.
// What stands before him within the gun's reach, at four heights, gets the knife's line, and the boxes there break
extern "C" int re4_box_swing(float reach);  // runtime/melee.cpp
const f32 kGunReach = 1300.0f;     // mm from his middle
const f32 kGunBoxes = 850.0f;      // to a box's side

u32 gunBreaks(cPlayer* pl)
{
    const f32 s = sinf(pl->ang.y), c = cosf(pl->ang.y);
    u32 hits = 0;
    const f32 heights[4] = {500.0f, 850.0f, 1200.0f, 1550.0f};
    for (const f32 up : heights) {
        Vec a = {pl->pos.x, pl->pos.y + up, pl->pos.z};
        Vec b = {a.x + s * kGunReach, a.y, a.z + c * kGunReach};
        hits += PlWepHitCheck2(pl, &a, &b, 0x10, 1 | 2, 6000.0f);
    }
    const int boxes = re4_box_swing(kGunBoxes);
    if ((hits || boxes) && gSaid < 24) {
        gSaid++;
        re4_log("fists: the gun's blow: %u on its lines, %d boxes", (unsigned) hits, boxes);
    }
    return hits + (u32) boxes;
}

extern "C" int re4_lock_near(void* pl, float aim, float reach, float cone, Vec* at);  // runtime/locks.cpp
extern "C" int re4_lock_strike(void* pl, float reach);
const f32 kLockMagnet = 1700.0f;  // a door's padlock this near draws the blow when no foe does ...
const f32 kLockStand = 750.0f;    // ... he steps this near it (kLockStep a frame) ...
const f32 kLockStep = 30.0f;
const f32 kLockReach = 1350.0f;   // ... and the blow reaches it from here

// Before the hit: he turns to the nearest foe in front (or where the stick points); that foe (0 none)
cEm* steer(cPlayer* pl)
{
    if (gSlot == re4fists::kGround) {
        // the ground blow: to the body's hips, and a step there (kGroundStand) before the foot comes down
        cEm* g = gGroundFoe;
        if (!g || g->hp <= 0) {
            return 0;
        }
        const Vec hip = g->getPartsPtr(0)->world;
        f32 turn = wrapPi(atan2f(hip.x - pl->pos.x, hip.z - pl->pos.z) - pl->ang.y);
        turn = turn > kMagnetTurn ? kMagnetTurn : turn < -kMagnetTurn ? -kMagnetTurn : turn;
        pl->ang.y = LIMIT_ANGLE(pl->ang.y + turn);
        const f32 dx = hip.x - pl->pos.x, dz = hip.z - pl->pos.z;
        const f32 d = sqrtf(dx * dx + dz * dz);
        if (d > kGroundStand && d > 1.0f) {
            f32 go = d - kGroundStand;
            const f32 most = kGroundApproach * re4_bullet_share();
            go = go > most ? most : go;
            pl->pos.x += dx / d * go;
            pl->pos.z += dz / d * go;
        }
        return 0;  // (approach() is the standing foes')
    }
    if (gSlot == kCounter) {
        // the counter: the nearest foe all round, at once
        cEm* best = 0;
        f32 bestD = kCounterReach * kCounterReach;
        for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
            if (m->id < 0x10 || m->id >= 0x40 || m->hp <= 0 || fabsf(m->pos.y - pl->pos.y) > 1200.0f) {
                continue;
            }
            const f32 dx = m->pos.x - pl->pos.x, dz = m->pos.z - pl->pos.z;
            if (dx * dx + dz * dz < bestD) {
                bestD = dx * dx + dz * dz;
                best = m;
            }
        }
        if (best) {
            pl->ang.y = LIMIT_ANGLE(atan2f(best->pos.x - pl->pos.x, best->pos.z - pl->pos.z));
        }
        return best;
    }
    const f32 sx = (f32) Key.stickX / 56.0f, sy = (f32) Key.stickY / 56.0f;
    const bool stick = sx * sx + sy * sy > 0.3f * 0.3f;
    const f32 aim = stick ? LIMIT_ANGLE(pl->ang.y - atan2f(sx, sy)) : pl->ang.y;
    cEm* best = 0;
    f32 bestD = gTune.magnet * gTune.magnet;
    for (cEm* m = EmMgr.getActiveWork(); gTune.magnet > 0.0f && m; m = EmMgr.getNext(m)) {
        if (m->id < 0x10 || m->id >= 0x40 || m->hp <= 0 || fabsf(m->pos.y - pl->pos.y) > 1200.0f) {
            continue;
        }
        const f32 dx = m->pos.x - pl->pos.x, dz = m->pos.z - pl->pos.z;
        const f32 d = dx * dx + dz * dz;
        if (d < bestD && fabsf(wrapPi(atan2f(dx, dz) - aim)) < kMagnetCone) {
            bestD = d;
            best = m;
        }
    }
    f32 turn;
    if (best) {
        turn = wrapPi(atan2f(best->pos.x - pl->pos.x, best->pos.z - pl->pos.z) - pl->ang.y);
        turn = turn > kMagnetTurn ? kMagnetTurn : turn < -kMagnetTurn ? -kMagnetTurn : turn;
    } else if (Vec lock; gSlot != kSpecial && re4_lock_near(pl, aim, kLockMagnet, kMagnetCone, &lock)) {
        const f32 dx = lock.x - pl->pos.x, dz = lock.z - pl->pos.z;
        const f32 d = sqrtf(dx * dx + dz * dz);
        turn = wrapPi(atan2f(dx, dz) - pl->ang.y);
        turn = turn > kMagnetTurn ? kMagnetTurn : turn < -kMagnetTurn ? -kMagnetTurn : turn;
        if (d > kLockStand) {
            const f32 most = kLockStep * re4_bullet_share();
            const f32 go = d - kLockStand > most ? most : d - kLockStand;
            pl->pos.x += dx / d * go;
            pl->pos.z += dz / d * go;
        }
    } else if (stick) {
        turn = wrapPi(aim - pl->ang.y);
        turn = turn > kSteerTurn ? kSteerTurn : turn < -kSteerTurn ? -kSteerTurn : turn;
    } else {
        return 0;
    }
    pl->ang.y = LIMIT_ANGLE(pl->ang.y + turn);
    return best;
}

// Before the hit: closer to `foe` until it stands within the blow's reach (`share` the pace's: the bullet time)
void approach(cPlayer* pl, const cEm* foe, f32 reach, f32 share)
{
    if (!foe) {
        return;
    }
    const f32 dx = foe->pos.x - pl->pos.x, dz = foe->pos.z - pl->pos.z;
    const f32 d = sqrtf(dx * dx + dz * dz);
    const f32 want = reach + kBodyGap;
    if (d <= want || d < 1.0f) {
        return;
    }
    f32 go = d - want;
    const f32 most = kApproach * share;
    go = go > most ? most : go;
    pl->pos.x += dx / d * go;
    pl->pos.z += dz / d * go;
}

void drawGround();

bool strikeAt(cPlayer* pl, const Row& r, const re4fists::Strike& s, bool last)
{
    // the shape of the blow from fists_cfg.h, as CubeEvil4 Studio marks it on its hit frame
    // the parts' places as the knife takes them (their matrices' origins, pl_knife.cpp hitCheck)
    // (the library takes the hand or foot that reaches farthest forward; the ground blow 047's: the left fist, since
    // 16.12.2026: until then the right foot, part 20, which never came down on the body)
    const int part = r.part;
    if (gSlot == kSpecial) {
        // the shoulder's or the turning limb's: the kick's hurt round the limb, half a step before Leon
        const cParts* q = pl->getPartsPtr(gSpecialTurns ? part : 2);
        Vec at = {q->mat[0][3], q->mat[1][3], q->mat[2][3]};
        if (!gSpecialTurns) {
            at.x += sinf(pl->ang.y) * 300.0f;
            at.z += cosf(pl->ang.y) * 300.0f;
        }
        const u32 hits = PlWepHitCheck3(&at, 0x14, kSpecialBall, 0xA) + (re4_lock_strike(pl, kLockReach) ? 1 : 0);
        if (hits) {
            SndCall(1, re4_blow_sound(), &pl->pos, 0, 0, pPL);
        }
        if (gSaid < 24 && (hits || last)) {
            gSaid++;
            re4_log("fists: %s: %u hit", r.name, (unsigned) hits);
        }
        return hits != 0;
    }
    if (gSlot == re4fists::kGround) {
        lastBlow(gGroundFoe);
    }
    const cParts* lp = pl->getPartsPtr(part);
    const cParts* cp = pl->getPartsPtr(2);
    const float l[3] = {lp->mat[0][3], lp->mat[1][3], lp->mat[2][3]};
    const float c[3] = {cp->mat[0][3], cp->mat[1][3], cp->mat[2][3]};
    const re4fists::Shape sh = re4fists::shapeOf(s, part, c, l);
    Vec a = {sh.a[0], sh.a[1], sh.a[2]}, b = {sh.b[0], sh.b[1], sh.b[2]};
    // a punch: the knife's hurt (0x10) on the foes round the fist's reach (kPunchBall), not along one thin line (the
    // knife sweeps seven; DevJunior's log 03.12.2026: nearly every punch "0 hit")
    // a kick: Leon's own kick's hurt (0x14, it knocks the foe over) only for the combo's last blow and the counter;
    // earlier in the combo the knife's (a flinch: DevJunior, 04.12.2026, "con un golpe manda a volar a los zombies",
    // and the combo had no one left to strike)
    u32 n;
    re4_dog_low(&a);  // (a plaga dog, 25.12.2026: he is half as tall as a villager)
    if (sh.kick) {
        // (the ground blow: the knife's hurt, as the knife on one lying; the kick's 0x14 knocks over the standing)
        // (DevJunior, 10.12.2026, a video: "las patadas del combo Melee son muy poderosas y mandan a volar a los
        // zombies, no deberían hacerlo como las patadas de eventos") Leon's own kick's hurt (0x14: the foe thrown
        // off his feet and over) only for the counter in bullet time, as the prompt's kick; the combo's kicks, its
        // last too, the knife's (0x10): a flinch, the remake's reactions step him back
        const bool finish = gSlot == kCounter;
        n = PlWepHitCheck3(&a, finish ? 0x14 : 0x10, sh.radius, 0xA);
        // (DevJunior, 09.12.2026: "que las patadas vuelvan a alejar a los enemigos colindantes") every kick also
        // reaches the others close by (kKickPush more): with the knife's hurt since 10.12.2026 (they flinch back, not
        // fly; the counter's still the kick's); the one the kick struck is not hurt twice (dmg m_Flag). Not the stomp.
        if (gSlot != re4fists::kGround) {
            const u32 pushed = PlWepHitCheck3(&a, finish ? 0x14 : 0x10, sh.radius + kKickPush, 0xA);
            if (pushed > n && gSaid < 24) {
                re4_log("fists: blow %d knocks back %u close by", gSlot + 1, (unsigned) (pushed - n));
            }
            n = pushed > n ? pushed : n;
        }
    } else {
        Vec mid = {(sh.b[0] + l[0]) * 0.5f, (sh.b[1] + l[1]) * 0.5f, (sh.b[2] + l[2]) * 0.5f};
        re4_dog_low(&mid);
        n = PlWepHitCheck3(&mid, 0x10, kPunchBall, 0xA);
    }
    // (DevJunior, 05.12.2026: "que el melee de re6 pueda romper cristales como el de la casa de la villa para conseguir
    // la granada") the glass: the knife's line too, from his chest through the blow's far end, as the knife's slash
    // (pl_knife.cpp hitCheck: PlWepHitCheck2 0x10, a line). The windows and glass (cEmWindow, id 0x46) break from the
    // knife's hurt (GetWepSizeGroup 0x10: 2) but never meet the sphere of PlWepHitCheck3, and a kick's 0x14 they ignore
    // (cEmWindow::DmCk). A foe the sphere hurt already is not hurt twice (dmg m_Flag); no map effects, no shot counted.
    {
        Vec from = {c[0], c[1], c[2]};
        Vec to = sh.kick ? a : b;
        Vec d;
        PSVECSubtract(&to, &from, &d);
        const f32 len = PSVECMag(&d);
        if (len > 1.0f) {
            PSVECScale(&d, &d, (len + kGlassPast) / len);  // a little past the fist or the foot
            PSVECAdd(&from, &d, &to);
            const u32 line = PlWepHitCheck2(pl, &from, &to, 0x10, 1 | 2, 6000.0f);
            if (line && !n && gSaid < 24) {
                re4_log("fists: blow %d's line hit %u (glass or a foe the sphere missed)", gSlot + 1, (unsigned) line);
            }
            n += line;
        }
    }
    // a door's padlock or chain (the ground blow's foot does not reach it)
    if (gSlot != re4fists::kGround && re4_lock_strike(pl, kLockReach)) {
        n++;
    }
    if (gArm && gSlot != re4fists::kGround) {
        n += gunBreaks(pl);
    }
    if (n) {
        SndCall(1, re4_blow_sound(), &pl->pos, 0, 0, pPL);
    }
    if ((gSaid < 24 && (n || last)) || n) {
        gSaid++;
        re4_log("fists: blow %d %s %s on frame %.0f: %u hit", gSlot + 1, r.name,
                re4fists::kicks(s, r.part) ? "kicks" : "punches", (double) pl->Motion.Seq_frame, (unsigned) n);
    }
    return n != 0;
}

// The same with the elites who block it from the front (runtime/challenge_foes.cpp; the tackle and one on the floor: not)
bool strike(cPlayer* pl, const Row& r, const re4fists::Strike& s, bool last)
{
    const bool may = gSlot != kSpecial && gSlot != re4fists::kGround;
    if (may) {
        re4_elite_guard(1);
    }
    const bool hit = strikeAt(pl, r, s, last);
    return (may && re4_elite_guard(0) > 0) || hit;
}

void plFist(cPlayer* pl)
{
    if (gRowNow < 0 || gSlot < 0) {
        normalPace(pl);
        EndPlDamage();
        return;
    }
    const Row& r = gRow[gRowNow];
    const re4fists::Strike& s = tuneOf(gSlot);
    // the strike's own Resident Evil 6 camera, if the pack's fincam.dat has it (port/tools/re6_cameras.py)
    if (gTune.cameras) {
        re4_fists_cam_frame(r.name, pl->r_no_2 == 0 ? 0.0f : pl->Motion.Seq_frame,
                            re4fists::endFrame(s, r.hit, r.cancel, r.last));
    }
    switch (pl->r_no_2) {
    case 0:
        MotionSetCore(pl, &pl->Motion, r.mot, 0, 3, 1, re4fists::startFrame(s, r.hit, r.last));
        pl->Motion.Seq_speed = gPaceSet = s.speed * re4_bullet_share();
        gFirst = true;
        if (gSlot == kCounter) {
            steer(pl);  // turned to the foe before the kick's first frame
        } else if (!gHidden && !armed(gSlot)) {
            gHidden = true;
            setWepTrans(pl, 0);
        } else if (gHidden && armed(gSlot)) {
            showWeapon(pl);  // (after a ground blow with the bare hands one that keeps the gun)
        }
        if (pl->Body) {
            pl->Body->setKnife(false);
        }
        gHit = false;
        SndCall(1, 3, &pl->pos, 0, 0, pPL);
        pl->r_no_2 = 1;
        break;
    case 1: {
        const int hit = re4fists::hitFrame(s, r.hit, r.last);
        const int cancel = re4fists::cancelFrame(s, r.hit, r.cancel, r.last);
        pl->Motion.Seq_speed = gPaceSet = s.speed * re4_bullet_share();  // (the game's slow sets it every frame)
        cEm* foe = 0;
        if (pl->Motion.Seq_frame < (f32) hit && !(gSlot == kSpecial && gSpecialTurns)) {
            foe = steer(pl);
        }
        const Vec before = pl->pos;
        // no foot IK on the floor (ik.cpp InverseKinematics puts a foot within the leg's reach on the floor: a blow's kick
        // was pulled down, the leg bent wrong; DevJunior, 03.12.2026: "algunas piernas se buguean"); player.cpp clears it
        // every frame
        pl->setStatus(EM_STATUS_IK_OFF);
        const u32 end = MotionMove(pl, 0);
        // (the first frame from a later start frame: the root's offset there is no move)
        const f32 step = gFirst ? 0.0f : s.step;
        if (gFirst) {
            pl->pos.y = before.y;
        }
        gFirst = false;
        pl->pos.x = before.x + (pl->pos.x - before.x) * step;
        pl->pos.z = before.z + (pl->pos.z - before.z) * step;
        approach(pl, foe, re4fists::reachOf(s, r.part), re4_bullet_share());
        if (gSlot == kSpecial && !gSpecialTurns && pl->Motion.Seq_frame >= 3.0f && ((int) pl->Motion.Seq_frame & 1)) {
            tackleGlass(pl);
            const int boxes = re4_box_ram();
            if (boxes && gSaid < 24) {
                gSaid++;
                re4_log("fists: the tackle breaks %d box%s", boxes, boxes > 1 ? "es" : "");
            }
        }
        // the blow lands on its hit frame or, missing, over the kHitFrames after it (the foe steps in)
        // (the last frame of the window: the next frame passes it, at the blow's pace; a miss is told too)
        if (!gHit && pl->Motion.Seq_frame >= (f32) hit && pl->Motion.Seq_frame <= (f32) (hit + kHitFrames)) {
            gHit = strike(pl, r, s, pl->Motion.Seq_frame + pl->Motion.Seq_speed > (f32) (hit + kHitFrames));
        }
        // (a tap anywhere in the blow waits for its cancel frame; until 04.12.2026 only kQueue frames, so a tap
        // before the hit was lost: DevJunior, "no hay movimiento coherente")
        if (pl->Motion.Seq_frame >= (f32) cancel && gSlot == re4fists::kGround) {
            // the ground blow ends at its cancel (Leon up again); a press meanwhile strikes again on one lying, else
            // the combo
            cEm* again = gQueued > 0 ? groundTarget(pl) : 0;
            // (17.12.2026, DevJunior: "la animación de golpe cuando están tirados a veces nomás pasa una vez") the one
            // just struck is no longer noted as lying while his hurt plays (DownWakeWait asks about him again after
            // it): still flat and near, he takes the next blow
            if (!again && gQueued > 0 && gGroundFoe && gGroundFoe->hp > 0 && (gGroundFoe->be_flag & 1)) {
                const cParts* hip = gGroundFoe->getPartsPtr(0);
                const f32 dx = hip ? hip->world.x - pl->pos.x : 0.0f, dz = hip ? hip->world.z - pl->pos.z : 0.0f;
                if (hip && hip->world.y - gGroundFoe->pos.y <= kGroundFlat && dx * dx + dz * dz < kGroundReach * kGroundReach &&
                    fabsf(gGroundFoe->pos.y - pl->pos.y) <= 600.0f) {
                    again = gGroundFoe;
                }
            }
            const int next = gQueued > 0 && !again ? nextSlot(-1) : -1;
            gQueued = 0;
            if (again || next >= 0) {
                gGroundFoe = again;
                gSlot = again ? re4fists::kGround : next;
                if (again) {
                    drawGround();
                }
                gRowNow = rowOf(gSlot);
                gStrikes++;
                pl->r_no_2 = 0;
                break;
            }
            showWeapon(pl);
            normalPace(pl);
            gSlot = gRowNow = -1;
            EndPlDamage();
            break;
        }
        if (pl->Motion.Seq_frame >= (f32) cancel) {
            // (10.12.2026) a press during a blow that knocked the Ganado over: the stomp on him, not the combo's
            // next blow into the air
            cEm* lying = gQueued > 0 && gSlot < kSlots ? groundTarget(pl) : 0;
            if (lying) {
                gQueued = 0;
                gGroundFoe = lying;
                gSlot = re4fists::kGround;
                drawGround();
                gRowNow = rowOf(gSlot);
                gStrikes++;
                pl->r_no_2 = 0;
                break;
            }
            const int next = gQueued > 0 && gSlot < kSlots ? nextSlot(gSlot) : -1;
            if (next >= 0) {
                gQueued = 0;
                gSlot = next;
                gFresh = false;
                gRowNow = rowOf(next);
                gStrikes++;
                pl->r_no_2 = 0;
                break;
            }
            const f32 sx = (f32) Key.stickX / 56.0f, sy = (f32) Key.stickY / 56.0f;
            if ((Key.on & kAim) || (Key.trg & kRun) || sx * sx + sy * sy > 0.5f * 0.5f) {
                showWeapon(pl);
                normalPace(pl);
                gSlot = gRowNow = -1;
                EndPlDamage();
                break;
            }
        }
        // (DevJunior, 03.12.2026: "las animaciones de re6 son algo lentas") not the RE6 clip's whole way back to
        // its stance: re4fists::endFrame, the game's own stand blends in from there
        if (end || pl->Motion.Seq_frame >= (f32) re4fists::endFrame(s, r.hit, r.cancel, r.last)) {
            showWeapon(pl);
            normalPace(pl);
            gSlot = gRowNow = -1;
            EndPlDamage();
        }
        break;
    }
    }
}

// The frame hook: a blow cut short by a hit, a grab or an event shows the gun again
void watch(unsigned)
{
    cPlayer* pl = pPL;
    if (!pl || gSlot < 0 || (pl->r_no_0 == 4 && Pl_func_tbl[4] == plFist)) {
        return;
    }
    if (gSaid < 24) {
        gSaid++;
        re4_log("fists: blow %d cut short (routine %d/%d): the gun shown", gSlot + 1, (int) pl->r_no_0, (int) pl->r_no_1);
    }
    gSlot = gRowNow = -1;
    showWeapon(pl);
    normalPace(pl);
}

bool striking(cPlayer* pl)
{
    return gSlot >= 0 && pl->r_no_0 == 4 && Pl_func_tbl[4] == plFist;
}

// The blow on one lying drawn (gGroundPick)
void drawGround()
{
    gGroundPick = -1;
    if (gTune.strikes[re4fists::kGround].set) {
        return;
    }
    int c[kGroundMore + 1], n = 0;
    c[n++] = -1;
    for (int k = 0; k < kGroundMore; k++) {
        if (gGroundMore[k] >= 0 && k != 2) {  // (the fist only by the Studio's choice: "las puras patadas")
            c[n++] = gGroundMore[k];
        }
    }
    for (int tries = 0; tries < 8; tries++) {
        gGroundSeed = gGroundSeed * 1664525u + 1013904223u;
        gGroundPick = c[(gGroundSeed >> 16) % (u32) n];
        if (n == 1 || gGroundPick != gGroundLast) {
            break;
        }
    }
    gGroundLast = gGroundPick;
}

void start(cPlayer* pl, int slot);

// The blows outside the combo for this press: the tackle while he runs, the turning blow with one close behind him and
// nobody in front. true: it plays
bool special(cPlayer* pl)
{
    const char* name = 0;
    if (pl->r_no_1 == 3) {
        if (re4_finish_takedown()) {  // (22.12.2026) at one who reels: round his neck and down with him
            return true;
        }
        name = kTackle;
    } else {
        bool front = false, back = false;
        for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
            if (m->id < 0x10 || m->id >= 0x40 || m->hp <= 0 || fabsf(m->pos.y - pl->pos.y) > 1200.0f) {
                continue;
            }
            const f32 dx = m->pos.x - pl->pos.x, dz = m->pos.z - pl->pos.z;
            const f32 d = dx * dx + dz * dz;
            const f32 turn = fabsf(wrapPi(atan2f(dx, dz) - pl->ang.y));
            front = front || (d < 2200.0f * 2200.0f && turn < 1.4f);
            back = back || (d < kBehindReach * kBehindReach && turn > 2.2f);
        }
        if (back && !front) {
            name = kBehind;
        }
    }
    const int row = name ? rowNamed(name) : -1;
    if (row < 0) {
        return false;
    }
    re4fists::Tuning d;
    re4fists::defaults(&d);
    gSpecialTune = d.strikes[0];
    gSpecialTune.start = gSpecialTune.hit = gSpecialTune.cancel = -1;
    gSpecialTune.start = 0;  // the whole clip: his way in the tackle, his turn in the other
    gSpecialTune.step = 1.0f;
    gSpecialTune.speed = 1.2f;
    gSpecialRow = row;
    gSpecialTurns = name == kBehind;
    start(pl, kSpecial);
    return true;
}

void start(cPlayer* pl, int slot)
{
    static bool hooked = false;
    if (!hooked) {
        hooked = true;
        re4_add_play_hook(watch);
    }
    pl->interrupt();
    gBegan = re4_pad_frame();
    gFresh = true;
    gSlot = slot;
    if (slot == re4fists::kGround) {
        drawGround();
    }
    gRowNow = rowOf(slot);
    gQueued = 0;
    gStrikes++;
    SetPlDamage(0, plFist);
    if (gSaid < 24 || gStrikes % 50 == 0) {
        gSaid++;
        re4_log("fists: %s (%s), strike %u", slot == kCounter ? "the counter kick" : slot == re4fists::kGround ?
                "the blow on one lying" : "a blow", gRow[gRowNow].name, gStrikes);
    }
}

}  // namespace

extern "C" {

// mod_preload.cpp: read now if it is not yet; 1 there, 0 no pack has one, -1 it could not be read (tried again)
int re4_fists_preload(void)
{
    load();
    return gMissed ? -1 : gRows > 0;
}

// Patch 0928 through runtime/finisher.cpp re4_ground_prompt (em10 DownWakeWait, each frame a Ganado lies on the floor):
// noted for the ground blow
void re4_fists_lying(void* p)
{
    cEm* em = (cEm*) p;
    if (!em) {
        return;
    }
    const unsigned now = re4_pad_frame();
    Lying* slot = 0;
    for (Lying& l : gLying) {
        if (l.em == em) {
            slot = &l;
            break;
        }
        if (!slot && (!l.em || now - l.frame > 2u)) {
            slot = &l;
        }
    }
    if (slot) {
        slot->em = em;
        slot->frame = now;
    }
}

// runtime/dodge.cpp: a blow past its cancel frame may give way to a dodge (DevJunior, 03.12.2026: "algunos esquives
// no suceden"); 1 then (with `end` the blow ends: the gun shown again)
int re4_fists_yield(int end)
{
    cPlayer* pl = pPL;
    if (!pl || !striking(pl) || gRowNow < 0) {
        return 0;
    }
    const Row& r = gRow[gRowNow];
    const re4fists::Strike& s = tuneOf(gSlot);
    if (pl->Motion.Seq_frame < (f32) re4fists::cancelFrame(s, r.hit, r.cancel, r.last)) {
        return 0;
    }
    if (end) {
        showWeapon(pl);
        gSlot = gRowNow = -1;
    }
    return 1;
}

void re4_fists_set(int v)
{
    v = v ? 1 : 0;
    if (gOn.exchange(v) != v) {
        re4_log("fists: Leon's fists %s (a mod pack's melee/fists.dat)", v ? "on" : "off");
    }
}

// runtime/parry.cpp: 1 while Leon throws a blow of the combo (a parry may turn a Ganado's blow aside meanwhile)
int re4_fists_striking(void)
{
    return pPL && striking(pPL) ? 1 : 0;
}

// runtime/melee.cpp: the knife key's taps are the fists' (not the hatchet's combo)
int re4_fists_active(void)
{
    return active() && !gKeyMode.load() ? 1 : 0;
}

// runtime/aim_options.cpp (any thread): the fire key pressed without aiming
void re4_fists_press(void)
{
    if (gKeyMode.load()) {
        gPresses.fetch_add(1);
    }
}

// runtime/aim_options.cpp (any thread): the fists on the fire key (1) or on the knife key's taps (0)
void re4_fists_key(int on)
{
    on = on ? 1 : 0;
    if (gKeyMode.exchange(on) != on) {
        gPresses.store(0);
        re4_log("fists: the blows on %s", on ? "the fire key without aiming (the knife key's taps: the hatchet's combo)"
                                             : "the knife key's taps");
    }
}

// runtime/parry.cpp re4_parry_input, before it reads the keys: the knife key as the pad has it
void re4_fists_pre(cPlayer* pl)
{
    (void) pl;
    gRawDown = (Key.on & kKnifeKey) || (Joy[0].on & kKnifeJoy);
}

// runtime/parry.cpp re4_parry_input, after it read the keys: a tap of the knife key strikes; held, the knife
void re4_fists_input(cPlayer* pl)
{
    if (!pl || !active()) {
        gHeld = 0;
        gPresses.store(0);
        return;
    }
    if (!striking(pl)) {
        gArm = armNow();
    }
    if (gKeyMode.load()) {
        gHeld = 0;  // the knife key is the knife's and the hatchet's
        // (31.12.2026, one A for all on the touch screen: CoreTouch.simple) A held while the game offers an action: that, no blow
        gOffer = ActBtn.isActive() ? 6 : gOffer > 0 ? gOffer - 1 : 0;
        const bool press = gPresses.exchange(0) > 0 && !(gOffer && (Joy[0].on & kActionJoy));
        if (!press) {
            return;
        }
        if (striking(pl)) {
            gQueued = kQueue;
            return;
        }
        const bool free = pl->r_no_0 == 0 && pl->r_no_1 <= 5 && !(Key.on & kAim) &&
                          !pl->stat.check(cPlayer::F_EVENT) && !pl->stat.check(cPlayer::F_CROUCH) && pG->Rno0 == 3 &&
                          !StaFlagChk(pG, STA_EVENT) && !StaFlagChk(pG, STA_SUB_SCRN);
        if (free) {
            if ((gGroundFoe = groundTarget(pl)) != 0) {
                start(pl, re4fists::kGround);
                return;
            }
            if (special(pl)) {
                return;
            }
            const int slot = nextSlot(-1);
            if (slot >= 0) {
                start(pl, slot);
            }
        }
        return;
    }
    const bool down = (Key.on & kKnifeKey) || (Joy[0].on & kKnifeJoy);
    if (down && !gRawDown) {
        gHeld = 0;  // the parry holds the key for its answer: the knife's
        return;
    }
    if (striking(pl)) {
        if (down && gHeld == 0) {
            gQueued = kQueue;
        }
        gHeld = down ? gHeld + 1 : 0;
        stripKnife();
        return;
    }
    const bool free = ((pl->r_no_0 == 0 && pl->r_no_1 <= 5 && !(Key.on & kAim)) || fromAim(pl)) &&
                      !pl->stat.check(cPlayer::F_EVENT) && !pl->stat.check(cPlayer::F_CROUCH) && pG->Rno0 == 3 && !StaFlagChk(pG, STA_EVENT) &&
                      !StaFlagChk(pG, STA_SUB_SCRN);
    if (!free && gHeld == 0) {
        return;
    }
    if (down) {
        gHeld++;
        if (gHeld <= kTap) {
            stripKnife();
        } else if (gHeld == kTap + 1) {
            Key.trg |= kKnifeKey;  // held: the knife's stance, its press now
            Joy[0].trg |= kKnifeJoy;
        }
        return;
    }
    const bool tap = gHeld > 0 && gHeld <= kTap;
    gHeld = 0;
    if (tap && free) {
        if ((gGroundFoe = groundTarget(pl)) != 0) {
            start(pl, re4fists::kGround);
            return;
        }
        if (special(pl)) {
            return;
        }
        const int slot = nextSlot(-1);
        if (slot >= 0) {
            start(pl, slot);
        }
    }
}

// runtime/dodge.cpp: a clip of the library by its name (the dives, getting up; port/tools/re6_moves_pack.py), its last
// frame, the frame until which he is not hurt and the one from which it may end; 0 none
// runtime/quick_shot.cpp: whether the blows are on, and a pack has them
int re4_fists_on(void)
{
    return active() ? 1 : 0;
}

// runtime/quick_shot.cpp: the fire key went down a moment before the aim key and began a blow: one at most `age` frames old, that
// struck nobody yet, ends for the shot
int re4_fists_drop(void* player, int age)
{
    cPlayer* pl = (cPlayer*) player;
    if (!pl || !striking(pl) || gHit || !gFresh || re4_pad_frame() - gBegan > (unsigned) age) {
        return 0;
    }
    showWeapon(pl);
    normalPace(pl);
    gSlot = gRowNow = -1;
    gQueued = 0;
    return 1;
}

void* re4_fists_clip(const char* name, unsigned* last, unsigned* safe, unsigned* cancel)
{
    load();
    const int r = gRows > 0 ? rowNamed(name) : -1;
    if (r < 0) {
        return 0;
    }
    *last = gRow[r].last;
    *safe = gRow[r].hit;
    *cancel = gRow[r].cancel;
    return gRow[r].mot;
}

// runtime/dodge.cpp (the game thread, in Leon's input): the counter kick now; 1 and its hit frame in game frames at its
// pace (`hitFrames`) when it starts, 0 without a pack's fists.dat or a kick in it
int re4_fists_counter(cPlayer* pl, float* hitFrames)
{
    if (!pl || !pG || !re4_plays_as_leon()) {
        return 0;
    }
    load();
    if (gCounterRow < 0) {
        return 0;
    }
    const Row& r = gRow[gCounterRow];
    const re4fists::Strike& s = gTune.strikes[kCounter];
    if (hitFrames) {
        *hitFrames = (f32) re4fists::hitFrame(s, r.hit, r.last) / (s.speed > 0.1f ? s.speed : 1.0f);
    }
    showWeapon(pl);
    start(pl, kCounter);
    return 1;
}

// For the tests: the blows with a weapon the active archive has (6 and the one on the floor)
int re4_fists_armed_count(void)
{
    load();
    int n = (gArmGroundRow[0] >= 0) + (gArmGroundRow[2] >= 0);
    for (int a = 0; a < kArms; a++) {
        for (int k = 0; k < 3; k++) {
            n += gArmRow[a][k] >= 0;
        }
    }
    return n;
}

// For the tests: the counter kick's row (-1 none)
int re4_fists_counter_row(void)
{
    load();
    return gCounterRow;
}

// For the tests: the strikes the active archive holds, the combo's blows (<< 8)
int re4_fists_count(void)
{
    load();
    return gRows | gUsed << 8;
}

// For the tests: the library's row the combo's place `slot` plays (-1 none)
// runtime-test: HUNK's combo in the pack (0..3 blows, each hit before its cancel), + 0x10 when he strikes with it now
int re4_fists_hunk(void)
{
    load();
    int have = 0;
    for (int r : gHunkRow) {
        have += r >= 0 && gRow[r].hit < gRow[r].cancel && gRow[r].cancel <= gRow[r].last;
    }
    const int arm = gArm;
    gArm = 2;
    const bool his = have && gHunkRow[0] >= 0 && rowOf(0) == gHunkRow[0];
    gArm = arm;
    return have | (his ? 0x10 : 0);
}

int re4_fists_slot_row(int slot)
{
    load();
    return slot >= 0 && slot < kSlots ? gUse[slot] : -1;
}

}  // extern "C"
