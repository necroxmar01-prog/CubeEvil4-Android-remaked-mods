// Leon's finishers (wish of DevJunior, 13.11.2026: the PC mod "RE9 Melee - Hatchet - Finishers for Leon", "turn this
// into the remake, its controls too"). Compiled with the game's flags into libre4_main (re4_gamehooks_obj); the app's
// "Finishers" (the third aim word's bit 13, runtime/aim_options.cpp) switches them, on by default; they need a mod
// pack's melee/finish.dat (port/tools/re9_finisher_pack.py, from the PC mod's motions), read once to the place for the
// mods' character archives (runtime/mod_place.cpp) and converted as a read archive is (under the name
// mods/finish.drs).
//
// The controls are the game's own, as in the 2023 remake: the action button on the prompt over a stunned Ganado.
//  - On a kneeling one (em10KneeDownAction, the kick's prompt): the hatchet finisher (h4): Leon draws his knife (a
//    skin's axe), strikes the neck and finishes him on the floor.
//  - On a standing stunned one (em10KickAction): a finisher with the weapon in Leon's hands (handguns c2, shotguns
//    and machine guns c3c, rifles c4b2, magnums c5b) when its magazine holds a round: he grabs the Ganado and fires
//    once (the weapon object's own shot: muzzle flash, sound, a round spent).
//  - On one lying on the floor (wish of DevJunior, 16.11.2026: "the finishers on the ground"; em10.cpp DownWakeWait,
//    R1 0x1E, patch 0928 asks re4_ground_prompt every frame): the game's "execute" prompt (ACT_EXECUTE) while Leon
//    stands or walks within kGroundReach of the body's hips, facing it (kGroundCone); a knife decapitation or a
//    hatchet blow on the ground, of a body face down (kind 2) or face up (kind 3: the hips' forward axis up). The
//    Ganado is put so that the pair's body lies where his lies (its hips, the line to its neck: the table's FIN2
//    fields) on the frame its motion starts (hokan 0: no jump), Leon walks to the pair's place in kCatchFrames.
// runtime/melee.cpp draws them among the other moves (its random mix); HUNK's rule holds as for the neck break: a
// Ganado with a parasite or a core gets the game's kick (on the floor: no prompt).
//
// Both play as the game's own neck break does (em10.cpp Dm_NeckBreak, R1 0x15: the enemy dies, its motion plays, at
// its end the body lies dead): patch 0921 lets re4_finish_catch put Leon at the PC pair's distance in front of the
// Ganado (EmCatchPLSet: type 1 Leon steps there, the kneeling enemy stays; type 2 both close half the gap) and give
// him plFinish; re4_melee_motion (patch 0904) hands Dm_NeckBreak the enemy's motion and sequence (Free 1 on the kill:
// the game's crack and the weapon falling; 0x80 once the body is down: no foot IK). Both motions carry the PC pair's
// root motion (joint kinds 1 / 0x40, played with MotionSetCore's flags bit 0), so they move on the floor together.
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
#include "esp.h"
#include "rnd.h"
#include "game.h"
#include "em.h"
#include "em_sub.h"
#include "em10.h"
#include "emwep.h"
#include "atari.h"
#include "joy.h"
#include "act_btn.h"

#include <atomic>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "combat_cfg.h"

extern "C" int re4_blow_sound(void);  // cheats.cpp
extern "C" void re4_achv_mod(int what, const void* em);  // runtime/achievements.cpp
extern "C" void re4_log(const char* fmt, ...);
extern "C" void re4_add_play_hook(void (*hook)(unsigned));  // core_bridge.cpp: not while a room is torn down
extern "C" void re4_fists_lying(void* em);                     // runtime/fists.cpp: one lying, noted
extern "C" int re4_crawl_has(void);  // runtime/crawl.cpp
extern "C" int re4_crawl_start(void* em);
extern "C" int re4_crawl_move(void* em);
extern "C" void re4_crawl_end(void* em);
extern "C" unsigned re4_pad_frame(void);                         // the frame counter (runtime/fists.cpp uses it too)
extern "C" void* re4_mod_motions_place(int slot, unsigned long size, const char* what);  // runtime/mod_place.cpp
extern "C" unsigned re4_mod_try(void);  // runtime/mod_place.cpp: the number of the room, a pack not read is tried again in the next
extern "C" const char* re4_mod_finish_path(void);            // runtime/dvd.cpp
extern "C" const re4combat::Tuning* re4_combat_tuning(unsigned* version);  // runtime/combat_tuning.cpp
extern "C" void re4_finish_cam_frame(const char* name, f32 frame);  // runtime/finisher_cam.cpp
extern cPlayer* pPL;

extern "C" int re4_salvador_skinned(void* em);  // runtime/salvador_skin.cpp
extern "C" int re4_move_crouched(void);  // runtime/locomotion.cpp

extern "C" int re4_plays_as_leon(void);  // runtime/cheats.cpp: Leon, or HUNK in the story (his skeleton and motions)
namespace {

// (DevJunior, 26.12.2026, pictures 1798270698337 to ..524 and report 20261226-011913: a Ganado walking off through the wood
// with his trunk level in the air) The finishers' motions turn the root's bone (part 0) of the one they are done to, up to 152
// degrees at their end; none of the game's or the pack's own motions for him has a key for it, and the game keeps what a
// bone without keys had. Whoever lived through a finisher (r6-throw: 89 degrees) got up and walked on like that. Now the
// first motion after it that has no key for that bone finds it straight; the game's blend from the last pose does the rest.
unsigned gRootedSaid;

bool turnsRoot(const MOTION_INFO& w)
{
    for (int i = 0; i < w.Joint_num; i++) {
        const int kind = w.pJoint_kind[i] & 0xFF;
        if (w.pJoint_no[i] == 0 && kind != 1 && kind != 0x40 && (kind & 2)) {
            return true;
        }
    }
    return false;
}

// (DevJunior, 26.12.2026, video 131304: "a veces los ganados despues de ser derribados pierden sus animaciones", one fighting on
// level in the air) Until then only the holds and escapes noted their Ganado; one who lived through a finisher itself, or whom
// a grenade took out of it, was never looked at. Now every Ganado is, each frame: nobody has to be noted. True: he was turned.
bool straighten(cEm* em)
{
    cParts* root = em->Motion.pMot ? em->getPartsPtr(0) : 0;
    if (!root || (root->ang.x == 0.0f && root->ang.y == 0.0f && root->ang.z == 0.0f) || turnsRoot(em->Motion)) {
        return false;
    }
    Vec& a = root->ang;
    if (gRootedSaid++ < 12) {
        re4_log("finisher: Ganado id %#x goes on after it (r %d/%d): his root was left turned %.0f %.0f %.0f degrees, straight again",
                (unsigned) em->id, (int) em->r_no_0, (int) em->r_no_1, (double) (a.x * 57.29578f), (double) (a.y * 57.29578f),
                (double) (a.z * 57.29578f));
    }
    a.x = a.y = a.z = 0.0f;
    return true;
}

void headlessFrame();

void rootFrame(unsigned)
{
    headlessFrame();
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        if (m->id >= 0x10 && m->id <= 0x20 && m->id != 0x18 && (m->be_flag & 1) && m->pList) {
            straighten(m);
        }
    }
}

const unsigned kMaxBytes = 0x480000;  // the archive at most (38 finishers: 3.3 MB)
const int kMax = 48;                  // finishers at most
const int kCatchFrames = 8;           // frames in which Leon closes the catch's gap (EmCatchMotionMove)
const f32 kCatchRate = 0.35f;         // the part of what is left he closes in each of them
extern "C" void re4_release_breath(void* pl);  // runtime/breath.cpp
extern "C" void re4_impact(const Vec* at, void* victim);
extern "C" void re4_challenge_calm(void);  // runtime/challenge_foes.cpp
extern "C" void re4_breath_others(void* pl, void* victim);
const int kHokan = 4;                 // frames Leon's motion blends in

struct Finish {
    u8 kind;        // 0 a standing stunned enemy, 1 a kneeling one, 2 one lying face down, 3 face up, 4 an unaware
                    // one from behind (the stealth kill); 5 / 6 the knife escapes from a grab in front / from behind
                    // (re4_escape_start, never drawn by a prompt); 14 the stunned Ganado's own tool
                    // (port/tools/paired_moves.py), 15 the takedown out of the run
    u8 flags;       // 1 the knife out, 2 the gun fires on the shot frame
    u8 weapons[6];  // the game's weapon numbers (pG->weapon_no), 0-terminated; none: any
    void* leon;     // Leon's motion
    void* enemy;    // the enemy's motion
    void* seq;      // the enemy's sequence
    u16 leonEnd, enemyEnd, shot, kill, down, cancel;
    u16 take;       // kind 14: the frame the tool changes hands
    f32 x, z, ang, heading;
    f32 hipX, hipZ, line;  // on the floor: the enemy's hips on its first frame in its frame, the line to its neck
    char name[17];
};

std::atomic<int> gOn(-1);  // the app's switch; -1 none sent yet (the PC: RE4_FINISHERS, else on)
char gLoaded[1600];        // the archive read ("" none; a path that failed counts as read)
u8* gPlace;                // where it lies (the mods' place)
unsigned gPlaceSize;
Finish gFin[kMax];
int gCount;
int gActive = -1;          // the finisher the last prompt drew, until Leon's routine ends
const int kThrow = 16;     // drawn as a kind: RE6's throw alone (kind 0)
int gLastDrawn[kThrow + 1] = {-1, -1, -1, -1, -1};
unsigned long long gUsed[kThrow + 1];  // the finishers a kind has shown of late (drawCard)
const f32 kGroundReach = 1500.0f;  // Leon this near the hips of a Ganado on the floor for the prompt
const f32 kGroundCone = 1.2f;      // within about 70 degrees of where he faces
const char* const kKindName[kThrow + 1] = {"standing", "kneeling", "face-down", "face-up", "unaware", "front grab",
                                   "back hold", "grab's hold", "chainsaw block", "chainsaw push", "front grab's bad end",
                                   "hold from behind",
                                   "hold from the floor", "thrown off on the floor", "stunned, armed", "stunned (out of the run)", "stunned"};
// the grab's hold (kind 7, patch 0965): the Ganado holding Leon with the 2023 game's
cEm* gGrabEm;
void* gGrabLeon;
// (DevJunior, 22.12.2026, RE6's: "agarres de frente, por detrás con escape") the hold from behind (kind 11) and the front
// one's bad end (kind 10), patch 1002: the pair playing, the Ganado it left lying
int gGrabKind = 7;
cEm* gFloorFrom;  // patch 1003: the one on the floor whose hold starts now (floorGrab)
cEm* gFailEm;
void* gFailLeon;
void* gDeadLeon;   // patch 1030: Leon's half of that end, and the frame in which he lies flat
f32 gDeadFrame;
// the grab escapes (wish of DevJunior, 30.11.2026): the Ganado of the last one and whether he stays on his feet
cEm* gEscapeEm;
bool gEscapeStanding;
// the stealth kill (wish of DevJunior, 19.11.2026, his choice: from behind, on a Ganado who has not seen Leon): Leon
// within kStealthReach of him, more than kStealthBehind from where he faces, Leon facing him (kGroundCone); walking
// (at most kQuietStep a frame) behind him Leon is not heard (re4_stealth_unheard)
const f32 kStealthReach = 1700.0f;
const f32 kStealthBehind = 1.92f;  // 110 degrees
const f32 kQuietStep = 110.0f;     // mm a frame (the game's walk: about 40, the run: 130; and not his run routine)
const f32 kSightCone = 1.0471976f;  // em10FindCk's 60 degrees
const f32 kCrouchSeen = 6000.0f;   // mm within which a Ganado sees Leon crouching in front of him (the game: 15 m)
f32 gLeonStep;                     // Leon's step of the last frame (watch)
// the stealth kill's Ganado (Mods, 19.11.2026, DevJunior: "after a stealth kill the alarms go off"): the others
// notice him dying only by sight (re4_stealth_quiet), for kVictimFrames game frames
cEm* gVictim;
int gVictimFrames;
const int kVictimFrames = 600;
const f32 kNoticeFar = 10000.0f;  // em10SomebodyDamageNowCk's sight rule: 10 m, 60 degrees
Vec gLeonWas;
bool gLeonKnown;
// on the floor (device video 16.11.2026: "enemies with much life should not vanish so soon"): a Ganado with more life
// than kGroundKillHp is not killed: Leon's blow alone, kGroundDamage of his life, the Ganado stays down (his wake-up
// held until Leon is done) and gets up after
const s16 kGroundKillHp = 450;
const s16 kGroundDamage = 450;
cEm* gStab;  // the Ganado on the floor Leon's blow hurts without the pair (0 none)
bool gLive;                // Leon's routine runs: the knife out / the gun hidden to restore
void* gKick;               // the game's kick on a kneeling enemy (plFinishStart's way back)
bool gGround;              // the finisher was asked on the floor (re4_ground_prompt): no kick to fall back on
// the Ganado a finisher on the floor killed (DevJunior, 19.11.2026: "they stay lying in an odd pose and do not
// vanish"): once dead (Die_Cramp, R0 3 / R1 0) he dissolves (Die_Lost, R1 3) after kFloorFade frames, as the game's
// corpses do, whatever the room's rule (em10_R1_Die_Cramp keeps them in r100 and a few others)
cEm* gFloorBody;
int gFloorFrames;
u32 gFloorRoom;
const int kFloorFade = 150;
u32 gSeed = 0x9E3779B9u;
int gSaid;

