// The plaga dogs (id 0x22, em22: the game's Colmillos) at the story's start and against the mods' Leon (DevJunior, 25.12.2026: "agrega
// algunos perros al inicio, pero moldeados a la nueva movilidad"). Compiled with the game's flags into libre4_main. Part of the "Enemy
// challenge" (challenge.cpp: 0 original, 1 normal, 2 hard, 3 nightmare): with Original nothing here changes the game. The dogs and
// their files are the player's own disc's (em/em22); patches 1038 (r100.cpp: their files read with the room's) and 1039 (em22.cpp).
//
// r100: once the first house is over (the room's flag 10) and Leon is on his way from it, 2 / 3 / 4 of them come one after the other
// from places on the room's route he does not see, 11 to 26 m away. Once all are dead the room keeps it (kDone, saved with the game);
// before that the living ones come again with the room. These have no tentacles: that is the night's surprise.
//
// Two players (DevJunior, the same evening: "¿no se pueden sincronizar?"): the dogs go over the net as the villagers do (netplay.cpp), so
// each of r100's has a number both devices take alike, an empty entry of the room's list from the end. The host brings them, one more
// than for one player, once either Leon is on his way; the other device makes them as it hears of them (re4_dog_made).
//
// Everywhere: they keep up with a Leon who dodges, rolls and strikes. The growl is shorter and goes on when he looks away, they jump
// more often (never two at once, never at one who is held, hurt or in a move with an enemy), side-step an aim sooner and come back sooner
// after a miss. In return: a jump into a dodge is a perfect dodge, the knife key turns a jump aside (parry.cpp), and out of the bite
// the knife key within a second or a quick mash frees him early.
#include "types.h"
#include "global.h"
#include "main.h"
#include "main_mem.h"
#include "ctrl.h"
#include "em.h"
#include "em_set.h"
#include "em22.h"
#include "read.h"
#include "player.h"
#include "pl_sub.h"
#include "joy.h"
#include "flag_rsf.h"
#include "math_sub_decl.h"

#include <math.h>
#include <string.h>

extern "C" unsigned re4_pad_frame(void);  // the frame counter

extern "C" void re4_log(const char* fmt, ...);
extern "C" int re4_challenge_level(void);  // challenge.cpp
extern "C" int re4_plays_as_leon(void);    // cheats.cpp
extern "C" int re4_net_dogs(Vec* other);   // netplay.cpp
extern "C" int re4_route_place(const Vec* from, unsigned seed, f32 nearest, f32 farthest, Vec* out);  // enemy_random.cpp
extern "C" int re4_parry_hit(Vec* pos);
extern "C" void re4_dodge_through(const Vec* pos, f32 radius);
extern "C" int re4_dodge_active(void);
extern cPlayer* pPL;
extern GLOBAL_WK* pG;

namespace {

const int kLevels = 4, kDogs = 5;
const f32 kOther = 9000.0f;  // mm from the other player at least
const int kMany[kLevels] = {0, 2, 3, 4};
const s16 kLife[kLevels] = {600, 300, 400, 500};
const int kDone = 27;  // r100's own flags are 0..15
const f32 kHouseX = -77630.0f, kHouseZ = -36500.0f, kFromHouse = 20000.0f;
const f32 kNear = 11000.0f, kFar = 26000.0f, kSeen = 18000.0f;
const u32 kRoomLeft = 5u << 20;  // bytes the room keeps for its events after the dogs' files

const int kShy[kLevels] = {4, 3, 2, 1};            // of ten: the jumps he thinks better of
const int kBetween[kLevels] = {0, 40, 28, 18};     // frames from one dog's jump to another's
const int kGrowl[kLevels] = {100, 70, 55, 40};     // percent of the game's time
const int kAimed[kLevels] = {15, 11, 8, 5};        // frames in his sights before the side-step
const int kRest[kLevels] = {100, 70, 55, 40};      // percent of the way off after a miss

unsigned gFrame, gLeapAt;
const void* gLeaper;
bool gLoaded;
u16 gRoom = 0xFFFF;
struct Wave {
    int came, wait, tries;
    bool on, over, told;
    int no[kDogs];  // their numbers in the room's list, once and for all as the wave begins
};
Wave gWave;

// the dog that bites, and for how many frames (em22_R1_JumpAtkHit)
const void* gBiter;
int gBite;

bool story() { return pG && (pG->pl_type == 0 || re4_plays_as_leon()) && pG->pl_type != 1; }

bool busy()
{
    return pPL->r_no_0 == 1 || pPL->dmg.isDamage() || StaFlagChk(pG, STA_PL_EM_ACTION) || StaFlagChk(pG, STA_PL_CATCHED);
}

// what is free behind everything in the room's heap
u32 freeBehind()
{
    const int h = MemGetCurrentHeap();
    const u32 end = (u32) (size_t) MemGetHeapEndAddr(h), used = MemCheckHeapEnd(h);
    return used && end > used ? end - used : 0;
}

bool inPicture(const Vec& at)
{
    Vec p = at, scr;
    p.y += 500.0f;
    return GetScreenPos(&p, &scr) && scr.x > -20.0f && scr.x < 532.0f && scr.y > -20.0f && scr.y < 468.0f;
}

// the number of the n-th dog: the list's empty entries from the end, then, where the discs' list has too few (device report
// 25.12.2026: none came, "all of them are dead" at once), another room's that nothing ever sets (not alive, not of this stage's
// story: the furthest from the front first); -1 none
int numberOf(int n)
{
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 254; i >= 0; i--) {
            const EM_LIST& e = pG->Em_list[i];
            if ((pass == 0 ? e.id == 0 : e.id != 0 && !(e.be_flag & 1) && e.room != pG->room_id) && n-- == 0) {
                return i;
            }
        }
    }
    return -1;
}