u32 be32At(const u8* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

u16 be16At(const u8* p)
{
    return (u16) (p[0] << 8 | p[1]);
}

f32 beF32At(const u8* p)
{
    const u32 u = be32At(p);
    f32 v;
    memcpy(&v, &u, 4);
    return v;
}

void say(int bit, const char* what)
{
    if (!(gSaid & (1 << bit))) {
        gSaid |= 1 << bit;
        re4_log("finisher: %s", what);
    }
}

bool on()
{
    int v = gOn.load();
    if (v < 0) {
        const char* env = getenv("RE4_FINISHERS");
        v = env ? atoi(env) != 0 : 1;
    }
    return v != 0;
}

// The place given back (no pack holds finishers any more)
void release()
{
    if (gPlace) {
        re4_mod_em_release(gPlace);
        gPlace = 0;
        gPlaceSize = 0;
    }
}

// The pairs' places as finish.dat has them (gFin holds them tuned by melee/combat.cfg)
struct Place {
    f32 x, z, ang, heading;
};
Place gBase[kMax];
unsigned gTuned;  // the tuning's version gFin follows (0: none yet)

void loadArchive();

// The active mods' finishers, read anew when another pack holds them; their places as the pack's combat.cfg says
void load()
{
    loadArchive();
    unsigned version = 0;
    const re4combat::Tuning* tuning = re4_combat_tuning(&version);
    if (version == gTuned) {
        return;
    }
    gTuned = version;
    for (int i = 0; i < gCount; i++) {
        Finish& t = gFin[i];
        t.x = gBase[i].x, t.z = gBase[i].z, t.ang = gBase[i].ang, t.heading = gBase[i].heading;
        const re4combat::Pair* p = re4combat::pairOf(tuning, t.name);
        if (p) {
            re4combat::tunePair(p, &t.x, &t.z, &t.ang, &t.heading);
            re4_log("finisher: %s tuned: the enemy %.0f, %.0f mm in front (was %.0f, %.0f), turned %.0f degrees",
                    t.name, (double) t.x, (double) t.z, (double) gBase[i].x, (double) gBase[i].z,
                    (double) (p->turn * 57.29578f));
        }
    }
}

unsigned gMissed;  // the room the archive could not be read in (re4_mod_try), 0: it was

void loadArchive()
{
    const char* path = re4_mod_finish_path();
    if (strcmp(path, gLoaded) == 0 && (!gMissed || gMissed == re4_mod_try())) {
        return;
    }
    static int again;
    if (gMissed && *path && again++ < 5) {
        re4_log("mods: %s was not read before: tried again", path);
    }
    gMissed = *path ? re4_mod_try() : 0;  // until it is read whole
    snprintf(gLoaded, sizeof(gLoaded), "%s", path);
    gCount = 0;
    gActive = -1;
    if (!*path) {
        release();
        return;
    }
    FILE* f = re4_mod_fopen(path);
    long size = -1;
    if (f && fseek(f, 0, SEEK_END) == 0) {
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
    }
    if (!f || size < 0x40 || size > (long) kMaxBytes) {
        re4_log("finisher: %s: %s (at most %u bytes): no finishers", path, f ? "no archive of its size" : "unreadable",
                kMaxBytes);
        if (f) {
            fclose(f);
        }
        return;
    }
    if (!gPlace || gPlaceSize < (unsigned) size) {
        release();
        gPlace = (u8*) re4_mod_motions_place(4, (unsigned long) size, "the finishers' motions (melee/finish.dat)");
        gPlaceSize = gPlace ? (unsigned) size : 0;
    }
    if (!gPlace) {
        fclose(f);
        return;
    }
    u8* const base = gPlace;
    const bool whole = fread(base, 1, (size_t) size, f) == (size_t) size;
    fclose(f);
    if (whole) {
        gMissed = 0;
    }
    const u32 count = whole ? be32At(base) : 0;
    bool ok = count >= 2 && count <= 0x400 && 0x10 + count * 8 <= (u32) size && !be32At(base + 4);
    static u32 at[0x401];
    for (u32 i = 0; ok && i < count; i++) {
        at[i] = be32At(base + 0x10 + i * 4);
        ok = at[i] >= 0x10 + count * 8 && at[i] < (u32) size && !(at[i] & 3) && (i == 0 || at[i] >= at[i - 1]);
    }
    at[count] = (u32) size;
    const u8* fin = ok ? base + at[0] : 0;
    // "FIN1": 60 bytes a finisher; "FIN2" (16.11.2026, the finishers on the floor): 72, the body's place after them
    const bool fin2 = ok && at[1] - at[0] >= 8 && memcmp(fin, "FIN2", 4) == 0;
    const u32 rec = fin2 ? 72 : 60;
    const u32 n = ok && at[1] - at[0] >= 8 && (fin2 || memcmp(fin, "FIN1", 4) == 0) ? be32At(fin + 4) : 0;
    ok = ok && n >= 1 && n <= (u32) kMax && 8 + n * rec <= at[1] - at[0];
    // the table first: the conversion swaps the archive's head
    Finish table[kMax];
    for (u32 i = 0; ok && i < n; i++) {
        const u8* r = fin + 8 + i * rec;
        Finish& t = table[i];
        memset(&t, 0, sizeof(t));
        t.kind = r[0];
        t.flags = r[1];
        memcpy(t.weapons, r + 2, 6);
        const u16 li = be16At(r + 8), ei = be16At(r + 10), si = be16At(r + 12);
        if (li == 0 || ei == 0 || si == 0 || li >= count || ei >= count || si >= count ||
            t.kind > 15 || (t.kind > 1 && !fin2)) {
            ok = false;
            break;
        }
        t.leon = base + at[li];
        t.enemy = base + at[ei];
        t.seq = base + at[si];
        t.take = be16At(r + 14);
        t.leonEnd = be16At(r + 16);
        t.enemyEnd = be16At(r + 18);
        t.shot = be16At(r + 20);
        t.kill = be16At(r + 22);
        t.down = be16At(r + 24);
        t.cancel = be16At(r + 26);
        t.x = beF32At(r + 28);
        t.z = beF32At(r + 32);
        t.ang = beF32At(r + 36);
        t.heading = beF32At(r + 40);
        memcpy(t.name, r + 44, 16);
        t.name[16] = 0;
        if (fin2) {
            t.hipX = beF32At(r + 60);
            t.hipZ = beF32At(r + 64);
            t.line = beF32At(r + 68);
        }
        // a motion's head: its last frame (big-endian here) and its joints. A motion cut in the Studio before it
        // wrote the table too (device report 03.12.2026): the ends taken in to the motions' own, the frames after
        // them to the ends, the enemy's sequence (a key a frame) no longer than it holds
        const u16 leonLast = be16At(base + at[li]), enemyLast = be16At(base + at[ei]), keys = be16At(base + at[si]);
        if (leonLast < t.leonEnd || enemyLast < t.enemyEnd || keys < t.enemyEnd + 1u) {
            re4_log("finisher: %s: %.16s's motions (%u / %u frames, %u keys) shorter than its table (%u / %u): taken "
                    "in", path, t.name, (unsigned) leonLast, (unsigned) enemyLast, (unsigned) keys,
                    (unsigned) t.leonEnd, (unsigned) t.enemyEnd);
            if (t.leonEnd > leonLast) t.leonEnd = leonLast;
            if (t.enemyEnd > enemyLast) t.enemyEnd = enemyLast;
            if (keys >= 2 && t.enemyEnd + 1u > keys) t.enemyEnd = (u16) (keys - 1);
            if (t.cancel > t.leonEnd) t.cancel = t.leonEnd;
            if (t.kill > t.enemyEnd) t.kill = t.enemyEnd;
            if (t.shot > t.enemyEnd) t.shot = t.enemyEnd;
            if (t.down > t.enemyEnd) t.down = t.enemyEnd;
        }
        ok = base[at[li] + 2] && base[at[ei] + 2] && keys >= t.enemyEnd + 1u && t.leonEnd >= 2 && t.enemyEnd >= 2 &&
             t.kill <= t.enemyEnd && t.cancel <= t.leonEnd && t.x == t.x && t.z == t.z && fabsf(t.x) < 5000.0f &&
             fabsf(t.z) < 5000.0f;
    }
    if (!ok) {
        re4_log("finisher: %s is no finishers' archive (%ld bytes, %u entries): none", path, size, (unsigned) count);
        return;
    }
    DvdHeader h;
    memset(&h, 0, sizeof(h));
    h.type = TRANS_MRAM;
    h.size = (u32) size;
    h.dest = (u32) (unsigned long) base;
    re4_formats_part_loaded("mods/finish.drs", 0, 0, &h, (unsigned) (unsigned long) base);
    memcpy(gFin, table, sizeof(Finish) * n);
    gCount = (int) n;
    for (int i = 0; i < gCount; i++) {
        gBase[i].x = gFin[i].x, gBase[i].z = gFin[i].z, gBase[i].ang = gFin[i].ang, gBase[i].heading = gFin[i].heading;
    }
    gTuned = 0;
    for (int i = 0; i < gCount; i++) {
        re4_log("finisher: %s: %s on a %s enemy, %u / %u frames (kill %u%s), the enemy %.0f, %.0f mm in front", path,
                gFin[i].name, kKindName[gFin[i].kind], (unsigned) gFin[i].leonEnd,
                (unsigned) gFin[i].enemyEnd, (unsigned) gFin[i].kill, gFin[i].flags & 2 ? ", a shot" : "",
                (double) gFin[i].x, (double) gFin[i].z);
    }
    re4_log("finisher: %s read to %p: %d finishers", path, (void*) base, gCount);
}

bool leon()
{
    return pG && re4_plays_as_leon() && pPL && pPL->Body;
}

// (DevJunior, 04.12.2026: "las ejecuciones son solo para cuando ya tengan poca vida pero parece usarlas en todos los
// ganados") the finishers on a stunned, kneeling or fallen Ganado only once he is worn down to kLowShare of his life;
// before that his prompt is the kicks' mix as ever (the game's, the mod's)
const s32 kLowShare = 35;  // percent of his life left

bool worn(const cEm* em)
{
    return em && em->hp > 0 && em->hp_max > 0 && (s32) em->hp * 100 <= (s32) em->hp_max * kLowShare;
}

// The weapons a gun finisher plays with, by family (DevJunior, 04.12.2026: "solo sale una ejecución de Resident Evil
// Requiem, no de todas"; with a handgun only c2 fitted): the handguns and the magnums share theirs (one gun in the
// hands: c2, c5b), the shotguns, machine guns and rifles theirs (a long gun: c3c, c4b2)
int family(int weapon)
{
    switch (weapon) {
    case 1: case 2: case 3: case 4: case 5: case 6: case 0x0F: case 0x11:  // 0x0F the Handcannon (DevJunior, 06.12.2026)
        return 1;
    case 7: case 8: case 9: case 0x0A: case 0x0B: case 0x0E: case 0x21:
        return 2;
    default:
        return 0;
    }
}

bool weaponFits(const Finish& t)
{
    if (!t.weapons[0]) {
        return true;
    }
    const int mine = family(pG->weapon_no);
    for (int i = 0; i < 6 && t.weapons[i]; i++) {
        if (t.weapons[i] == pG->weapon_no || (mine && family(t.weapons[i]) == mine)) {
            return true;
        }
    }
    return false;
}

// The finishers of `kind` that fit now (Leon's weapon, a round in its magazine for a shot)
// c2, the RE9 counter (Leon steps aside of the swing, the gun to the head, the shot): the finisher of the bullet time
// after a perfect dodge (runtime/melee.cpp re4_melee_neck), never on a kneeling enemy
bool counterPair(const Finish& t)
{
    return t.name[0] == 'c' && t.name[1] == '2' && (t.name[2] == 0 || t.name[2] == '-');
}

// (DevJunior, 04.12.2026, 22:50: "la animación que hace de ejecución con el pistolazo debería ser para queden incados o
// incapacitados por su rodilla") the gun finishers of a standing enemy (c3c, c4b2, c5b: a shot) are drawn for a
// kneeling one instead (the enemy's motion blends in over 5 frames from his kneeling pose); a standing one gets c2 alone
// (DevJunior, 22.12.2026: "remates: 2 (lanzamiento y en el suelo), contraataque y remate con cuchillo (y también usar
// estos como remates en el repertorio)") RE6's two on a standing one (port/tools/re6_moves_pack.py): the throw and the
// knife's counter on any stunned Ganado worn down, the counter also in the bullet time
bool gDodged = true;

bool re6Pair(const Finish& t, const char* name)
{
    return strncmp(t.name, name, strlen(name)) == 0;
}

// (DevJunior, 22.12.2026) a stunned Ganado struck down with his own tool (14), taken down out of the run (15): these pairs
// begin on a standing one, as kind 0
bool standing(const Finish& t)
{
    return t.kind == 0 || t.kind >= 14;
}

cEm* gFor;  // the Ganado the next one is drawn for (0 unknown)

// The tool in his right hand that Leon can take: 1 the pitchfork, 2 the axe, 3 the sickle, 0xA a rod; not the torch (7, it burns), the flail (its
// cloth hangs on him), the saw, the crossbow, the dynamite
bool armedWithTool(cEm* em)
{
    if (!em || em->id < 0x10 || em->id > 0x20) {
        return false;
    }
    const FREE_EM10* w = EM10_WK(em);
    return w->pWeapon && (w->Wep_type == 1 || w->Wep_type == 2 || w->Wep_type == 3 || w->Wep_type == 0xA);
}

bool fitsKind(const Finish& t, int kind)
{
    if (kind == kThrow) {
        return t.kind == 0 && re6Pair(t, "r6-throw");
    }
    if (t.kind == 14 && (kind == 14 || (kind == 0 && !gDodged))) {
        // (the pitchfork, 1.7 m long, only from above)
        // (23.12.2026: a left-handed one's out of his left hand, "tool-hl" / "tool-vl")
        const size_t n = strlen(t.name);
        const bool left = n > 1 && t.name[n - 1] == 'l';
        return armedWithTool(gFor) && left == ((gFor->flag & 0x01000000) != 0) &&
               (EM10_WK(gFor)->Wep_type != 1 || re6Pair(t, "tool-v"));
    }
    if (t.kind == 0 && kind == 0) {
        // a standing Ganado: the RE9 counter alone in the bullet time, RE6's as above
        return re6Pair(t, "r6-counter") || (gDodged ? counterPair(t) : re6Pair(t, "r6-throw"));
    }
    if (t.kind == kind) {
        return true;
    }
    return kind == 1 && t.kind == 0 && (t.flags & 2) && !counterPair(t);
}

int candidates(int kind, int* out)
{
    int n = 0;
    if (!on() || !leon()) {
        return 0;
    }
    load();
    for (int i = 0; i < gCount; i++) {
        const Finish& t = gFin[i];
        if (!fitsKind(t, kind) || !weaponFits(t)) {
            continue;
        }
        if ((t.flags & 2) && !(pPL->Wep && WEP_OBJ(pPL) && WEP_OBJ(pPL)->bulletNum())) {
            continue;
        }
        out[n++] = i;
    }
    return n;
}

void bloodAt(cEm* em, Vec* from)
{
    if (!em) {
        return;
    }
    Vec pos = em->getPartsPtr(4)->world;
    Vec dir;
    PSVECSubtract(&pos, from, &dir);
    const f32 len = sqrtf(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (len > 1.0f) {
        dir.x /= len, dir.y /= len, dir.z /= len;
    }
    EstSet(0, -1, &pos, &dir, EFF_CORE, 1, 0, ESP_CORE_KIND_NONE, 0, 0);
    for (int i = 0; i < 2; i++) {
        Vec p = {pos.x + fRand1_1() * 150.0f, pos.y + fRand1_1() * 150.0f, pos.z + fRand1_1() * 150.0f};
        EstSet(0, -1, &p, &dir, EFF_CORE, 2, 0, ESP_CORE_KIND_NONE, 0, 0);
    }
}

// (DevJunior, 22.12.2026: "algunas melee animaciones o remates sigilosos salen lentas") the finishers' pace: the clips play in
// the time kLong gives their kind, at most kPaceMost of their own pace, both halves alike, Leon's and the Ganado's. A key
// of the Ganado's sequence (his fall, his cry) is never stepped over: the frame before it is shortened to land on it
const f32 kPaceMost = 1.55f, kPaceLeast = 1.12f;
cEm* gPaceEm;       // whose pace is ours now
f32 gPaceWas = 1.0f;

f32 paceOf(const Finish& t)
{
    // (DevJunior, 25.12.2026: "una patada de los remates pues va lento") RE6's short one from behind (r6-back, 63 frames)
    // was measured against the remake's long stealth kills
    const f32 want = t.kind == 4 ? (t.leonEnd < 100 ? 44.0f : 95.0f) : t.kind == 2 || t.kind == 3 ? 62.0f : t.kind == 14 ? 78.0f : t.kind >= 5 ? 75.0f : 70.0f;
    const f32 p = (f32) t.leonEnd / want;
    return p < kPaceLeast ? kPaceLeast : p > kPaceMost ? kPaceMost : p;
}

f32 landOnKeys(const MOTION_INFO& m, f32 pace)
{
    if (!m.pSeq_top || pace <= 1.0f) {
        return pace;
    }
    const int from = (int) m.Seq_frame, to = (int) (m.Seq_frame + pace);
    for (int k = from + 1; k < to && k < (int) m.Seq_frame_num; k++) {
        if (m.pSeq_top[k].Free != m.pSeq_top[from].Free || m.pSeq_top[k].Se) {
            return (f32) k - m.Seq_frame;
        }
    }
    return pace;
}

void paceEnds()
{
    if (gPaceEm) {
        gPaceEm->Motion.Seq_speed = gPaceWas;
        gPaceEm = 0;
    }
}

void pace(cPlayer* pl, const Finish& t)
{
    const f32 p = paceOf(t);
    pl->Motion.Seq_speed = p;
    cEm* em = pl->pEmCatch;
    if (!em || (const void*) em->Motion.pMot != (const void*) t.enemy) {
        paceEnds();
        return;
    }
    if (gPaceEm != em) {
        paceEnds();
        gPaceEm = em;
        gPaceWas = em->Motion.Seq_speed;
    }
    em->Motion.Seq_speed = landOnKeys(em->Motion, p);
}

// The tool torn out of his hand (kind 14): the Ganado's weapon object handed to Leon's right hand on the pair's frame, where
// it lay in the Ganado's; its place and its turn ease over from where it was in kToolEase frames; dropped as the pair ends
struct Tool {
    cEmWep* wep;
    u32 room;
    int frames;
    Mtx from;       // where it was, in Leon's hand
    Vec pos, ang;   // where it lies in a hand
};
Tool gTool;
const int kToolEase = 5;
const int kToolMost = 180;  // frames he may hold it

bool toolThere()
{
    return gTool.wep && pG && pG->room_id == gTool.room && gTool.wep->isAlive() && EMWEP_WK(gTool.wep)->pEm_oya == pPL;
}

void evenColumns(Mtx m)
{
    for (int c = 0; c < 3; c++) {
        for (int b = 0; b < c; b++) {
            const f32 d = m[0][c] * m[0][b] + m[1][c] * m[1][b] + m[2][c] * m[2][b];
            m[0][c] -= d * m[0][b], m[1][c] -= d * m[1][b], m[2][c] -= d * m[2][b];
        }
        const f32 n = sqrtf(m[0][c] * m[0][c] + m[1][c] * m[1][c] + m[2][c] * m[2][c]);
        if (n > 1e-4f) {
            m[0][c] /= n, m[1][c] /= n, m[2][c] /= n;
        }
    }
}

void dropTool()
{
    if (toolThere()) {
        Vec speed = {0.0f, 20.0f, 0.0f};
        gTool.wep->setFall(0, &speed, 20.0f);
        re4_log("finisher: the tool dropped after %d frames", gTool.frames);
    }
    gTool.wep = 0;
}

void takeTool(cPlayer* pl, cEm* em)
{
    if (!armedWithTool(em)) {
        return;
    }
    FREE_EM10* w = EM10_WK(em);
    cEmWep* wep = (cEmWep*) w->pWeapon;
    Mtx hand, back;
    PSMTXCopy(pl->getPartsPtr(10)->mat, hand);
    evenColumns(hand);
    PSMTXInverse(hand, back);
    PSMTXConcat(back, wep->mat, gTool.from);
    evenColumns(gTool.from);
    gTool.wep = wep;
    gTool.room = pG->room_id;
    gTool.frames = 0;
    gTool.pos = wep->pos;
    gTool.ang = wep->ang;
    if (em->flag & 0x01000000) {  // out of a left hand: as em10WeaponSet turns it over, back
        gTool.pos.x = -gTool.pos.x;
        if (w->Wep_type == 1) {
            gTool.ang.y = -gTool.ang.y, gTool.ang.z = -gTool.ang.z;
        } else {
            gTool.ang.z = 3.1415927f - gTool.ang.z;
        }
    }
    re4_log("finisher: Leon takes the Ganado's tool (kind %d)", (int) w->Wep_type);
    w->pWeapon = 0;
    w->Wep_type = 0;
    wep->setParent(pl, 10, 0);
}

void easeTool()
{
    if (!gTool.wep) {
        return;
    }
    if (!toolThere()) {
        gTool.wep = 0;
        return;
    }
    if (++gTool.frames > kToolMost) {
        dropTool();
        return;
    }
    const f32 t = gTool.frames >= kToolEase ? 1.0f : (f32) gTool.frames / (f32) kToolEase;
    if (t >= 1.0f) {
        gTool.wep->pos = gTool.pos;
        gTool.wep->ang = gTool.ang;
        return;
    }
    Mtx m;
    RotMatrix(m, &gTool.ang);
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            m[r][c] = gTool.from[r][c] + (m[r][c] - gTool.from[r][c]) * t;
        }
    }
    evenColumns(m);
    const f32 s = m[2][0] > 1.0f ? 1.0f : m[2][0] < -1.0f ? -1.0f : m[2][0];
    gTool.wep->ang.x = atan2f(m[2][1], m[2][2]);
    gTool.wep->ang.y = -asinf(s);
    gTool.wep->ang.z = atan2f(m[1][0], m[0][0]);
    gTool.wep->pos.x = gTool.from[0][3] + (gTool.pos.x - gTool.from[0][3]) * t;
    gTool.wep->pos.y = gTool.from[1][3] + (gTool.pos.y - gTool.from[1][3]) * t;
    gTool.wep->pos.z = gTool.from[2][3] + (gTool.pos.z - gTool.from[2][3]) * t;
}

void restore(cPlayer* pl)
{
    dropTool();
    if (gLive) {
        pl->Motion.Seq_speed = 1.0f;
    }
    if (gLive) {
        gLive = false;
        if (gActive >= 0 && (gFin[gActive].flags & 1)) {
            pl->Body->setKnife(false);
        }
        pl->Wep->setTrans(1, 0);
    }
    gActive = -1;
}

int impactFrame(const Finish& t);
cEm* gPairEm;  // the one the pair is played with (Leon's own pointer to him may go with his life)

void finish(cPlayer* pl)
{
    gStab = 0;
    if (gLive && gActive >= 0 && (gFin[gActive].kind == 5 || gFin[gActive].kind == 6 || gFin[gActive].kind == 13)) {
        re4_challenge_calm();
    }
    if (gLive && gActive >= 0 && (gFin[gActive].kind == 5 || gFin[gActive].kind == 6 || gFin[gActive].kind == 13 ||
                                  impactFrame(gFin[gActive]))) {
        re4_release_breath(pl);
    }
    restore(pl);
    EndPlDamage();
    pl->dmg.set(0, 0xF);
}

// Leon's routine (set by re4_finish_catch through EmCatchPLSet): r_no_2 0 start, 1 the pair plays
// (DevJunior, 09.12.2026: "que las patadas vuelvan a alejar a los enemigos colindantes") the game's kick on a stunned
// Ganado knocks back the others round Leon (its 0x14 hurt); the finisher that takes the kick's place did not: as it
// starts, the others within kPushRound get the kick's hurt (dmg.set, as PlWepHitCheck3 gives it), not the one it is
// for, not Ashley or Luis, not one hurt already this frame
const f32 kPushRound = 2000.0f;  // mm round Leon

void pushOthers(cPlayer* pl, cEm* victim)
{
    unsigned pushed = 0;
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        if (m == victim || m->id < 0x10 || m->id >= 0x40 || m->hp <= 0 || !(m->be_flag & 1) || (m->dmg.m_Flag & 1)) {
            continue;
        }
        const f32 dx = m->pos.x - pl->pos.x, dy = m->pos.y - pl->pos.y, dz = m->pos.z - pl->pos.z;
        const f32 d2 = dx * dx + dz * dz;
        if (d2 > kPushRound * kPushRound || fabsf(dy) > 1200.0f) {
            continue;
        }
        m->dmg.set(0, 10, 0x14, &pl->pos, d2, &m->hitInfo);
        pushed++;
    }
    if (pushed) {
        re4_log("finisher: the kick's sweep knocks back %u round Leon", pushed);
    }
}

// The frame of a finisher or an escape on which the enemy hits the floor or is thrown off (seen in the pairs' motions: frames
// after the kill), 0 none: RE6's throws (0, 15), the neck throw from behind (4), the escapes in front (5), from behind (6) and from
// the floor (13). Those with the knife or the gun have none
int impactFrame(const Finish& t)
{
    if ((t.flags & 3) && t.kind != 5 && t.kind != 6) {
        return 0;
    }
    switch (t.kind) {
    case 0: case 15: return (int) t.kill + 10;
    case 4: return (int) t.kill + 4;
    case 5: return (int) t.kill + 8;
    case 6: return (int) t.kill + 3;
    case 13: return (int) t.kill + 2;
    default: return 0;
    }
}