bool deadOf(int no)
{
    return pG->em_list_no >= 0 && pG->em_list_no < 12 && (pG->Em_flg[pG->em_list_no][no >> 5] & 0x80000000u >> (no & 31)) != 0;
}

bool here(int no)
{
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        if (m->id == 0x22 && m->emset_no == no && m->hp > 0) {
            return true;
        }
    }
    return false;
}

cEm* make(int lv, int no, const Vec& at)
{
    EM_LIST d;
    memset(&d, 0, sizeof(d));
    d.id = 0x22;
    d.hp = kLife[lv];
    d.Guard_r = 60;
    d.flag = 1;  // he has noticed Leon
    d.pos[0] = (s16) (at.x / 10.0f), d.pos[1] = (s16) (at.y / 10.0f), d.pos[2] = (s16) (at.z / 10.0f);
    d.rot[1] = (s16) (atan2f(pPL->pos.x - at.x, pPL->pos.z - at.z) * 16384.0f / PI);
    cEm* em = EmSetEvent(&d);
    if (!em || em == errEm) {
        return 0;
    }
    em->emset_no = (u8) no;
    return em;
}

bool bring(int lv, int no, const Vec* other)
{
    Vec at;
    if (!re4_route_place(&pPL->pos, gFrame * 31u + (unsigned) gWave.tries, kNear, kFar, &at)) {
        return 0;
    }
    const f32 dx = pPL->pos.x - at.x, dz = pPL->pos.z - at.z;
    if (inPicture(at) && dx * dx + dz * dz < kSeen * kSeen) {
        return false;
    }
    if (other && (other->x - at.x) * (other->x - at.x) + (other->z - at.z) * (other->z - at.z) < kOther * kOther) {
        return false;
    }
    if (!make(lv, no, at)) {
        return false;
    }
    re4_log("dogs: number %d comes, %.0f mm away", no, (double) sqrtf(dx * dx + dz * dz));
    return true;
}

bool onTheWay(const Vec& at)
{
    const f32 dx = at.x - kHouseX, dz = at.z - kHouseZ;
    return dx * dx + dz * dz > kFromHouse * kFromHouse;
}

int share(int frames, const int* percent) { return frames * percent[re4_challenge_level()] / 100; }

}  // namespace