// The joint of a head that is gone without a stump (every frame: a motion's start sets a joint's scale to 1)
void headlessFrame();

// (DevJunior, 01.01.2027: "cuando Leon dispare la cabeza del ganado explote") the one whose head the finisher's shot hits: all
// the pairs with a shot aim at it (seen in their motions: c2 and c3c at a kneeling one's, c3c, c4b2 and c5b in the face)
cEm* gHeadShot;
cEm* gBursts;     // patch 1068: whose head goes now, whatever the game says of his kind
cEm* gHeadless;   // one without a stump of his own: his head's joint is drawn in to nothing
u32 gHeadlessId;

void headlessFrame()
{
    gBursts = 0;  // (only within the call that takes the head)
    cEm* em = gHeadless;
    if (!em) {
        return;
    }
    if (em->guid != gHeadlessId || !(em->be_flag & 1) || em->hp > 0 || !em->pList || em->nParts <= 4) {
        gHeadless = 0;
        return;
    }
    Vec& z = em->getPartsPtr(4)->scale;
    z.x = z.y = z.z = 0.01f;
}

void plFinish(cPlayer* pl)
{
    cEm* em = pl->pEmCatch;
    re4_breath_others(pl, em);
    pl->dmg.set(0, 0x1E);
    StaFlagOn(pG, STA_PL_EM_ACTION);
    if (gActive < 0) {  // cut off from its archive (another pack): ends at once
        finish(pl);
        return;
    }
    const Finish& t = gFin[gActive];
    switch (pl->r_no_2) {
    case 0:
        MotionSetCore(pl, &pl->Motion, t.leon, 0, kHokan, 1, 0);
        if (t.kind < 5 || standing(t)) {  // a grab escape: no critical hit of Leon's
            GameAddPoint(LVADD_CRITICALHIT);
        }
        if (t.flags & 1) {
            pl->Wep->setTrans(0, 0);
            pl->Body->setKnife(true);
        } else if (t.kind >= 14) {
            pl->Wep->setTrans(0, 0);  // both hands free
        }
        gLive = true;
        if ((t.kind < 5 || standing(t)) && !impactFrame(t)) {  // (a slam's are knocked back as it lands)
            pushOthers(pl, em);
        }
        gPairEm = em;
        pl->m_Work0 = kCatchFrames;
        gHeadShot = 0;
        pl->m_Work1 = 0;  // bit 0 the shot, bit 1 the kill, bit 2 the tool, bit 3 the impact
        pl->r_no_2 = 1;
        re4_log("finisher: %s plays (%u frames)", t.name, (unsigned) t.leonEnd);
    case 1: {
        int end;
        if (pl->m_Work0) {
            pl->m_Work0--;
            if (t.kind >= 5 && !standing(t) && pl->pEmCatch) {
                // a grab escape (DevJunior, 1.12.2026, pictures 121031..121033: "why are they so far apart?"): the
                // Ganado's escape routine moves him by MotionMove, which never sets Catch_at_adj again, and
                // EmCatchMotionMove adds the catcher's whole way since the catch (pos - Catch_at_adj) to Leon every
                // frame: Leon was dragged along the Ganado's way 8 times over. Each follows his own motion now.
                pl->pEmCatch->Catch_at_adj = pl->pEmCatch->pos;
            }
            end = EmCatchMotionMove(pl, kCatchRate, kCatchRate);
        } else {
            end = MotionMove(pl, 0);
        }
        pace(pl, t);  // for the next frame
        const int frame = (int) pl->Motion.Seq_frame;
        if (t.kind == 14 && !(pl->m_Work1 & 4) && frame >= t.take) {
            pl->m_Work1 |= 4;
            takeTool(pl, em);
        }
        if (t.kind >= 5 && pl->pEmCatch && (frame == 0 || frame == (int) t.kill || frame == (int) t.leonEnd - 1) &&
            !(pl->m_Work1 & (frame == 0 ? 0x100 : frame == (int) t.kill ? 0x200 : 0x400))) {
            pl->m_Work1 |= frame == 0 ? 0x100 : frame == (int) t.kill ? 0x200 : 0x400;
            const f32 dx = pl->pEmCatch->pos.x - pl->pos.x, dz = pl->pEmCatch->pos.z - pl->pos.z;
            re4_log("finisher: %s frame %d: Leon and the Ganado %.0f mm apart", t.name, frame,
                    (double) sqrtf(dx * dx + dz * dz));
        }
        re4_finish_cam_frame(t.name, pl->Motion.Seq_frame);  // runtime/finisher_cam.cpp: the pair's camera, if any
        if ((t.flags & 2) && !(pl->m_Work1 & 1) && frame >= t.shot) {
            pl->m_Work1 |= 1;
            if (pl->Wep && WEP_OBJ(pl) && WEP_OBJ(pl)->bulletNum()) {
                cObjWep* obj = WEP_OBJ(pl);
                obj->trigger();
                obj->r_no_0 = 2;
                obj->r_no_1 = 0;
                pl->m_Work4 = 1;
                pl->m_Work5 = 1;
                gHeadShot = em;
            }
            Vec hand = pl->getPartsPtr(10)->world;
            bloodAt(em, &hand);
        }
        if (!(pl->m_Work1 & 8) && impactFrame(t) && frame >= impactFrame(t)) {
            pl->m_Work1 |= 8;
            const bool slam = (t.kind < 5 || standing(t)) && gPairEm && gPairEm->isAlive() && gPairEm->getPartsPtr(0);
            Vec at = slam ? gPairEm->getPartsPtr(0)->world : pl->pos;  // where he lands; thrown off: round Leon
            at.y = pl->pos.y;
            re4_impact(&at, gPairEm);
        }
        if (!(pl->m_Work1 & 2) && frame >= t.kill) {
            pl->m_Work1 |= 2;
            if (gStab && gStab == em && em) {
                const s16 before = em->hp;
                em->hp = em->hp > kGroundDamage ? (s16) (em->hp - kGroundDamage) : 1;
                re4_log("finisher: on the floor: the blow takes %d of %d life (the Ganado lives on)",
                        (int) (before - em->hp), (int) before);
            }
            if (!(gStab && gStab == em) && em) {
                re4_achv_mod(t.kind == 4 ? 5 : 4, em);
            }
            if (!(t.flags & 2) && t.kind != 13 && t.kind != 15) {  // (13, 15: no blade)
                Vec hand = pl->getPartsPtr(10)->world;
                bloodAt(em, &hand);
                SndCall(1, re4_blow_sound(), &pl->pos, 0, 0, pPL);
            }
        }
        if (end || frame >= t.leonEnd) {
            finish(pl);
            break;
        }
        if (frame >= t.cancel && (joyKamae() || (Key.on & 0x10F))) {
            finish(pl);
            break;
        }
        break;
    }
    }
    pl->Catch_at_adj = pl->pos;
}

// Leon's routine of the kneeling enemy's prompt (em10KneeDownAction): the enemy goes into its finisher (Dm_NeckBreak),
// whose catch gives Leon plFinish; a Ganado with a parasite or a core gets the game's kick
void plFinishStart(cPlayer* pl)
{
    cEm* em = pl->pEmCatch;
    if (gActive < 0 || !em) {
        restore(pl);
        if (!gKick || gGround) {  // on the floor: no kick to fall back on
            finish(pl);
            return;
        }
        Pl_func_tbl[4] = (void (*)(cPlayer*)) gKick;
        Pl_func_tbl[4](pl);
        return;
    }
    FREE_EM10* w = EM10_WK(em);
    if (pl->r_no_2 == 0) {
        if ((w->pCore || w->pParasite || (w->Be_flg & 0x80)) && (gGround || !gKick)) {
            gActive = -1;
            finish(pl);
            return;
        }
        if (w->pCore || w->pParasite || (w->Be_flg & 0x80)) {
            say(3, "a Ganado with a parasite or a core: the game's kick (HUNK's rule)");
            gActive = -1;
            Pl_func_tbl[4] = (void (*)(cPlayer*)) gKick;
            Pl_func_tbl[4](pl);
            return;
        }
        em->setRno(2, 0x15, 0, 0);
        em->dmg.set(0, 0x1E);
        pl->r_no_2 = 1;
        pl->m_Work0 = 10;
    }
    MotionMove(pl, 0);
    if (pl->m_Work0 && --pl->m_Work0 == 0) {  // the enemy never took it (another routine held it)
        if (!gKick || gGround) {  // on the floor: no kick to fall back on
            re4_log("finisher: the enemy on the floor did not take the finisher");
            gActive = -1;
            finish(pl);
            return;
        }
        re4_log("finisher: the kneeling enemy did not take the finisher: the game's kick");
        gActive = -1;
        Pl_func_tbl[4] = (void (*)(cPlayer*)) gKick;
        pl->r_no_2 = 0;
        pl->r_no_3 = 1;  // the kick on a kneeling enemy (em10KneeDownAction)
    }
}

// A grab or a hit that cut the finisher short: the knife away and the gun back
void watch(unsigned)
{
    easeTool();
    // his half over, or another motion took him: his own pace again
    if (gPaceEm && (!gLive || !(gPaceEm->be_flag & 1) || !pPL || pPL->pEmCatch != gPaceEm || gActive < 0 ||
                    (const void*) gPaceEm->Motion.pMot != (const void*) gFin[gActive].enemy)) {
        paceEnds();
    }
    if (pPL && pG && re4_plays_as_leon()) {
        const f32 dx = pPL->pos.x - gLeonWas.x, dz = pPL->pos.z - gLeonWas.z;
        gLeonStep = gLeonKnown ? sqrtf(dx * dx + dz * dz) : 0.0f;
        gLeonWas = pPL->pos;
        gLeonKnown = true;
        if (gVictimFrames > 0 && --gVictimFrames == 0) {
            gVictim = 0;
        }
    } else {
        gLeonKnown = false;
    }
    if (gFloorBody) {
        cEm* em = gFloorBody;
        if (!pG || pG->room_id != gFloorRoom || !em->isAlive() || em->id < 0x10 || em->id > 0x20) {
            gFloorBody = 0;
        } else if (em->r_no_0 == 3 && em->r_no_1 == 0) {
            if (++gFloorFrames >= kFloorFade) {
                em->setRno(3, 3, 0, 0);
                re4_log("finisher: the Ganado killed on the floor (id %#x) dissolves", (unsigned) em->id);
                gFloorBody = 0;
            }
        } else if (em->r_no_0 == 3) {
            gFloorBody = 0;  // the game's own death went on (dissolving, burning)
        }
    }
    if (gLive && pPL &&
        (pPL->r_no_0 != 4 || (Pl_func_tbl[4] != plFinish && Pl_func_tbl[4] != plFinishStart))) {
        re4_log("finisher: cut short (routine %d): knife away, gun shown", (int) pPL->r_no_0);
        restore(pPL);
    }
}

void hook()
{
    static bool hooked = false;
    if (!hooked) {
        hooked = true;
        re4_add_play_hook(watch);
        re4_add_play_hook(rootFrame);
    }
}

}  // namespace

extern "C" {

// mod_preload.cpp: read now if it is not yet; 1 there, 0 no pack has one, -1 it could not be read (tried again)
int re4_finish_preload(void)
{
    load();
    return gMissed ? -1 : gCount > 0;
}

// 1 while Leon plays his half of a finisher or an escape (breath.cpp)
int re4_finish_live(void)
{
    return pPL && pPL->r_no_0 == 1 && gLive ? 1 : 0;
}

// Patch 1014 (em10.cpp, each Ganado's frame while another holds Leon from behind): 1 with a mod's finishers and grabs on
int re4_hold_calm(void)
{
    return on() && gCount > 0 && leon() ? 1 : 0;
}

// Patch 0964 (em10.cpp, the moment Leon breaks a Ganado's hold: NeckHang's escape, R2 4; Backhold's, R2 2): the 2023
// game's knife escape (finish.dat kind 5 in front, 6 from behind) in place of the game's: the Ganado's motion and
// sequence (its stab frame: the game's Free 1, the hit's sounds, a head lost when he dies of it), Leon put where the
// pair has him (EmCatchPLSet type 1: he closes the gap, the Ganado turns at once) and plFinish playing his side with
// the knife out. 1: done (the caller skips its own motion), 0: the game's escape (no escape in the pack, the switch
// off, not Leon, no such Ganado).
int re4_escape_start(void* emv, int back)
{
    cEm* em = (cEm*) emv;
    load();
    hook();
    if (!on() || !leon() || !em || gLive) {
        return 0;
    }
    // (the escape's Leon half takes the pace on its first frame)
    const int kind = back ? 6 : gGrabEm == em && gGrabKind == 12 ? 13 : 5;  // (13: from the floor, patch 1003)
    int pick = -1;
    for (int i = 0; i < gCount && pick < 0; i++) {
        if (gFin[i].kind == kind) {
            pick = i;
        }
    }
    if (pick < 0) {
        return 0;
    }
    const Finish& t = gFin[pick];
    gActive = pick;
    gGround = false;
    gStab = 0;
    MotionSetCore(em, &em->Motion, t.enemy, t.seq, 5, 1, 0);
    EmCatchPLSet(em, t.ang, 1, t.x, 0.0f, t.z, plFinish);
    // the Ganado faces as in the pair at once (his escape's routine moves him by his motion alone, not by the catch)
    em->ang.y = LIMIT_ANGLE(em->ang.y + em->Catch_dir + t.heading - PI + t.ang);
    em->Catch_dir = 0.0f;
    gEscapeEm = em;
    gEscapeStanding = t.down > t.enemyEnd;
    re4_log("finisher: %s: Leon frees himself with the knife (%s, the Ganado %s)", t.name, kKindName[kind],
            gEscapeStanding ? "stays on his feet" : "thrown down");
    return 1;
}

// Patch 0965 (em10.cpp em10_R1_NeckHang R2 0, the front strangle's start, after the game set the Ganado's motion and
// Leon's place): the 2023 game's hold (finish.dat kind 7) in its place: the Ganado's motion, and where the pair has
// Leon (*ang, *x, *z for the caller's EmCatchPLSet type 2: both close the gap, as the game's); his own motion comes
// through re4_grab_leon. 0: the game's (none in the pack, the switch off, not Leon).
static int grabHold(void* emv, int kind, float* ang, float* x, float* z)
{
    cEm* em = (cEm*) emv;
    load();
    hook();
    gGrabEm = 0;
    if (!on() || !leon() || !em || gLive) {
        return 0;
    }
    int pick = -1;
    for (int i = 0; i < gCount && pick < 0; i++) {
        if (gFin[i].kind == kind) {
            pick = i;
        }
    }
    if (pick < 0) {
        return 0;
    }
    gGrabKind = kind;
    gFailEm = 0;
    const Finish& t = gFin[pick];
    MotionSetCore(em, &em->Motion, t.enemy, 0, 5, 1, 0);
    *ang = t.ang;
    *x = t.x;
    *z = t.z;
    gGrabEm = em;
    gGrabLeon = t.leon;
    static bool said;
    if (!said) {
        said = true;
        re4_log("finisher: %s: the Ganado grabs Leon as in the remake (%d frames)", t.name, (int) t.enemyEnd);
    }
    return 1;
}

int re4_grab_hold(void* emv, float* ang, float* x, float* z)
{
    if (emv && emv == gFloorFrom) {  // out of the floor (floorGrab)
        gFloorFrom = 0;
        return grabHold(emv, 12, ang, x, z);
    }
    return grabHold(emv, 7, ang, x, z);
}

// Patch 0965 (plem10_NeckHang R2 0): Leon's side of the hold re4_grab_hold started, else the game's `mot`
void* re4_grab_leon(void* plv, void* mot)
{
    cPlayer* pl = (cPlayer*) plv;
    if (pl && pl == pPL && gGrabEm && pl->pEmCatch == gGrabEm && gGrabLeon) {
        return gGrabLeon;
    }
    return mot;
}

// Patch 0965 (after re4_grab_hold's EmCatchPLSet): the Ganado turned as the pair has him
void re4_grab_turn(void* emv)
{
    cEm* em = (cEm*) emv;
    for (int i = 0; em && em == gGrabEm && i < gCount; i++) {
        if (gFin[i].kind == gGrabKind) {
            em->Catch_dir = LIMIT_ANGLE(em->Catch_dir + gFin[i].heading - PI + gFin[i].ang);
            return;
        }
    }
}

// Patch 1002 (em10_R1_Backhold R2 0, after the game put Leon): the pack's hold from behind (kind 11) in place of the
// game's, Leon's half through re4_grab_leon; `leon` the game's routine of his (plem10_Backhold)
void re4_grab_back(void* emv, void (*leonRoutine)(cPlayer*))
{
    f32 ang, x, z;
    if (grabHold(emv, 11, &ang, &x, &z)) {
        EmCatchPLSet((cEm*) emv, ang, 2, x, 0.0f, z, leonRoutine);
        re4_grab_turn(emv);
    }
}

// Patch 1002 (em10_R1_NeckHang R2 2, Leon not freed in time): the bad end of the pack's own hold (kind 10) when that
// hold is the one that plays (RE6's ends on the floor, the game's throw begins standing)
void re4_grab_fail(void* emv)
{
    cEm* em = (cEm*) emv;
    gFailEm = 0;
    // (out of the floor Leon throws him off all the same, late and hurt: patch 1003; not when the hold took his last life:
    // then he loses as in the grab from the front, whose hold ends in the same pose)
    const bool dead = pG && (s16) pG->pl_life <= 0;
    const int end = gGrabKind == 7 || (gGrabKind == 12 && dead) ? 10 : gGrabKind == 12 ? 13 : -1;
    gDeadLeon = 0;
    for (int i = 0; em && em == gGrabEm && i < gCount; i++) {
        const Finish& t = gFin[i];
        if (t.kind == end) {
            MotionSetCore(em, &em->Motion, t.enemy, t.seq, 5, 1, 0);
            gFailEm = em;
            gFailLeon = gDeadLeon = t.leon;
            gDeadFrame = end == 10 ? 50.0f : 40.0f;
            re4_log("finisher: %s: Leon did not free himself in time", t.name);
            return;
        }
    }
}

// Patch 1003 (NeckHang R2 1): 1 while the pack's hold from the floor plays; what its longer hold drains a frame
int re4_grab_floor(void* emv)
{
    return emv && emv == gGrabEm && gGrabKind == 12 ? 1 : 0;
}

int re4_grab_drain(void* emv, int damage)
{
    return re4_grab_floor(emv) ? (damage * 2 + 4) / 5 : damage;
}

// Patch 1002 (plem10_NeckHang R2 2): Leon's half of it, else the game's `mot`
void* re4_grab_fail_leon(void* plv, void* mot)
{
    cPlayer* pl = (cPlayer*) plv;
    return pl && pl == pPL && gFailEm && pl->pEmCatch == gFailEm ? gFailLeon : mot;
}

// Patch 1030 (plem10_NeckHang R2 3 and 6; DevJunior, 24.12.2026: "cuando lo agarran en el suelo no va a la animación de muerte
// correcta, se levanta"): the pack's ends are those of a Leon who lives and gets up again. Without life he stops where he lies
// flat and stays there, also after the Ganado has let go of him. 1: he is dead in one of them.
int re4_grab_dead(void* plv)
{
    cPlayer* pl = (cPlayer*) plv;
    if (!pl || pl != pPL || !gDeadLeon || (void*) pl->Motion.pMot != gDeadLeon || (s16) pG->pl_life > 0) {
        return 0;
    }
    if (pl->Motion.Seq_frame >= gDeadFrame && pl->Motion.Seq_speed != 0.0f) {
        pl->Motion.Seq_speed = 0.0f;
        re4_log("finisher: Leon dies lying there (frame %.0f)", (double) pl->Motion.Seq_frame);
    }
    return 1;
}

// Patch 1002 (NeckHang R2 3's end, the Ganado alive): 1 when that end left him lying (he gets up as from any fall)
int re4_grab_failed(void* emv)
{
    const bool lies = emv && emv == gFailEm;
    if (lies) {
        gFailEm = 0;
    }
    return lies ? 1 : 0;
}

// Patch 0964 (NeckHang's end, the Ganado alive): 1 when his escape was the remake's that leaves him on his feet (then
// he walks on instead of lying down to get up)
int re4_escape_standing(void* emv)
{
    const bool standing = emv && emv == gEscapeEm && gEscapeStanding;
    if (emv && emv == gEscapeEm) {
        gEscapeEm = 0;
    }
    return standing ? 1 : 0;
}

void re4_finish_set(int v)
{
    v = v ? 1 : 0;
    if (gOn.exchange(v) != v) {
        re4_log("finisher: %s (a mod pack's melee/finish.dat on stunned Ganados)", v ? "on" : "off");
    }
}

// runtime/parry.cpp (the chainsaw clash, 05.12.2026): the chainsaw Ganado's half of the clash's pair (kind 8 the
// block, 9 the push; re9_finisher_pack.py CLASH): his motion, its sequence and its last frame; 0 none (the game's)
void* re4_csaw_enemy(int push, void** seq, unsigned* last)
{
    load();
    if (!on()) {
        return 0;
    }
    for (int i = 0; i < gCount; i++) {
        if (gFin[i].kind == (push ? 9 : 8)) {
            if (seq) {
                *seq = gFin[i].seq;
            }
            if (last) {
                *last = gFin[i].enemyEnd;
            }
            return gFin[i].enemy;
        }
    }
    return 0;
}

// runtime/parry.cpp (the chainsaw clash, 06.12.2026: "se atraviesan … se quedan trabados"): Leon's half of the clash's
// pair (kind 8 the block, 9 the push) and where the pair has him against the Ganado (his place x, z in front of the
// Ganado's... as every finisher's: EmCatchPLSet's x, z, ang; heading the Ganado's turn); 0 none in the pack
void* re4_csaw_pair(int push, float* x, float* z, float* ang, float* heading, unsigned* end, float* apart)
{
    load();
    if (!on()) {
        return 0;
    }
    for (int i = 0; i < gCount; i++) {
        if (gFin[i].kind == (push ? 9 : 8) && gFin[i].leon && gFin[i].enemy) {
            *x = gFin[i].x;
            *z = gFin[i].z;
            *ang = gFin[i].ang;
            *heading = gFin[i].heading;
            *end = gFin[i].leonEnd;
            // the Studio's tuning of the pair ("apart"): what it adds to the pair's own distance, for the lock's
            *apart = sqrtf(gFin[i].x * gFin[i].x + gFin[i].z * gFin[i].z) -
                     sqrtf(gBase[i].x * gBase[i].x + gBase[i].z * gBase[i].z);
            return gFin[i].leon;
        }
    }
    return 0;
}

// runtime/melee.cpp: 1 when the Ganado of the prompt is worn down enough for a finisher
int re4_finish_worn(void* em)
{
    return worn((const cEm*) em) ? 1 : 0;
}

// runtime/melee.cpp: the standing finishers asked for next are the bullet time's (1) or a stunned Ganado's (0)
void re4_finish_dodged(int dodged)
{
    gDodged = dodged != 0;
}

// runtime/melee.cpp: 1 when a finisher of `kind` (0 standing, 1 kneeling) may be drawn now
// (DevJunior, 22.12.2026) the Ganado the next draw is for (runtime/melee.cpp; the tool in his hand)
void re4_finish_for(void* em)
{
    gFor = (cEm*) em;
}

// A stunned Ganado not worn down: now and then (kToolShare / kThrowShare in 100) struck down with his own tool, thrown by
// the arm. Returns the kind for re4_finish_arm, -1 the kicks
int re4_finish_now_and_then(void)
{
    const unsigned kToolShare = 60, kThrowShare = 20;
    int c[kMax];
    gSeed = gSeed * 1664525u + 1013904223u;
    const unsigned roll = (gSeed >> 16) % 100u;
    if (candidates(14, c) > 0 && roll < kToolShare) {
        return 14;
    }
    return roll >= 100u - kThrowShare && candidates(kThrow, c) > 0 ? kThrow : -1;
}

int re4_finish_ready(int kind)
{
    int c[kMax];
    return candidates(kind, c) > 0;
}

// (DevJunior, 31.12.2026: "no quiero que se repitan siempre los mismos") drawn as cards are: each of those that fit once before one
// comes again, and never the last one twice; `used` the bits of those that were drawn
static int drawCard(const int* c, int n, unsigned long long* used, int last)
{
    int open[kMax], k = 0;
    for (int turn = 0; turn < 2 && !k; turn++) {
        for (int i = 0; i < n; i++) {
            if (!(*used >> c[i] & 1) && (c[i] != last || n == 1)) open[k++] = c[i];
        }
        if (!k) {  // all of them seen: anew
            for (int i = 0; i < n; i++) *used &= ~(1ull << c[i]);
        }
    }
    gSeed = gSeed * 1664525u + 1013904223u;
    const int pick = k ? open[(gSeed >> 16) % (u32) k] : c[0];
    *used |= 1ull << pick;
    return pick;
}

// The runtime test: 600 draws of 1 to 6; bits: 1 the same twice running, 2 one left out for longer than two rounds
int re4_finish_cards_test(void)
{
    static const int c[6] = {3, 0, 47, 12, 31, 32};
    int bad = 0;
    for (int n = 2; n <= 6; n++) {
        unsigned long long used = 0;
        int last = -1, seen[6] = {};
        for (int i = 1; i <= 120; i++) {
            const int p = drawCard(c, n, &used, last);
            bad |= p == last ? 1 : 0;
            last = p;
            for (int k = 0; k < n; k++) {
                if (c[k] == p) seen[k] = i;
                bad |= i - seen[k] >= 2 * n + 1 ? 2 : 0;
            }
        }
    }
    return bad;
}

// runtime/melee.cpp drew a finisher of `kind`: one of those that fit
int re4_finish_arm(int kind)
{
    int c[kMax];
    const int n = candidates(kind, c);
    if (!n) {
        gActive = -1;
        return 0;
    }
    // (the throws come up as a kind of their own and among the standing one's: one deck and one last for both)
    const int deck = kind == kThrow ? 0 : kind;
    const int pick = drawCard(c, n, &gUsed[deck], gLastDrawn[deck]);
    gLastDrawn[deck] = pick;
    gActive = pick;
    hook();
    re4_log("finisher: %s drawn for a %s enemy (%d fit, weapon %d)", gFin[pick].name, kKindName[kind],
            n, (int) pG->weapon_no);
    return 1;
}

// The kneeling enemy's prompt: Leon's routine that hands the enemy its finisher (`kick`: the game's, the way back)
void* re4_finish_kneel_routine(void* kick)
{
    gKick = kick;
    gGround = false;
    hook();
    return (void*) plFinishStart;
}

}  // extern "C"