extern "C" {

// Patch 1038 (r100.cpp R100Init, in the room's task): the dogs' files with the room's
void re4_dogs_load(void)
{
    gLoaded = false;
    memset(&gWave, 0, sizeof(gWave));
    if (re4_challenge_level() <= 0 || !story() || pG->room_id != 0x100 || RsfCheck(pG->room_id, kDone)) {
        return;
    }
    const u32 before = freeBehind();
    if (before < kRoomLeft + (3u << 20)) {
        re4_log("dogs: no room for their files (%u KB free)", (unsigned) (before >> 10));
        return;
    }
    gLoaded = EmReadSearch(0x22, 0, 0) != 0;
    re4_log("dogs: %s, %u KB free before, %u KB after", gLoaded ? "their files are here" : "their files cannot be read", (unsigned) (before >> 10),
            (unsigned) (freeBehind() >> 10));
}

// free_move.cpp re4_player_after_routine, once a frame after Leon's routine
void re4_dogs_step(void)
{
    gFrame++;
    if (!pG || !pPL || pG->Rno0 != 3) {
        return;
    }
    if (gRoom != pG->room_id) {
        gRoom = pG->room_id;
        gLeaper = gBiter = 0;
    }
    const int lv = re4_challenge_level();
    Wave& w = gWave;
    if (!gLoaded || w.over || pG->room_id != 0x100 || lv <= 0 || StaFlagChk(pG, STA_EVENT)) {
        return;
    }
    Vec other;
    const int both = re4_net_dogs(&other);
    if (!w.on) {
        w.on = RsfCheck(pG->room_id, 10) && (onTheWay(pPL->pos) || (both && onTheWay(other)));
        w.wait = 90;
        return;
    }
    const int many = kMany[lv] + (both ? 1 : 0);
    if (!w.told) {
        w.told = true;
        for (int i = 0; i < kDogs; i++) {
            w.no[i] = numberOf(i);
        }
        int empty = 0, idle = 0;
        for (int i = 0; i < 255; i++) {
            empty += pG->Em_list[i].id == 0;
            idle += pG->Em_list[i].id != 0 && !(pG->Em_list[i].be_flag & 1);
        }
        re4_log("dogs: %d of them on the way, the first number %d (dead before: %d); list %d: %d empty entries, %d not set", many, w.no[0],
                w.no[0] >= 0 && deadOf(w.no[0]), (int) pG->em_list_no, empty, idle);
    }
    if (w.came < many && both != 2) {
        const int no = w.no[w.came];
        if (no < 0 || deadOf(no) || here(no)) {  // dead before, or the other player had him already
            w.came++;
            return;
        }
        if (w.wait > 0) {
            w.wait--;
            return;
        }
        w.wait = 4;
        if (busy()) {
            return;
        }
        if (bring(lv, no, both ? &other : 0)) {
            w.came++;
            w.wait = 75;
            w.tries = 0;
        } else if (++w.tries > 400) {
            re4_log("dogs: no place for another one here");
            w.came = kDogs;
        }
        return;
    }
    int dead = 0;
    for (int i = 0; i < many; i++) {
        const int no = w.no[i];
        if (no >= 0 && here(no)) {
            return;
        }
        dead += no >= 0 && deadOf(no);
    }
    if (both == 2 && dead < many) {
        return;  // (the host may still bring some)
    }
    w.over = true;
    if (dead == 0) {
        re4_log("dogs: none came");  // (not kept: they may another time)
        return;
    }
    RsfSet(pG->room_id, kDone);
    re4_log("dogs: all of them are dead");
}

// netplay.cpp: the other device has the dog `no` there, this one has none: 1 made
int re4_dog_made(int no, const float* at)
{
    const int lv = re4_challenge_level();
    if (!gLoaded || lv <= 0 || pG->room_id != 0x100 || no < 0 || no > 254 || deadOf(no)) {
        return 0;
    }
    const Vec pos = {at[0], at[1], at[2]};
    return make(lv, no, pos) != 0;
}

// ---- patch 1039, em22.cpp ----

// Run: he jumps when a throw of ten is above this (10: not now)
int re4_dog_shy(void* em)
{
    const int lv = re4_challenge_level();
    if (lv <= 0) {
        return kShy[0];
    }
    return busy() || (gLeaper && gLeaper != em && gFrame - gLeapAt < (unsigned) kBetween[lv]) ? 10 : kShy[lv];
}

// Run: whether he may jump from outside the picture (hard and nightmare; his snarl tells of it)
int re4_dog_blind(void) { return re4_challenge_level() >= 2; }

// JumpAtk begins
void re4_dog_leaps(void* em) { gLeaper = em, gLeapAt = gFrame, gBiter = 0; }

int re4_dog_growl(int frames) { return share(frames, kGrowl); }
int re4_dog_rest(int frames) { return share(frames, kRest); }
int re4_dog_aimed(void) { return kAimed[re4_challenge_level()]; }

// Threat: his patience also runs out when Leon does not look at him
int re4_dog_bold(void) { return re4_challenge_level() > 0; }

// r100's: no tentacles
int re4_dog_plain(void) { return pG && pG->room_id == 0x100; }

// Threat, Leon close before him: the tentacles' routine 0xF, or for a plain one the jump (0xD) or, where another is at it, the side-step
int re4_dog_close(void* em)
{
    if (!re4_dog_plain()) {
        return 0xF;
    }
    return re4_dog_shy(em) >= 10 ? 0xC : ((cEm*) em)->l_pl < 16000000.0f ? 0xD : 8;
}

// JumpAtk on its hit frames, Leon in reach (`checked`: nothing between them): 1 when he turned it aside
int re4_dog_meets(void* p, int checked)
{
    cEm* em = (cEm*) p;
    if (!checked) {  // Leon unhurt just now: a dodge?
        if (re4_dodge_active()) {
            Vec at = em->pos;
            at.y += 700.0f;
            re4_dodge_through(&at, 500.0f);
        }
        return 0;
    }
    Vec at = em->pos;
    if (!re4_parry_hit(&at)) {
        return 0;
    }
    em->dmg.m_PosFrom = pPL->pos;
    em->setRno(2, 1, 0, 0);
    re4_log("dogs: a jump turned aside");
    return 1;
}

// JumpAtkHit, every frame of the bite: 1 when he is free now
int re4_dog_shaken(void* em)
{
    if (gBiter != em) {
        gBiter = em;
        gBite = 0;
    }
    gBite++;
    if (re4_challenge_level() <= 0 || !re4_plays_as_leon() || (s16) pG->pl_life <= 1) {
        return 0;
    }
    const bool knife = gBite <= 30 && ((Key.trg & 0x800) || (Joy[0].trg & 0x40));
    if (!knife && (u32) PlGachaGet() < 14) {
        return 0;
    }
    gBiter = 0;
    re4_log("dogs: out of the bite after %d frames (%s)", gBite, knife ? "the knife key" : "the mash");
    return 1;
}

// em22CamMove (patch 1045), the picture of the bite (DevJunior, 26.12.2026, video 131304: "la cámara de lobos a veces te deja
// vendido"): the game's lies on the ground by Leon's feet and turns with him, for the bite and a second and a half after it, so
// nobody sees who else comes. Here it stays behind him the way the player looked, above him and far enough back to see round him.
static Vec gLook;            // the way he looked when it began (level, length 1)
static unsigned gLookAt;     // the last frame of it
static const f32 kBack = 2500.0f, kUp = 1750.0f, kAside = 380.0f, kEyes = 850.0f;

void re4_dog_place(const Vec* leon, const Vec* way, Vec* cam, Vec* target)
{
    cam->x = leon->x - way->x * kBack - way->z * kAside;
    cam->y = leon->y + kUp;
    cam->z = leon->z - way->z * kBack + way->x * kAside;
    target->x = leon->x - way->z * kAside * 0.5f;
    target->y = leon->y + kEyes;
    target->z = leon->z + way->x * kAside * 0.5f;
}

void re4_dog_camera(Vec* cam, Vec* target)
{
    const unsigned now = re4_pad_frame();
    if (now - gLookAt > 3) {
        const CAMERA& c = pG->Camera;
        f32 x = c.param.Target.x - c.param.Campos.x, z = c.param.Target.z - c.param.Campos.z;
        const f32 n = sqrtf(x * x + z * z);
        if (n < 1.0f) {
            x = sinf(pPL->ang.y), z = cosf(pPL->ang.y);
        } else {
            x /= n, z /= n;
        }
        gLook.x = x, gLook.y = 0.0f, gLook.z = z;
    }
    gLookAt = now;
    re4_dog_place(&pPL->pos, &gLook, cam, target);
}

// the frames the picture stays after the bite (45 in the game)
int re4_dog_after(void) { return 8; }

// fists.cpp: a blow at `at` with a dog there: as low as he is
void re4_dog_low(Vec* at)
{
    f32 best = 1100.0f * 1100.0f;
    const f32 y = at->y;
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        const f32 dx = m->pos.x - at->x, dz = m->pos.z - at->z, d = dx * dx + dz * dz;
        if ((m->id == 0x22 || m->id == 0x21) && m->hp > 0 && d < best && fabsf(m->pos.y - pPL->pos.y) < 900.0f) {
            best = d;
            at->y = y < m->pos.y + 550.0f ? y : m->pos.y + 550.0f;
        }
    }
}