namespace {

f32 wrapAngle(f32 a)
{
    while (a > PI) {
        a -= 2.0f * PI;
    }
    while (a < -PI) {
        a += 2.0f * PI;
    }
    return a;
}

// Face up (3) or down (2): the waist's forward axis (the model's +z in the bind pose) up or down. (23.12.2026) Until then the hips':
// a Ganado's motions never turn part 0 (its axis is always level), so everyone counted as face down.
int lyingKind(cEm* em)
{
    cParts* waist = em->getPartsPtr(1);
    return waist && waist->mat[1][2] > 0.0f ? 3 : 2;
}

// The grab of one lying on the floor (patch 1003): every fall draws in secret what he does there: grab Leon's leg when
// he comes near (kFloorGrabbers in 100), stay down stunned longer (kFloorStunned in 100), or get up as the game has it.
// Nothing shows which; a blow or a finisher that comes first keeps him from it. Only with the pack's hold (kind 12) and
// throw-off (13), never two within kFloorPause frames.
// (23.12.2026) Some of the grabbers (kFloorCrawlers of them in 100 falls) do not wait: they drag themselves to Leon and leap at his legs
// (runtime/crawl.cpp).
const unsigned kFloorGrabbers = 32, kFloorCrawlers = 18, kFloorStunned = 36;
const unsigned kFloorPause = 450;     // frames (30 a second) from one such grab to the next at the earliest
const f32 kFloorArm = 900.0f;         // mm from his head or his hips to Leon
struct Fallen {
    cEm* em;
    unsigned frame, lain, wait;
    bool grabs, crawls;
};
Fallen gFallen[8];
unsigned gFloorNext;
cEm* gStunnedEm;  // patch 1004: thrown against a wall, he stays down stunned and grabs nobody

bool hasKind(int kind)
{
    for (int i = 0; i < gCount; i++) {
        if (gFin[i].kind == kind) {
            return true;
        }
    }
    return false;
}

// (tests: what a draw of 0..99 makes of him: 1 grabs, 3 crawls and grabs, 2 stunned longer, 0 the game's)
int floorRole(unsigned draw)
{
    if (draw < kFloorCrawlers) {
        return 3;
    }
    return draw < kFloorGrabbers ? 1 : draw < kFloorGrabbers + kFloorStunned ? 2 : 0;
}

// (runtime/react.cpp) see gStunnedEm
}  // namespace
extern "C" void re4_floor_stunned(void* em)
{
    gStunnedEm = (cEm*) em;
}
namespace {

// Every frame one lies there; true: he has just grabbed Leon (his routine is the front hold's, NeckHang)
bool floorGrab(cEm* em)
{
    if (!em || !leon() || em->hp <= 0) {
        return false;
    }
    load();
    if (!on() || ((!hasKind(12) || !hasKind(13)) && em != gStunnedEm)) {
        return false;
    }
    FREE_EM10* w = EM10_WK(em);
    const unsigned now = re4_pad_frame();
    Fallen* f = 0;
    for (Fallen& s : gFallen) {
        if (s.em == em) {
            f = &s;
            break;
        }
        if (!f && (!s.em || now - s.frame > 4u)) {
            f = &s;
        }
    }
    if (!f) {
        return false;
    }
    if (f->em != em || now - f->frame > 4u) {  // a new fall
        const int role = em == gStunnedEm ? 2 : floorRole((unsigned) Rnd() % 100u);
        if (em == gStunnedEm) {
            gStunnedEm = 0;
        }
        f->em = em;
        f->lain = 0;
        f->wait = 6 + (unsigned) Rnd() % 12u;
        f->crawls = role == 3 && em->type != 6 && w->Wep_type != 4 && re4_crawl_has();
        f->grabs = role == 1 || role == 3;
        f->wait += f->crawls ? 4 : 0;
        if (role) {
            w->WakeTimer = (s16) (w->WakeTimer + 60 + Rnd() % 60);
        }
    }
    f->frame = now;
    f->lain++;
    const int crawl = re4_crawl_move(em);
    if (crawl == 1) {
        return false;
    }
    if (crawl == 3) {
        gFloorNext = now + kFloorPause / 3;
        return false;
    }
    const bool can = f->grabs && f->lain >= 20 && !((int) (now - gFloorNext) < 0 || w->pCore || w->pParasite || (w->Be_flg & 0x80) ||
        gLive || pPL->r_no_0 != 0 || (pPL->r_no_1 > 4 && !pPL->isKamae()) || pPL->dmg.isDamage() ||
        (s16) pG->pl_life <= 0 || StaFlagChk(pG, STA_PL_CATCHED) || fabsf(em->pos.y - pPL->pos.y) > 300.0f);
    if (crawl != 2 && !can) {
        return false;
    }
    if (f->crawls && crawl != 2) {
        if (f->wait) {
            f->wait--;
        } else if (re4_crawl_start(em)) {
            f->crawls = f->grabs = false;
            return false;
        }
    }
    const Vec hip = em->getPartsPtr(0)->world, head = em->getPartsPtr(4)->world;
    const f32 hx = hip.x - pPL->pos.x, hz = hip.z - pPL->pos.z, nx = head.x - pPL->pos.x, nz = head.z - pPL->pos.z;
    const f32 a = hx * hx + hz * hz, b = nx * nx + nz * nz;
    if (crawl == 2 && (w->pCore || w->pParasite || gLive || pPL->r_no_0 != 0 || pPL->dmg.isDamage() || (s16) pG->pl_life <= 0 ||
                       StaFlagChk(pG, STA_PL_CATCHED))) {
        return false;  // (someone else has him this very frame: the leap goes on and misses)
    }
    if (crawl != 2 && (a < b ? a : b) > kFloorArm * kFloorArm) {
        return false;
    }
    if (crawl != 2 && f->wait) {  // Leon near: the hand comes a moment later
        f->wait--;
        return false;
    }
    f->grabs = f->crawls = false;
    re4_crawl_end(em);
    gFloorNext = now + kFloorPause;
    gFloorFrom = em;
    w->Be_flg &= ~0x10;
    w->Be_flg &= ~0x1000000;
    if ((s16) w->WakeTimer < 2) {
        w->WakeTimer = 2;  // (DownWakeWait's own way up, asked after this call, stays out)
    }
    em->setRno(1, 0x34, 0, 0);
    re4_log("finisher: one on the floor (id %#x) grabs Leon's leg after %u frames there%s", (unsigned) em->id, f->lain, crawl == 2 ? ", crawling" : "");
    return true;
}

// The prompt's action (Leon pressed it): a finisher of the body's kind drawn, Leon into plFinishStart, which hands
// the Ganado Dm_NeckBreak; its catch (re4_finish_catch) puts the pair
// Where the pair would put Leon for the Ganado's body as it lies (its hips, the line to its neck; see the head):
// the enemy's root `root` / `ang` (the pair's body over his), Leon's place `at` and heading `al`
void groundPlace(cEm* em, const Finish& t, Vec* root, f32* ang, Vec* at, f32* al)
{
    const Vec hip = em->getPartsPtr(0)->world;
    const Vec neck = em->getPartsPtr(4)->world;
    *ang = LIMIT_ANGLE(atan2f(neck.x - hip.x, neck.z - hip.z) - t.line);
    const f32 s = sinf(*ang), c = cosf(*ang);
    root->x = hip.x - (c * t.hipX + s * t.hipZ);
    root->y = em->pos.y;
    root->z = hip.z - (-s * t.hipX + c * t.hipZ);
    *al = LIMIT_ANGLE(*ang - t.heading);
    const f32 sl = sinf(*al), cl = cosf(*al);
    at->x = root->x - (cl * t.x + sl * t.z);
    at->y = pPL->pos.y;
    at->z = root->z - (-sl * t.x + cl * t.z);
}

void groundAction(cEm* em)
{
    const int kind = lyingKind(em);
    if (!re4_finish_arm(kind)) {
        return;
    }
    gGround = true;
    const Finish& t = gFin[gActive];
    if (em->hp > kGroundKillHp) {
        // a strong Ganado: Leon's blow alone (the pair's place), the Ganado stays in his own pose and lives on
        Vec root, at;
        f32 ang, al;
        groundPlace(em, t, &root, &ang, &at, &al);
        gStab = em;
        SetPlDamage(em, plFinish);
        pPL->dmg.set(0, 0x1E);
        pPL->Catch_pos_adj.x = at.x - pPL->pos.x;
        pPL->Catch_pos_adj.y = 0.0f;
        pPL->Catch_pos_adj.z = at.z - pPL->pos.z;
        pPL->Catch_dir = wrapAngle(al - pPL->ang.y);
        pPL->Catch_at_adj = pPL->pos;
        em->Catch_at_adj = em->pos;
        FREE_EM10* w = EM10_WK(em);
        const s16 hold = (s16) (t.leonEnd + 15);
        if ((s16) w->WakeTimer < hold) {
            w->WakeTimer = hold;  // he stays down while Leon strikes
        }
        re4_log("finisher: on the floor (%s): %s, a blow only (life %d over %d)", kKindName[kind], t.name,
                (int) em->hp, (int) kGroundKillHp);
        return;
    }
    re4_log("finisher: on the floor (%s): %s", kKindName[kind], t.name);
    SetPlDamage(em, (void (*)(cPlayer*)) plFinishStart);
    pPL->dmg.set(0, 0x1E);
}

}  // namespace