// runtime-test: 0 right
int re4_dogs_test(void)
{
    int bad = 0;
    for (int lv = 1; lv < kLevels; lv++) {
        bad |= kMany[lv] >= kDogs || kShy[lv] >= kShy[lv - 1] || kGrowl[lv] >= kGrowl[lv - 1] || kAimed[lv] >= kAimed[lv - 1] ? 1 : 0;
    }
    const f32 yaw = 2.1f;
    bad |= fabsf((f32) (s16) (yaw * 16384.0f / PI) * PI / 16384.0f - yaw) > 0.001f ? 2 : 0;
    {   // the bite's picture: behind him, above him, he in the middle of it, whichever way
        for (int i = 0; i < 8; i++) {
            const f32 a = i * PI / 4.0f;
            const Vec leon = {1000.0f, 50.0f, -3000.0f}, way = {sinf(a), 0.0f, cosf(a)};
            Vec cam, at;
            re4_dog_place(&leon, &way, &cam, &at);
            const f32 behind = (leon.x - cam.x) * way.x + (leon.z - cam.z) * way.z;
            const f32 off = fabsf((leon.x - at.x) * way.z - (leon.z - at.z) * way.x);
            bad |= behind < 2000.0f || cam.y - leon.y < 1400.0f || off > 250.0f || at.y >= cam.y ? 4 : 0;
        }
    }
    re4_log("dogs: %d normal, %d hard, %d nightmare%s", kMany[1], kMany[2], kMany[3], bad ? ": WRONG" : "");
    return bad;
}

}  // extern "C"