extern "C" {

// runtime/fists.cpp (DevJunior, 06.12.2026: "el pisotón tiene que ser con cierta cantidad de vida para no reemplazar los
// remates de muerte en el suelo"): 1 when the floor's finisher would be offered for this one lying (worn down, a
// finisher of his kind in the pack, no parasite or core): then no stomp
int re4_finish_ground_ready(void* p)
{
    cEm* em = (cEm*) p;
    if (!em || em->hp <= 0 || !on()) {
        return 0;
    }
    FREE_EM10* w = EM10_WK(em);
    if (w->pCore || w->pParasite || (w->Be_flg & 0x80) || !worn(em)) {
        return 0;
    }
    int c[kMax];
    return candidates(lyingKind(em), c) > 0;
}

// Patch 0928 (em10.cpp DownWakeWait, every frame a Ganado lies on the floor): the prompt of a finisher on the floor
void re4_ground_prompt(void* p)
{
    cEm* em = (cEm*) p;
    if (floorGrab(em)) {
        return;
    }
    re4_fists_lying(p);  // (06.12.2026) the fists' blow on one lying, whatever his life (runtime/fists.cpp)
    if (!em || !leon() || em->hp <= 0 || pPL->r_no_0 != 0 || pPL->r_no_1 > 4 || pPL->isKamae()) {
        return;
    }
    FREE_EM10* w = EM10_WK(em);
    if (w->pCore || w->pParasite || (w->Be_flg & 0x80) || !worn(em)) {
        return;
    }
    int c[kMax];
    if (!candidates(lyingKind(em), c)) {
        return;
    }
    Vec hip = em->getPartsPtr(0)->world;
    const f32 dx = hip.x - pPL->pos.x, dz = hip.z - pPL->pos.z;
    if (dx * dx + dz * dz > kGroundReach * kGroundReach || fabsf(em->pos.y - pPL->pos.y) > 600.0f) {
        return;
    }
    if (fabsf(wrapAngle(atan2f(dx, dz) - pPL->ang.y)) > kGroundCone) {
        return;
    }
    hook();
    ActBtn.set(ACT_EXECUTE, 0xB, (void*) groundAction, em, ACTCTR_WEP_SET_IGNORE, DISP_A_NORMAL, ACT_FUNC_NORMAL, 0);
}

// Patch 0921 (em10.cpp Dm_NeckBreak): 1 when a finisher is armed: Leon's place and routine set (EmCatchPLSet) and the
// enemy turned as in the PC pair; 0 leaves the neck break's own catch
int re4_finish_catch(void* p)
{
    cEm* em = (cEm*) p;
    if (gActive < 0 || !leon() || !em) {
        return 0;
    }
    hook();
    const Finish& t = gFin[gActive];
    if (t.kind == 2 || t.kind == 3) {
        // on the floor: the Ganado put so that the pair's body lies where his lies (its motion starts this frame,
        // hokan 0), then Leon's place from his (angE = Leon's + heading; the enemy at (x, z) in Leon's frame)
        Vec root, at;
        f32 ang, al;
        groundPlace(em, t, &root, &ang, &at, &al);
        em->ang.y = ang;
        em->pos.x = root.x;
        em->pos.z = root.z;
        pPL->Catch_pos_adj.x = at.x - pPL->pos.x;
        pPL->Catch_pos_adj.y = 0.0f;
        pPL->Catch_pos_adj.z = at.z - pPL->pos.z;
        pPL->Catch_dir = wrapAngle(al - pPL->ang.y);
        em->Catch_pos_adj.x = em->Catch_pos_adj.y = em->Catch_pos_adj.z = 0.0f;
        em->Catch_dir = 0.0f;
        pPL->atari.setPriority(PRI_LV1);
        em->atari.setPriority(PRI_LV1);
        em->Catch_at_adj = em->pos;
        pPL->Catch_at_adj = pPL->pos;
        em->pEmCatch = pPL;
        pPL->pEmCatch = em;
        pPL->subArc = em->subArc;
        SetPlDamage(em, plFinish);
        gFloorBody = em, gFloorFrames = 0, gFloorRoom = pG->room_id;
        hook();
        re4_log("finisher: on the floor: the body's line %.0f deg, Leon %.0f mm away, to turn %.0f deg",
                (double) (em->ang.y * 57.29578f), (double) sqrtf(pPL->Catch_pos_adj.x * pPL->Catch_pos_adj.x +
                                                                   pPL->Catch_pos_adj.z * pPL->Catch_pos_adj.z),
                (double) (pPL->Catch_dir * 57.29578f));
        return 1;
    }
    // type 1: Leon steps to his place, the enemy stays (kneeling; the stealth kill: the unaware Ganado is not moved)
    EmCatchPLSet(em, t.ang, t.kind && t.kind != 14 ? 1 : 2, t.x, 0.0f, t.z, plFinish);
    // EmCatchPLSet turns the enemy to face Leon; the pair's own heading differs by this much
    em->Catch_dir = LIMIT_ANGLE(em->Catch_dir + t.heading - PI + t.ang);
    return 1;
}

// Patch 1008 (em10.cpp Dm_NeckBreak): the life a finisher leaves. The arm throw and the takedown out of the run also play on
// one with much life left: they take kFallCost of his full life, and what is left gets up again (0: he dies, as with the rest)
int re4_finish_life(void* p)
{
    const s32 kFallCost = 60;  // percent
    cEm* em = (cEm*) p;
    if (gActive < 0 || !leon() || !em || worn(em)) {
        return 0;
    }
    const Finish& t = gFin[gActive];
    if (t.kind != 15 && !re6Pair(t, "r6-throw")) {
        return 0;
    }
    const s32 left = (s32) em->hp - (s32) em->hp_max * kFallCost / 100;
    re4_log("finisher: %s takes %d of %d life", t.name, (int) (left > 0 ? em->hp - left : em->hp), (int) em->hp);
    return left > 0 ? left : 0;
}

// Patch 1067 (em10.cpp Dm_NeckBreak, each frame): 1 once, on the frame after the shot that kills him: his head goes as the game
// has it for a shot (em10LostHead decides whether he can lose it)
int re4_finish_head(void* p)
{
    cEm* em = (cEm*) p;
    if (!em || em != gHeadShot) {
        return 0;
    }
    gHeadShot = 0;
    if (em->hp > 0) {
        return 0;
    }
    re4_log("finisher: the shot into the head of the Ganado (type %d)", (int) em->type);
    gBursts = em->type == 6 ? 0 : em;  // (6 the merchant: as the game has him)
    return 1;
}

// Patch 1068 (em10LostHead): 1 for the one whom the finisher's shot hits: his head goes even where the game spares it
int re4_finish_bursts(void* p)
{
    return p && p == gBursts ? 1 : 0;
}

// Patch 1068 (em10LostHead, before em10HeadSet): 1 when he has no model without a head (drawn whole: the Garrador, the gatling
// man, the island's chainsaw man, Dr. Salvador's skin; or none that fits): then his head's joint shrinks away (headlessFrame)
int re4_finish_no_stump(void* p)
{
    cEm* em = (cEm*) p;
    if (!em || em != gBursts) {
        return 0;
    }
    gBursts = 0;
    const FREE_EM10* w = EM10_WK(em);
    const cModelData* stump = (const cModelData*) w->mot[3];
    const bool whole = em->type == 2 || em->type == 10 || em->type == 13 || em->type == 0x16 || re4_salvador_skinned(em);
    if (!whole && stump && w->mot[3] != w->mot[2] && (stump->version == 0x20010801 || stump->version == 0x20030818)) {
        return 0;
    }
    gHeadless = em;
    gHeadlessId = em->guid;
    re4_log("finisher: type %d has no stump of his own: his head's joint goes", (int) em->type);
    return 1;
}

// Patch 1008: the pair over with life left: he lies there and gets up (DownWakeWait). 0: he is dead
int re4_finish_rises(void* p)
{
    cEm* em = (cEm*) p;
    if (!em || em->hp <= 0) {
        return 0;
    }
    FREE_EM10* w = EM10_WK(em);
    if (lyingKind(em) == 3) {
        w->Be_flg |= 0x20;  // on his back: the way up from there
    } else {
        w->Be_flg &= ~0x20;
    }
    em->setRno(1, 0x1E, 0, 0);
    return 1;
}

// (DevJunior, 23.12.2026: "nunca pasó el quitarle la herramienta a un zombie y darle con ella") The game drops a Ganado's tool at
// the first hit into his body, the stuns that offer a blow (head, leg, flash) came after that: he hardly ever had one then.
// Patch 1009 (em10.cpp em10_R1_Dm_Small, the two hits into the body) asks here: 1 he keeps it, three times in four, while the
// pack has the pairs; a hit into the arm that holds it still knocks it out of his hand
int re4_tool_keep(void* p)
{
    cEm* em = (cEm*) p;
    if (!leon() || !on() || !em || em->hp <= 0 || !armedWithTool(em)) {
        return 0;
    }
    load();
    bool pairs = false;
    for (int i = 0; i < gCount; i++) {
        pairs = pairs || gFin[i].kind == 14;
    }
    gSeed = gSeed * 1664525u + 1013904223u;
    if (!pairs || (gSeed >> 16) % 4u == 0) {
        return 0;
    }
    static int said;
    if (said < 12) {
        said++;
        re4_log("finisher: the Ganado %#x keeps his tool (kind %d, %s hand)", (unsigned) em->id, (int) EM10_WK(em)->Wep_type,
                em->flag & 0x01000000 ? "left" : "right");
    }
    return 1;
}

// Patch 1008 (em10.cpp em10ActEvtSetKick, every frame a Ganado reels): noted for the takedown out of the run
struct Reeling {
    cEm* em;
    unsigned frame;
};
static Reeling gReeling[8];

void re4_stun_note(void* p)
{
    const unsigned now = re4_pad_frame();
    Reeling* slot = 0;
    for (Reeling& r : gReeling) {
        if (r.em == p) {
            slot = &r;
            break;
        }
        if (!slot && (!r.em || now - r.frame > 2u)) {
            slot = &r;
        }
    }
    if (slot) {
        slot->em = (cEm*) p;
        slot->frame = now;
    }
}

// (DevJunior, 22.12.2026: "ese movimiento de tijera solo cuando el enemigo este aturdido y vayas corriendo hacia el") the blow's
// key (runtime/fists.cpp) or the prompt's (runtime/melee.cpp) while Leon runs at a standing, reeling Ganado: 1 it plays
int re4_finish_takedown(void)
{
    // (DevJunior, 25.12.2026: "cambia la tijera por la llave de brazo mejor, la tijera no se ve nada bien") RE6's throw by the arm, from
    // nearer: he takes hold of the arm at once
    const f32 kReach = 1700.0f, kCone = 0.8f;
    int c[kMax];
    if (!leon() || gLive || pPL->r_no_0 != 0 || pPL->r_no_1 != 3 || !candidates(kThrow, c)) {
        return 0;
    }
    const unsigned now = re4_pad_frame();
    cEm* best = 0;
    f32 bestD = kReach * kReach;
    for (const Reeling& r : gReeling) {
        cEm* em = r.em;
        if (!em || now - r.frame > 2u || !em->isAlive() || em->hp <= 0 || em->id < 0x10 || em->id > 0x20) {
            continue;
        }
        const FREE_EM10* w = EM10_WK(em);
        if (w->pCore || w->pParasite || (w->Be_flg & (0x80 | 0x40000000)) || em->type == 10 || em->type == 13 ||
            em->type == 2 || em->type == 0x16 || fabsf(em->pos.y - pPL->pos.y) > 300.0f) {
            continue;
        }
        const f32 dx = em->pos.x - pPL->pos.x, dz = em->pos.z - pPL->pos.z;
        const f32 d = dx * dx + dz * dz;
        if (d >= bestD || fabsf(wrapAngle(atan2f(dx, dz) - pPL->ang.y)) > kCone) {
            continue;
        }
        Vec a = pPL->pos, b = em->pos;
        a.y += 1000.0f, b.y += 1000.0f;
        if (SatMgr.hitCheck(&a, &b, 0, 0, 0, 0)) {
            continue;
        }
        bestD = d;
        best = em;
    }
    if (!best || !re4_finish_arm(kThrow)) {
        return 0;
    }
    gGround = true;  // no kick to fall back on
    re4_log("finisher: the arm throw out of the run, %.0f mm to him", (double) sqrtf(bestD));
    SetPlDamage(best, (void (*)(cPlayer*)) plFinishStart);
    pPL->dmg.set(0, 0x1E);
    return 1;
}

// re4_melee_motion (patch 0904): the enemy's motion (3) or sequence (4) of the armed finisher, 0 none
void* re4_finish_motion(int kind)
{
    if (gActive < 0 || !leon()) {
        return 0;
    }
    return kind == 3 ? gFin[gActive].enemy : kind == 4 ? gFin[gActive].seq : kind == 2 ? gFin[gActive].leon : 0;
}

int re4_finish_armed(void)
{
    return gActive;
}

// Patch 0928 (em10.cpp Dm_NeckBreak): 1 when the armed finisher is one on the floor: the Ganado does not follow
// Leon's steps to his place (EmCatchMotionMove for its first 30 frames dragged the body along, into fences and off
// the floor: device video 16.11.2026)
int re4_finish_on_floor(void)
{
    return gActive >= 0 && (gFin[gActive].kind == 2 || gFin[gActive].kind == 3) && leon();
}

// For the tests: the finishers read from `path` ("" none): their count, and each one's kind << 8 | flags
int re4_finish_probe(int i)
{
    load();
    if (i < 0) {
        return gCount;
    }
    return i < gCount ? gFin[i].kind << 8 | gFin[i].flags : -1;
}

// A new prompt's draw: nothing armed unless it draws a finisher (while none plays)
void re4_finish_clear(void)
{
    if (!gLive) {
        gActive = -1;
    }
}

// The runtime test's: a Ganado whose motion turns his root keeps the turn while it plays, and is straight with the next one
int re4_finish_root_test(void)
{
    alignas(16) static u8 mem[sizeof(cEm)], part[sizeof(cParts)];
    memset(mem, 0, sizeof(mem));
    memset(part, 0, sizeof(part));
    cEm* em = (cEm*) mem;
    em->pList = (cParts*) part;
    em->nParts = 1;
    static u16 kind[2] = {1, 2}, no[2] = {0, 0};  // the root's way, the root's turn
    u8 clip = 0;
    em->Motion.pMot = (decltype(em->Motion.pMot)) &clip;
    em->Motion.pJoint_kind = kind;
    em->Motion.pJoint_no = (decltype(em->Motion.pJoint_no)) no;
    int bad = 0;
    cParts* root = em->getPartsPtr(0);
    if (root != (cParts*) part) {
        return 0x100;
    }
    root->ang.x = 1.55f;
    em->Motion.Joint_num = 2;
    bad |= straighten(em) || root->ang.x != 1.55f ? 1 : 0;   // the throw plays: as the motion has him
    em->Motion.Joint_num = 1;
    bad |= !straighten(em) || root->ang.x != 0.0f ? 2 : 0;   // he gets up, walks, strikes: upright
    bad |= straighten(em) ? 4 : 0;
    gRootedSaid = 0;
    return bad;
}

// The runtime test's: the next draws start over
void re4_finish_reset(void)
{
    release();
    gLoaded[0] = 0;
    gCount = 0;
    gActive = -1;
    gLive = false;
    gLastDrawn[0] = gLastDrawn[1] = -1;
    memset(gUsed, 0, sizeof(gUsed));
}

}  // extern "C"

namespace {

// The stealth kill's prompt (Leon pressed it): a stealth finisher drawn, Leon into plFinishStart, which hands the
// Ganado Dm_NeckBreak (the kill at once; its catch puts Leon behind him, the Ganado stays where he stands)
void stealthAction(cEm* em)
{
    if (!re4_finish_arm(4)) {
        return;
    }
    gGround = true;  // no kick to fall back on
    gVictim = em;
    gVictimFrames = kVictimFrames;
    re4_log("finisher: stealth kill (%s) on the Ganado id 0x%x", gFin[gActive].name, (unsigned) em->id);
    SetPlDamage(em, (void (*)(cPlayer*)) plFinishStart);
    pPL->dmg.set(0, 0x1E);
}

// (DevJunior, 04.12.2026: "que sea más recurrente hacer remates como en el Resident Evil Requiem … que se presente la
// oportunidad cuando tienen poca vida") a Ganado worn down to kLowShare of his life offers a standing finisher with
// the weapon in hand (the "execute" prompt), as the stunned ones do
// the "execute" prompt on a worn-down Ganado who is neither stunned nor kneeling (noon, 04.12.2026) is off since the
// evening's report: the gun finishers belong to the kneeling Ganado, c2 to the bullet time
const bool kLowPrompt = false;
const f32 kLowReach = 2000.0f;     // mm from Leon
const f32 kLowCone = 1.0471976f;   // Leon faces him within 60 degrees

// The low life finisher's prompt (Leon pressed it): a standing finisher drawn, Leon into plFinishStart (the Ganado
// Dm_NeckBreak, the catch puts them in the pair's places)
void lowAction(cEm* em)
{
    if (!em || em->hp <= 0 || !re4_finish_arm(0)) {
        return;
    }
    gGround = true;  // no kick to fall back on
    re4_log("finisher: %s on the Ganado id 0x%x worn down to %d of %d", gFin[gActive].name, (unsigned) em->id,
            (int) em->hp, (int) em->hp_max);
    SetPlDamage(em, (void (*)(cPlayer*)) plFinishStart);
    pPL->dmg.set(0, 0x1E);
}

// (DevJunior, 01.01.2027: "que tambien ese remate se pueda en algunos boses ganados") the strong ones of the Ganados' kind: the
// chainsaw men and the sisters, the Garrador, the gatling man. They are hardly ever stunned for a prompt (the Garrador and the
// gatling man never), so theirs comes by itself once they are down to kBossShare of their life; only the pairs with a shot
const s32 kBossShare = 25;  // percent of his life left

bool boss(cEm* em)
{
    return em->type == 2 || em->type == 10 || em->type == 13 || em->type == 0x16 || (em->flag & 0x10000000) || EM10_WK(em)->Wep_type == 4;
}

int bossPairs(int* out)
{
    int n = 0;
    load();
    for (int i = 0; on() && i < gCount; i++) {
        if ((gFin[i].flags & 2) && weaponFits(gFin[i]) && pPL->Wep && WEP_OBJ(pPL) && WEP_OBJ(pPL)->bulletNum()) {
            out[n++] = i;
        }
    }
    return n;
}

bool bossReady(cEm* em)
{
    if (!em || !leon() || em->r_no_0 != 1 || em->id < 0x10 || em->id > 0x20 || em->id == 0x18 || !boss(em) || gLive) {
        return false;
    }
    if (em->hp <= 0 || em->hp_max <= 0 || (s32) em->hp * 100 > (s32) em->hp_max * kBossShare) {
        return false;
    }
    const FREE_EM10* w = EM10_WK(em);
    if (w->pCore || w->pParasite || (w->Be_flg & 0x80) || pPL->r_no_0 != 0 || pPL->r_no_1 > 6 ||
        fabsf(em->pos.y - pPL->pos.y) > 300.0f) {
        return false;
    }
    const f32 dx = em->pos.x - pPL->pos.x, dz = em->pos.z - pPL->pos.z;
    if (dx * dx + dz * dz > kLowReach * kLowReach || fabsf(wrapAngle(atan2f(dx, dz) - pPL->ang.y)) > kLowCone) {
        return false;
    }
    Vec a = em->pos, b = pPL->pos;  // (no wall or fence between them)
    a.y += 1000.0f;
    b.y += 1000.0f;
    if (SatMgr.hitCheck(&a, &b, 0, 0, 0, 0)) {
        return false;
    }
    int c[kMax];
    return bossPairs(c) > 0;
}

void bossAction(cEm* em)
{
    int c[kMax];
    const int n = em && em->hp > 0 ? bossPairs(c) : 0;
    if (!n) {
        return;
    }
    gActive = gLastDrawn[1] = drawCard(c, n, &gUsed[1], gLastDrawn[1]);
    gGround = true;  // no kick to fall back on
    hook();
    re4_log("finisher: %s on the strong Ganado id 0x%x type %d, %d of %d left", gFin[gActive].name, (unsigned) em->id, (int) em->type,
            (int) em->hp, (int) em->hp_max);
    SetPlDamage(em, (void (*)(cPlayer*)) plFinishStart);
    pPL->dmg.set(0, 0x1E);
}

// a Ganado worn down (alive, his normal life, no parasite or core: HUNK's rule), near and in front of Leon, who is
// free or aiming, and a standing finisher for the weapon in hand
bool lowReady(cEm* em)
{
    if (!em || !leon() || em->r_no_0 != 1 || em->id == 0x18 || !worn(em)) {
        return false;
    }
    FREE_EM10* w = EM10_WK(em);
    if (w->pCore || w->pParasite || (w->Be_flg & 0x80)) {
        return false;
    }
    if (pPL->r_no_0 != 0 || pPL->r_no_1 > 6 || fabsf(em->pos.y - pPL->pos.y) > 600.0f) {
        return false;
    }
    const f32 dx = em->pos.x - pPL->pos.x, dz = em->pos.z - pPL->pos.z;
    if (dx * dx + dz * dz > kLowReach * kLowReach || fabsf(wrapAngle(atan2f(dx, dz) - pPL->ang.y)) > kLowCone) {
        return false;
    }
    int c[kMax];
    return candidates(0, c) > 0;
}

// Leon behind the Ganado and near: the angle from where the Ganado faces to Leon over kStealthBehind
bool behind(cEm* em, f32 reach)
{
    const f32 dx = pPL->pos.x - em->pos.x, dz = pPL->pos.z - em->pos.z;
    if (dx * dx + dz * dz > reach * reach || fabsf(em->pos.y - pPL->pos.y) > 600.0f) {
        return false;
    }
    return fabsf(wrapAngle(atan2f(dx, dz) - em->ang.y)) > kStealthBehind;
}

// an unaware Ganado (alive, his normal life, has not found Leon); `kill`: and a stealth kill for him in the pack
bool stealthReady(cEm* em, bool kill)
{
    if (!em || !leon() || em->hp <= 0 || em->r_no_0 != 1 || em->id == 0x18) {
        return false;
    }
    FREE_EM10* w = EM10_WK(em);
    if (w->Be_flg & 0x100) {
        return false;  // he has found Leon (the sight check stops)
    }
    if (!kill) {
        return true;
    }
    if (w->pCore || w->pParasite || (w->Be_flg & 0x80)) {
        return false;  // HUNK's rule
    }
    int c[kMax];
    if (candidates(4, c) > 0) {
        return true;
    }
    if (!(gSaid & (1 << 9))) {
        gSaid |= 1 << 9;
        re4_log("finisher: no stealth kills in the finishers pack (RE9 Finishers v18 or later has them)");
    }
    return false;
}

}  // namespace

extern "C" {

// Patch 0931 (em10.cpp em10SomebodyDamageNowCk): 1 when `hurt` is the stealth kill's Ganado and `watcher` does not
// see him (outside his 60 degrees or beyond 10 m): the game's other rule, anyone within 3 m, is left out for him
int re4_stealth_quiet(void* hurt, void* watcher)
{
    cEm* e = (cEm*) hurt;
    cEm* w = (cEm*) watcher;
    if (!e || !w || e != gVictim) {
        return 0;
    }
    const f32 dx = e->pos.x - w->pos.x, dz = e->pos.z - w->pos.z;
    const bool sees = dx * dx + dz * dz < kNoticeFar * kNoticeFar
        && fabsf(wrapAngle(atan2f(dx, dz) - w->ang.y)) < kSightCone;
    if (sees) {
        static void* said;
        if (said != w) {
            said = w;
            re4_log("finisher: Ganado id 0x%x saw the stealth kill (%.0f mm away)", (unsigned) w->id,
                    (double) sqrtf(dx * dx + dz * dz));
        }
    }
    return sees ? 0 : 1;
}

// runtime/music.cpp: the stealth kill's Ganado (no battle for him)
int re4_stealth_victim(void* character)
{
    return character && character == (void*) gVictim ? 1 : 0;
}

// Patch 0931 (em10.cpp em10_R0_Move, every frame of a Ganado's normal life): the stealth kill's prompt
void re4_stealth_prompt(void* p)
{
    cEm* em = (cEm*) p;
    hook();
    if (em && leon() && em->hp > 0 && em->r_no_0 == 1 && (EM10_WK(em)->Be_flg & 0x100) && behind(em, kStealthReach)) {
        // diagnostics: a Ganado near behind Leon who has found him (what found him: the lines before in the log)
        static void* last;
        static unsigned n;
        if (last != em && n < 20) {
            last = em;
            n++;
            re4_log("finisher: no stealth kill: Ganado id 0x%x behind %.0f mm has found Leon already (Be_flg 0x%x)",
                    (unsigned) em->id, (double) sqrtf(em->l_pl), (unsigned) EM10_WK(em)->Be_flg);
        }
    }
    if (bossReady(em)) {
        static u32 told;
        if (told != em->guid) {
            told = em->guid;
            re4_log("finisher: offered on the strong Ganado id 0x%x type %d, %d of %d left", (unsigned) em->id, (int) em->type,
                    (int) em->hp, (int) em->hp_max);
        }
        ActBtn.set(ACT_EXECUTE, 0xB, (void*) bossAction, em, ACTCTR_WEP_SET_IGNORE, DISP_A_NORMAL, ACT_FUNC_NORMAL, 0);
        return;
    }
    if (kLowPrompt && lowReady(em)) {
        static void* told;
        if (told != em) {
            told = em;
            re4_log("finisher: offered on the Ganado id 0x%x worn down to %d of %d (%.0f mm)", (unsigned) em->id,
                    (int) em->hp, (int) em->hp_max, (double) sqrtf(em->l_pl));
        }
        ActBtn.set(ACT_EXECUTE, 0xB, (void*) lowAction, em, ACTCTR_WEP_SET_IGNORE, DISP_A_NORMAL, ACT_FUNC_NORMAL, 0);
        return;
    }
    if (!stealthReady(em, true) || pPL->r_no_0 != 0 || pPL->r_no_1 > 4 || pPL->isKamae()) {
        return;
    }
    if (!behind(em, kStealthReach)) {
        return;
    }
    const f32 dx = em->pos.x - pPL->pos.x, dz = em->pos.z - pPL->pos.z;
    if (fabsf(wrapAngle(atan2f(dx, dz) - pPL->ang.y)) > kGroundCone) {
        return;
    }
    if (!(gSaid & (1 << 8))) {
        gSaid |= 1 << 8;
        re4_log("finisher: stealth kill offered (Ganado id 0x%x, %.0f mm)", (unsigned) em->id,
                (double) sqrtf(dx * dx + dz * dz));
    }
    ActBtn.set(ACT_EXECUTE, 0xB, (void*) stealthAction, em, ACTCTR_WEP_SET_IGNORE, DISP_A_NORMAL, ACT_FUNC_NORMAL, 0);
}

// Patch 0931 (em10.cpp em10FindCk): 1 when Leon walks behind a Ganado who has not found him and a stealth kill is
// there for him: the sight check's "very near" (3.5 m) and footstep (5 m) rules let him come; running he is heard
//
// (Mods, 19.11.2026, device video: "the villagers do not let themselves be surprised") whenever Leon walks outside the
// Ganado's sight cone (the game's 60 degrees, FREE_EM10 Pl_rot), not only behind him, and without a stealth kill in the
// pack as well: he is found by sight, by shots and by the others' cries as in the game, not by coming near
int re4_stealth_unheard(void* p)
{
    cEm* em = (cEm*) p;
    hook();
    if (!stealthReady(em, false) || !gLeonKnown) {
        return 0;
    }
    // (Nachtrag, device video 19.11.2026 11:40: FREE_EM10 Pl_rot is the angle to the next point of his route towards
    // Leon, which can lie ahead of him with Leon behind: the angle straight from where he faces to Leon; walking,
    // not running: the remake movement's walk may be faster than the game's)
    const f32 dx = pPL->pos.x - em->pos.x, dz = pPL->pos.z - em->pos.z;
    const f32 off = fabsf(wrapAngle(atan2f(dx, dz) - em->ang.y));
    // (Mods, 03.12.2026, crouching: "para complementar el sistema de sigilo") crouched he is unseen beyond
    // kCrouchSeen in front of a Ganado too, and heard only by the game's own rules within it
    const bool crouched = re4_move_crouched() != 0;
    const bool quiet = pPL->r_no_1 != 3 && gLeonStep <= kQuietStep;
    const bool aside = off >= kSightCone || (crouched && dx * dx + dz * dz > kCrouchSeen * kCrouchSeen);
    static unsigned said;
    if ((!quiet || !aside) && em->l_pl < 12250000.0f && said++ % 30 == 0) {
        re4_log("finisher: Ganado id 0x%x hears Leon near (%s: step %.0f mm, routine %d, %.0f degrees off his sight)",
                (unsigned) em->id, quiet ? "in his sight cone" : "too fast", (double) gLeonStep, (int) pPL->r_no_1,
                (double) (off * 57.29578f));
    }
    return quiet && aside ? 1 : 0;
}

}  // extern "C"
