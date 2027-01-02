// The Ganados' hit reactions of the 2023 remake (wish of DevJunior, 15.11.2026: "the Ganados' animations": damage to the
// head, body, arms and legs). Compiled with the game's flags into libre4_main (re4_gamehooks_obj). The app's "Remake
// reactions" (the third aim word's bit 15, on by default) switches them; they need a mod pack's melee/react.dat
// (port/tools/re9_finisher_pack.py --react: the remake's chc0_damage_0th_com flinches, fitted to the Ganado's skeleton,
// at 1.5 times their speed and carried at most 1.6 m).
//
// Patch 0925 (em10.cpp Dm_Small, the flinch, where it sets the motion it chose by the hit zone) asks
// re4_react_motion: the remake's flinch of the same zone takes the motion's place. The game's choices stay where a
// motion carries the game's own logic: going down on the knees (0x51), the shield carriers, the chainsaw holders
// (Wep_type 4). The game's sequence holds the reaction's events (Free 1 the water splash, 2 "bent over": the kick /
// suplex prompt may come, 4 the early end, 0x80 down; and the voice's SE): a sequence made here puts each of its keys
// at the same share of the remake's motion, so the prompts and the end stay where the game had them.
// Side-specific flinches (an arm, a leg) are the remake's own left and right: the game's mirroring (Mot_attr 0x40)
// is taken off them; on the body's it stays (the game's variety).
//
// (Mods, 02.12.2026, DevJunior: "que todo se pueda arreglar y hacer desde la herramienta que tenemos del studio")
// react.dat is a library of named flinches, each with a default zone; the pack's melee/ganado.cfg (runtime/
// ganado_cfg.h; CubeEvil4 Studio writes it) says per zone which clips play, how often (the rest the game's own), at
// what pace and whether the body's may be mirrored; read again when it changes. Patch 0966 (em10.cpp Dm_Head, the
// head stagger) asks re4_react_head after the game chose its motion: the zones head_front / head_back.
//
// (Mods, 03.12.2026, DevJunior: "dale con los ganados por favor con su respectiva sección en la app studio") The
// Ganados' attacks: the library holds the remake's strikes too (zones attack_swing, attack_chainsaw; the row's hit
// frame at +6), patch 0969 (em10.cpp AxeAtk, C_SawAtk) asks re4_ganado_attack before the swing is set: a clip of the
// zone in the game's place, its sequence made so the game's blow (Free 1, where it checks the hit) starts on the
// clip's hit frame (re4ganado::makeAttackSequence). Only the plain weapon swing (motion 0x80: not the shield's, the
// bosses' or the special weapons') and the chainsaw's; tuned in CubeEvil4 Studio like the reactions.
#include "shop_file.h"
#include "types.h"
#include "global.h"
#include "main.h"
#include "dvd.h"
#include "re4_runtime.h"
#include "em.h"
#include "atari.h"
#include "player.h"
#include "quake.h"
#include "snd.h"
#include "em_sub.h"
#include "em10.h"
#include "motion.h"
#include "ganado_cfg.h"

#include <atomic>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" void* re4_mod_motions_place(int slot, unsigned long size, const char* what);  // runtime/mod_place.cpp
extern "C" unsigned re4_mod_try(void);  // runtime/mod_place.cpp: the number of the room, a pack not read is tried again in the next
extern "C" const char* re4_mod_react_path(void);  // runtime/dvd.cpp
extern "C" void* re4_react_clip(const char* name, int* last);
extern "C" unsigned re4_pad_frame(void);
extern "C" void re4_floor_stunned(void* em);       // runtime/finisher.cpp

extern "C" int re4_challenge_delay(void);  // runtime/challenge_foes.cpp
namespace {

using re4ganado::kZones;
using re4ganado::kClipsPerZone;
using re4ganado::kSeqMax;
const int kRows = 96;  // 64 before the attacks (03.12.2026)
const unsigned kMaxBytes = 0x300000;  // 1 MB before 02.12.2026 (the library: about 50 clips), 2 MB before the attacks
const int kSeqs = 64;      // sequences made at once (one per Ganado: his flinch, his walk; 24 before the walks)

struct Seq {
    const void* em;
    u16 data[2 + 2 * kSeqMax];
};

struct Row {
    u8* mot;
    u16 last;
    u16 hit;   // an attack's hit frame (its zone kFirstAttack..)
    u8 zone;
    u8 extra;  // the library's only: plays where the tuning names it (row flags bit 0)
    char name[re4ganado::kNameLen];
};

std::atomic<int> gOn(-1);  // the app's switch; -1 none sent yet (the PC: RE4_REMAKE_REACT, else on)
char gLoaded[1600];
u8* gPlace;
Row gRow[kRows];
int gRows;
int gCount;                       // the clips the zones play now
int gUse[kZones][kClipsPerZone];  // rows per zone
int gNum[kZones];
re4ganado::Tuning gTune;
char gCfgPath[1600];
long long gCfgStamp = -2;
unsigned gCfgCalls;
Seq gSeq[kSeqs];
int gNextSeq;
u32 gSeed = 0x6C8E9CF5u;
u32 gSaid;

u32 be32At(const u8* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

u16 be16At(const u8* p)
{
    return (u16) (p[0] << 8 | p[1]);
}

bool on()
{
    int v = gOn.load();
    if (v < 0) {
        const char* env = getenv("RE4_REMAKE_REACT");
        v = env ? atoi(env) != 0 : 1;
    }
    return v != 0;
}

// The zones' clips from the library and the tuning
void build()
{
    gCount = 0;
    memset(gNum, 0, sizeof(gNum));
    for (int z = 0; z < kZones; z++) {
        const re4ganado::Zone& t = gTune.zones[z];
        if (t.set && !t.on) {
            continue;
        }
        if (t.set && t.clipCount > 0) {
            for (int k = 0; k < t.clipCount; k++) {
                for (int r = 0; r < gRows; r++) {
                    if (strcmp(gRow[r].name, t.clips[k]) == 0 && gNum[z] < kClipsPerZone) {
                        gUse[z][gNum[z]++] = r;
                        break;
                    }
                }
            }
            if (gNum[z] < t.clipCount) {
                re4_log("react: %s: %d of its %d clips are not in react.dat", re4ganado::zoneName(z),
                        t.clipCount - gNum[z], t.clipCount);
            }
        } else {
            for (int r = 0; r < gRows && gNum[z] < kClipsPerZone; r++) {
                if (gRow[r].zone == z && !gRow[r].extra) {
                    gUse[z][gNum[z]++] = r;
                }
            }
        }
        gCount += gNum[z];
    }
}

// melee/ganado.cfg next to react.dat: read when the pack changes and again when the file does (looked at about
// twice a second while Ganados flinch)
void tuning(const char* react)
{
    char path[1600];
    path[0] = 0;
    if (*react) {
        snprintf(path, sizeof(path), "%s", react);
        char* slash = strrchr(path, '/');
        snprintf(slash ? slash + 1 : path, sizeof(path) - (size_t) (slash ? slash + 1 - path : 0), "ganado.cfg");
    }
    bool again = strcmp(path, gCfgPath) != 0;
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
    re4ganado::defaults(&gTune);
    FILE* f = stamp != -1 ? re4_mod_fopen(gCfgPath) : 0;
    if (f) {
        static char text[32 * 1024];
        const size_t n = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
        text[n] = 0;
        re4ganado::parse(text, (unsigned long) n, &gTune);
    }
    build();
    re4_log("react: the Ganados' tuning %s: %s, %d clips in play", gCfgPath, f ? "read" : "none (the defaults)", gCount);
}

unsigned gMissed;  // the room the archive could not be read in (re4_mod_try), 0: it was

void load()
{
    const char* path = re4_mod_react_path();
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
    gRows = 0;
    gCount = 0;
    memset(gNum, 0, sizeof(gNum));
    gCfgPath[0] = 0;  // the tuning read again for the new library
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
        gPlace = (u8*) re4_mod_motions_place(3, (unsigned long) size, "the Ganados' remake reactions (melee/react.dat)");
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
    const u32 n = ok && room >= 8 && memcmp(tab, "RCT1", 4) == 0 ? be32At(tab + 4) : 0;
    ok = ok && n >= 1 && n <= kRows && 8 + n * 8 <= room;
    // the clips' names after the rows (the library since 02.12.2026): "RCN1", then 32 bytes each
    const u8* names = ok && 8 + n * 8 + 4 + n * 32 <= room && memcmp(tab + 8 + n * 8, "RCN1", 4) == 0
                          ? tab + 8 + n * 8 + 4
                          : 0;
    for (u32 i = 0; ok && i < n; i++) {
        const u8* r = tab + 8 + i * 8;
        const u16 entry = be16At(r + 2), end = be16At(r + 4);  // its length as the table has it (the motion's own counts)
        // the motion's own length counts (a reaction cut in the Studio before it wrote the table too, 03.12.2026)
        ok = r[0] < kZones && entry && entry < count && end >= 2 && base[at[entry] + 2] &&
             be16At(base + at[entry]) >= 2 && be16At(base + at[entry]) < kSeqMax;
        if (ok) {
            Row& w = gRow[gRows++];
            w.mot = base + at[entry];
            w.last = be16At(base + at[entry]);
            w.hit = be16At(r + 6) < w.last ? be16At(r + 6) : (u16) (w.last / 2);
            w.zone = r[0];
            w.extra = r[1] & 1;
            if (names) {
                memcpy(w.name, names + i * 32, sizeof(w.name) - 1);
                w.name[sizeof(w.name) - 1] = 0;
            } else {
                snprintf(w.name, sizeof(w.name), "clip%u", (unsigned) i);
            }
        }
    }
    if (!ok) {
        gRows = 0;
        re4_log("react: %s is no archive of the Ganados' reactions (%ld bytes): the game's", path, size);
        return;
    }
    DvdHeader h;
    memset(&h, 0, sizeof(h));
    h.type = TRANS_MRAM;
    h.size = (u32) size;
    h.dest = (u32) (unsigned long) base;
    re4_formats_part_loaded("mods/react.drs", 0, 0, &h, (unsigned) (unsigned long) base);
    re4_log("react: %s: a library of %d of the remake's reactions%s", path, gRows, names ? " (named)" : "");
    tuning(path);
}

// The zone of re9_finisher_pack.py's REACTS for Dm_Small's hit type and its chosen motion; -1 the game's
int classOf(cEm* em, int type, void* m0)
{
    void* const kneel = PL_ARC_PTR(em->subArc, 0x51);
    if (m0 == kneel) {
        return -1;
    }
    const bool heavy = m0 == PL_ARC_PTR(em->subArc, 0x37);
    switch (type) {
    case 0:
        return 0;
    case 1:
        return 1;
    case 2:
        return 3;
    case 3:
        return 2;
    case 4:
        return 4;
    case 5:
        return heavy ? 6 : 5;
    case 6:
        return heavy ? 8 : 7;
    case 7:
        return 9;
    case 8:
        return 6;
    case 9:
        return 8;
    case 0xA:
        return 10;
    case 0xB:
        return 11;
    default:
        return -1;
    }
}

// The game's sequence knocks the Ganado down: a key with "down" (Free 0x80; em10.drs 0x38, 0x3A, 0x3C ... from the fall)
bool fallsDown(const u16* game)
{
    if (!game || game[0] < 1 || game[0] > 1024) {
        return false;
    }
    const SEQUENCE_DATA* in = (const SEQUENCE_DATA*) (game + 2);
    for (int j = 0; j < game[0]; j++) {
        if (in[j].Free & 0x80) {
            return true;
        }
    }
    return false;
}

// The remake's motion `last` frames long at `speed` with the game's sequence's events (`game`, 0 none) at the same
// shares of it (re4ganado::makeSequence)
u16* sequence(const void* em, const u16* game, int last, float speed)
{
    Seq* s = 0;
    for (Seq& q : gSeq) {
        if (q.em == em) {
            s = &q;
        }
    }
    if (!s) {
        s = &gSeq[gNextSeq];
        gNextSeq = (gNextSeq + 1) % kSeqs;
    }
    s->em = em;
    re4ganado::makeSequence(game, last, speed, s->data);
    return s->data;
}

// A clip of zone `z` for this hit (-1: the game's own: the zone off, empty, or the chance says so)
int pick(int z)
{
    if (z < 0 || z >= kZones || !gNum[z]) {
        return -1;
    }
    const re4ganado::Zone& t = gTune.zones[z];
    gSeed = gSeed * 1664525u + 1013904223u;
    if (t.chance < 1.0f && (float) ((gSeed >> 8) & 0xFFFF) >= t.chance * 65536.0f) {
        return -1;
    }
    gSeed = gSeed * 1664525u + 1013904223u;
    return gUse[z][(gSeed >> 16) % (u32) gNum[z]];
}

// (DevJunior, 09.12.2026: "yo me refería a la rodilla donde se toman la rodilla para así darle tiempo a la gente para
// realizar la ejecución de la pistola") the Ganados last hit in a leg (zones 5..8: they hold the knee, the kneeling
// finisher's prompt), for re4_knee_stun
struct LegHit {
    void* em;
    bool leg;
};
LegHit gLegHit[16];
unsigned gLegNext;

void noteLegHit(cEm* em, int zone)
{
    const bool leg = zone >= 5 && zone <= 8;
    for (LegHit& h : gLegHit) {
        if (h.em == em) {
            h.leg = leg;
            return;
        }
    }
    if (leg) {
        gLegHit[gLegNext++ % 16] = {em, true};
    }
}

bool legHit(cEm* em)
{
    for (const LegHit& h : gLegHit) {
        if (h.em == em) {
            return h.leg;
        }
    }
    return false;
}

bool skips(cEm* em)
{
    FREE_EM10* w = EM10_WK(em);
    return w->pShield || w->Wep_type == 4;  // 4: the chainsaw (em10WeaponInit, flag 0x10000000)
}

}  // namespace

extern "C" {

// mod_preload.cpp: read now if it is not yet; 1 there, 0 no pack has one, -1 it could not be read (tried again)
int re4_react_preload(void)
{
    load();
    return gMissed ? -1 : gRows > 0;
}

void re4_react_set(int v)
{
    v = v ? 1 : 0;
    if (gOn.exchange(v) != v) {
        re4_log("react: the remake's reactions %s (a mod pack's melee/react.dat)", v ? "on" : "off");
    }
}

// Patch 0925 (em10.cpp Dm_Small, before it sets the flinch it chose): the remake's of the same zone in its place
void re4_react_motion(void* p, int type, void** m0, void** m1, int* flag)
{
    cEm* em = (cEm*) p;
    if (em) {
        noteLegHit(em, classOf(em, type, *m0));  // the knee's stun (re4_knee_stun), with or without the remake's
    }
    if (!em || !on()) {
        return;
    }
    load();
    if (!gCount || skips(em)) {
        return;
    }
    const int c = classOf(em, type, *m0);
    if (c < 0 || !gNum[c]) {
        return;
    }
    // (DevJunior, 18.12.2026, report zombisincolumna and pictures: a Ganado shot in the leg walked on folded at the
    // waist, the game taking him for down: DownWakeWait 1/0x1E while he stood) a leg hit stays the game's (its kneel and
    // knee hold, which the game's logic and the kneeling finisher's prompt follow)
    if (c >= 5 && c <= 8) {
        if (!(gSaid & (1u << 29))) {
            gSaid |= 1u << 29;
            re4_log("react: hit in a leg: the game's own (the remake's flinches left him folded over)");
        }
        return;
    }
    // (Mods, 19.11.2026) a hit that knocks the Ganado down stays the game's: its sequence says "down" (Free 0x80) from
    // the fall on, and Dm_Small then puts him into DownWakeWait (lying, IK off). With the remake's flinch in its place
    // he stood while the game took him for lying (DevJunior's report: hands gone wrong on a hit, bodies left on the
    // floor with the legs up after a blow on the ground, not fading)
    // (DevJunior, 18.12.2026, video 129425: a Ganado on the ground, hit by the ground blow, lay folded with his legs in
    // the air) a hit on a Ganado already lying (his hips low) stays the game's: the remake's flinches are standing ones
    if (const cParts* hip = em->getPartsPtr(0)) {
        if (hip->world.y - em->pos.y < 450.0f) {
            if (!(gSaid & (1u << 30))) {
                gSaid |= 1u << 30;
                re4_log("react: a hit on a Ganado lying on the ground: the game's own");
            }
            return;
        }
    }
    if (fallsDown((const u16*) *m1)) {
        if (!(gSaid & (1u << (16 + c)))) {
            gSaid |= 1u << (16 + c);
            re4_log("react: hit type %d: the game's own (a fall)", type);
        }
        return;
    }
    const int r = pick(c);
    if (r < 0) {
        return;
    }
    const re4ganado::Zone& t = gTune.zones[c];
    *m1 = sequence(em, (const u16*) *m1, gRow[r].last, t.speed);
    *m0 = gRow[r].mot;
    if ((c != 0 && c != 9) || !t.mirror) {
        *flag &= ~0x40;  // an arm's or a leg's own side (the body's: the game's variety unless the tuning says no)
    }
    if (!(gSaid & (1u << c))) {
        gSaid |= 1u << c;
        re4_log("react: hit type %d: %s, the remake's %s (%d frames, pace %.0f %%)", type, re4ganado::zoneName(c),
                gRow[r].name, (int) gRow[r].last, (double) (t.speed * 100.0f));
    }
}

// Patch 0978 (em10.cpp Dm_Small, each frame before the flinch's motion moves; DevJunior, 09.12.2026: "que los zombies
// aturdidos de la rodilla duren un poco más aturdidos"): the knee's stun (motion 0x51, `knee`, or the flinch of a leg
// hit: he holds his knee) once it is bent over (its sequence's "bent over" key set Be_flg 0x40000000: the kick's / the
// finisher's prompt may come) stays there kKneeHold frames longer: he sways on his knee at the game's pace (kKneeSwing
// frames on, as many back, twice), then the flinch goes on. Until 10.12.2026 the stun played at 30 % (Seq_speed 0.3)
// and the speed was set back only here: a Ganado kicked, shot into another routine or killed during it kept 30 % for
// every motion after (DevJunior, the video of 10.12.2026: "a veces los aldeanos se ponen en cámara lenta o se bugean así
// y no pueden desaparecer"; "nada más pedí una extensión de tiempo ... todo lo demás debería ser igual"). Now his
// Seq_speed is never touched: the sway moves his sequence's frame back before MotionMove adds its own step
namespace {
const int kKneeSwing = 8;
const int kKneeHold = 4 * kKneeSwing;  // net 0 frames of the flinch: about a second longer at 30 fps
struct KneeStun {
    void* em;
    int left;
    f32 last;  // his sequence's frame last time (lower than the sway can take it: a new stun)
};
KneeStun gKnee[16];
unsigned gKneeSaid;
}  // namespace

void re4_knee_stun(void* p, int knee)
{
    cEm* em = (cEm*) p;
    if (!em) {
        return;
    }
    KneeStun* k = 0;
    for (KneeStun& s : gKnee) {
        if (s.em == em) {
            k = &s;
        }
    }
    // the knee: the game's kneel (0x51) or any flinch of a leg hit (the remake's hold of the knee, the game's), once
    // its prompt may come
    const bool down = (knee || legHit(em)) && (EM10_WK(em)->Be_flg & 0x40000000);
    if (!down) {
        if (k) {
            k->em = 0;
        }
        return;
    }
    if (!k) {
        for (KneeStun& s : gKnee) {
            if (!s.em) {
                k = &s;
                break;
            }
        }
        if (!k) {
            // all taken (Ganados that left the flinch elsewhere): the oldest place is free again, nothing of his changed
            k = &gKnee[0];
        }
        k->em = em;
        k->left = kKneeHold;
        k->last = em->Motion.Seq_frame;
        if (gKneeSaid < 4) {
            gKneeSaid++;
            re4_log("react: a Ganado holding his knee: %d frames longer, swaying at the game's pace", kKneeHold);
        }
    }
    const f32 step = pG->Speed > 0.0f ? pG->Speed : 1.0f;
    if (em->Motion.Seq_frame + 2.0f * step + 1.0f < k->last) {
        k->left = kKneeHold;  // the same Ganado on his knee again (a new flinch from its start)
    }
    if (k->left > 0) {
        const int at = kKneeHold - k->left;
        k->left--;
        if ((at / kKneeSwing) & 1) {
            // back: MotionMove adds one step, two taken off here
            const f32 f = em->Motion.Seq_frame - 2.0f * step;
            em->Motion.Seq_frame = f < 0.0f ? 0.0f : f;
        }
    }
    k->last = em->Motion.Seq_frame;
}

// Patch 0966 (em10.cpp Dm_Head, after the game set its head stagger; `front`: the shot came from his front): the
// remake's head_front / head_back in its place, with the game's events at the same shares
void re4_react_head(void* p, int front, int flag)
{
    cEm* em = (cEm*) p;
    if (!em || !on()) {
        return;
    }
    load();
    if (!gCount || skips(em)) {
        return;
    }
    const int z = front ? 12 : 13;
    const int r = pick(z);
    if (r < 0) {
        return;
    }
    const re4ganado::Zone& t = gTune.zones[z];
    const SEQUENCE_DATA* top = em->Motion.pSeq_top;
    const u16* game = top ? (const u16*) top - 2 : 0;
    u16* seq = sequence(em, game, gRow[r].last, t.speed);
    MotionSetCore(em, &em->Motion, gRow[r].mot, seq, 6, t.mirror ? flag : flag & ~0x40, 0);
    if (!(gSaid & (1u << z))) {
        gSaid |= 1u << z;
        re4_log("react: the head stagger (%s): the remake's %s (%d frames, pace %.0f %%)", re4ganado::zoneName(z),
                gRow[r].name, (int) gRow[r].last, (double) (t.speed * 100.0f));
    }
}

// The sequence made for this Ganado (his own, else the oldest)
u16* seqOf(const cEm* em)
{
    for (Seq& q : gSeq) {
        if (q.em == em) {
            return q.data;
        }
    }
    Seq& q = gSeq[gNextSeq];
    gNextSeq = (gNextSeq + 1) % kSeqs;
    q.em = em;
    return q.data;
}

// (DevJunior, 23.12.2026: "retocar los ataques de los ganados para que tengan mejores animaciones ... los hacen vulnerables y poco
// predecibles para hacer parry o esquive ya que el arma la ponen atacando como si tuvieran cuchillo todos") The three clips the swing
// drew from are the 2023 game's for a dagger: the hand goes back low behind the hip, out of Leon's sight, and stabs. Now each tool
// has strikes of its own out of the same library, the tool up where he sees it, the blow soon after it (ganado_cfg.h), and
// soon free again: the hatchet down from over the head, the sickle across from the side, the torch and the clubs from the shoulder.
// Clips and frames: port/tools/ganado_strikes.py. A ganado.cfg with clips or a pace of its own for the zone
// (CubeEvil4 Studio), or a library without them: as before.
struct Tool {
    u8 kind;
    re4ganado::Strike strikes[2];
};
const re4ganado::Strike kOver = {"tool_over", 0, 25, 29};      // both arms up, down before him
const re4ganado::Strike kChop = {"tool_chop", 0, 21, 25};      // one hand far over the head, down to the floor
const re4ganado::Strike kSide = {"tool_side", 0, 27, 31};      // from the shoulder, level
const re4ganado::Strike kAcross = {"tool_across", 0, 19, 24};  // from his other side, level
const Tool kTools[] = {{2, {kOver, kChop}}, {3, {kAcross, kSide}}, {5, {kSide, kOver}}, {7, {kSide, kOver}},
                       {0xA, {kSide, kOver}}, {0x10, {kOver, kSide}}};

bool weaponStrike(cEm* em, int z, const u16* game, void** m0, void** m1)
{
    const re4ganado::Zone& t = gTune.zones[z];
    if (z != re4ganado::kFirstAttack || (t.set && (t.clipCount > 0 || t.speed != 1.0f || t.chance < 1.0f))) {
        return false;
    }
    const u8 kind = EM10_WK(em)->Wep_type;
    for (const Tool& tool : kTools) {
        if (tool.kind != kind) {
            continue;
        }
        gSeed = gSeed * 1664525u + 1013904223u;
        const re4ganado::Strike& s = tool.strikes[(gSeed >> 16) % 3u == 0 ? 1 : 0];  // (the first one twice as often)
        for (int r = 0; r < gRows; r++) {
            if (strcmp(gRow[r].name, s.clip) != 0 || (int) gRow[r].last < s.hit + 4) {
                continue;
            }
            u16* seq = seqOf(em);
            int hit = 0;
            const int hold = re4ganado::kHoldLeast +
                             (int) ((gSeed >> 20) % (u32) (re4ganado::kHoldMost - re4ganado::kHoldLeast + 1)) +
                             re4_challenge_delay();
            const int keys = re4ganado::makeStrikeSequence(game, gRow[r].last, s, seq, &hit, hold);
            *m0 = gRow[r].mot;
            *m1 = seq;
            static u32 said;
            if (!(said & (1u << (kind & 31)))) {
                said |= 1u << (kind & 31);
                re4_log("react: tool %d: the remake's %s, the blow on game frame %d of %d", (int) kind, gRow[r].name, hit, keys);
            }
            return true;
        }
    }
    return false;
}

// The remake's strike of the zone in the game's place (kind 0 the weapon's swing, 1 the chainsaw's), the game's blow on
// its hit frame; `frame` the game's start frame, made the clip's (the same share of the swing before the blow)
void re4_ganado_attack(void* p, int kind, void** m0, void** m1, int* flag, int* frame)
{
    cEm* em = (cEm*) p;
    if (!em || !m0 || !m1 || !on() || kind < 0 || kind > 1) {
        return;
    }
    if (kind == 0 && *m0 != PL_ARC_PTR(em->subArc, 0x80)) {
        return;  // the shield's, the bosses' and the special weapons' swings stay the game's
    }
    if (kind == 1) {
        // (DevJunior, 06.12.2026: "al de la motosierra creo que le vamos a dejar sus animaciones predeterminadas excepto
        // esté en el choque, porque queda muy raro") the chainsaw's swing stays the game's; only the clash plays the
        // remake's pair (runtime/parry.cpp)
        return;
    }
    load();
    const int z = re4ganado::kFirstAttack + kind;
    if (!gCount || !gNum[z]) {
        return;
    }
    if (weaponStrike(em, z, (const u16*) *m1, m0, m1)) {
        return;
    }
    const int r = pick(z);
    if (r < 0) {
        return;
    }
    const re4ganado::Zone& t = gTune.zones[z];
    const u16* game = (const u16*) *m1;
    u16* seq = seqOf(em);
    int gameHit = -1, clipHit = -1;
    const int keys = re4ganado::makeAttackSequence(game, gRow[r].last, t.speed, gRow[r].hit, seq, &gameHit, &clipHit);
    if (frame && *frame > 0) {
        // the game's start key (the chainsaw: 30 of its sequence; MotionSetCore takes a sequence's key): the same share
        // of the way to the blow in the clip's keys
        const int key = gameHit > 0 && clipHit > 0 ? *frame * clipHit / gameHit : 0;
        *frame = key < 0 ? 0 : key >= keys ? keys - 1 : key;
    }
    *m1 = seq;
    *m0 = gRow[r].mot;
    if (flag && !t.mirror) {
        *flag &= ~0x40;
    }
    if (!(gSaid & (1u << z))) {
        gSaid |= 1u << z;
        re4_log("react: the %s: the remake's %s (%d frames, hit on %d, pace %.0f %%)", kind ? "chainsaw's swing" :
                "weapon's swing", gRow[r].name, (int) gRow[r].last, (int) gRow[r].hit, (double) (t.speed * 100.0f));
    }
}

// Patch 0969 (em10.cpp AxeAtk, C_SawAtk): set the swing, the remake's (re4_ganado_attack) or the game's own
void re4_ganado_attack_set(void* em, int kind, void* mot, void* seq, int hokan, int flag, int frame)
{
    re4_ganado_attack(em, kind, &mot, &seq, &flag, &frame);
    MotionSetCore((cModel*) em, &((cEm*) em)->Motion, mot, seq, hokan, flag, frame);
}

// For the tests: the clips the zones play now (zone -1: all of them)
int re4_react_count(void)
{
    load();
    return gCount;
}

int re4_react_zone_count(int zone)
{
    load();
    return zone >= 0 && zone < kZones ? gNum[zone] : -1;
}

namespace {
const int kSway = 12;            // frames: on his knees at the wall he sways 4 times so many longer
const f32 kKnees = 650.0f;       // mm: his hips so low over the floor: he is on them
struct Crash {
    cEm* em;
    void* mot;
    Vec n;          // the wall's
    u16 last;
    bool knees;
    int sway;
    unsigned seen;  // the frame he was there last
};
Crash gCrash[4];

bool kicked(const Crash& c) { return re4_pad_frame() - c.seen < 4u; }

// (Dm_KneeDown looks at where the hurt came from: from the wall's side he falls away from it, never into it)
void awayFrom(cEm* em, const Vec& n)
{
    em->dmg.m_PosFrom.x = em->pos.x - n.x * 1000.0f;
    em->dmg.m_PosFrom.y = em->pos.y;
    em->dmg.m_PosFrom.z = em->pos.z - n.z * 1000.0f;
}
}  // namespace

// Patch 1069 (em10.cpp Dm_Blow R2 1, after re4_wall_crash): 1 while he is on his knees at the wall: the prompt may come
int re4_wall_open(void* p)
{
    for (const Crash& c : gCrash) {
        if (c.em && c.em == (cEm*) p) {
            return c.knees && c.seen == re4_pad_frame() ? 1 : 0;
        }
    }
    return 0;
}

// Patch 1069 (em10.cpp Dm_KneeDown R2 0): one shot or struck on his knees at the wall (re4_wall_crash) falls away from it
void re4_wall_knee(void* p)
{
    for (Crash& c : gCrash) {
        if (c.em && c.em == (cEm*) p) {
            if (c.knees && kicked(c)) {
                awayFrom(c.em, c.n);
                re4_floor_stunned(c.em);
            }
            c.em = 0;
        }
    }
}

// Patch 1004 (em10.cpp Dm_Blow R2 1, each frame a Ganado is knocked back; DevJunior, 22.12.2026: "en algunos remates de
// patada si hay un muro el zombie choque y se haga muy poco daño extra y caiga y quede algo aturdido"): thrown by a kick
// of Leon's (hurt kind 0x14: his own kick, the combo's last one, the shoulder charge) into a wall close behind him, he
// plays the remake's crash against it (react.dat "wall_back" / "wall_face", chc0_damage_0th_com 1411 / 1410,
// port/tools/wall_crash_pack.py): against it, down on his knees, then the game's collapse of a kneeling one
// (Dm_KneeDown) away from the wall and longer on the floor (runtime/finisher.cpp). kWallHurt life at most, never the
// last. A wall: the shot and sight collision (EatMgr 0x800) at the hips' and the head's height, so that he still goes
// over a railing or a ledge. 1 = his routine was changed (the caller leaves his own).
int re4_wall_crash(void* p)
{
    const f32 kReach = 560.0f;     // mm from him to the wall where it catches him (his collision keeps him ~400 off)
    const f32 kBack = 140.0f;      // mm from the wall to the clip's first place: his back to it, his face to it
    const f32 kFace = 300.0f;
    const s16 kWallHurt = 40;
    const int kHold = 24;          // frames he is not pushed off the wall
    static int next;
    Crash* const crash = gCrash;
    cEm* em = (cEm*) p;
    if (!em || !pPL) {
        return 0;
    }
    FREE_EM10* w = EM10_WK(em);
    for (Crash& c : gCrash) {
        if (c.em != em) {
            continue;
        }
        if ((void*) em->Motion.pMot != c.mot) {
            const bool again = c.knees && kicked(c);
            c.em = 0;  // something else since
            if (again) {  // kicked there on his knees: not against the wall once more, down
                awayFrom(em, c.n);
                em->setRno(2, 8, 0, 0);
                re4_floor_stunned(em);
                return 1;
            }
            break;
        }
        c.seen = re4_pad_frame();
        const cParts* hips = em->getPartsPtr(0);
        if (!c.knees && em->hp > 0 && em->Motion.Seq_frame >= (f32) kHold && hips && hips->world.y - em->pos.y < kKnees) {
            c.knees = true;
            c.sway = 4 * kSway;
            static int said;
            if (said++ < 6) {
                re4_log("react: on his knees at the wall: open to shots, blows and the finishers from frame %.0f of %d on",
                        (double) em->Motion.Seq_frame, (int) c.last);
            }
        }
        if (!c.knees) {
            em->dmg.set(0, 2);
        } else {
            // (DevJunior, 01.01.2027: "a los que caen de rodillas después de ser estampados no les puedo hacer remate o que les
            // afecten los disparos en su animación o golpes": no hurt reached him through the whole clip) as the game's kneeling
            // ones: Be_flg 0x40000000, asked by its hurt (Dm_KneeDown) and by the prompt (re4_wall_open), every frame anew
            w->Be_flg |= 0x40000000;
            if (c.sway > 0 && em->Motion.Seq_frame >= (f32) c.last - 4.0f - (f32) kSway) {
                const int at = 4 * kSway - c.sway--;
                if ((at / kSway) & 1) {  // he sways there a while (as re4_knee_stun: MotionMove adds one step)
                    em->Motion.Seq_frame -= 2.0f * (pG->Speed > 0.0f ? pG->Speed : 1.0f);
                }
            }
        }
        if (em->Motion.Seq_frame < (f32) kHold) {
            em->atari.m_flag |= 8;
            w->No_adj_timer = 2;
        }
        if (em->Motion.Seq_frame >= (f32) c.last - 2.0f) {
            // down: hit from the wall's side he falls away from it (Dm_KneeDown looks at where the hurt came from)
            awayFrom(em, c.n);
            em->Motion.Mot_attr &= ~0x40;
            em->setRno(2, 8, 0, 0);
            re4_floor_stunned(em);
            c.em = 0;
            return 1;
        }
        return 0;
    }
    if (em->dmg.m_Wep != 0x14 || w->Landing_ck || (w->Be_flg & 0x80) || w->pCore || w->pParasite || em->type == 6 ||
        em->Motion.Seq_frame > 24.0f) {
        return 0;
    }
    load();
    if (!on()) {
        return 0;
    }
    // where he flies: the way he came, else away from the blow
    f32 dx = em->pos.x - em->pos_old.x, dz = em->pos.z - em->pos_old.z;
    f32 len = sqrtf(dx * dx + dz * dz);
    if (len < 15.0f) {
        dx = em->pos.x - em->dmg.m_PosFrom.x;
        dz = em->pos.z - em->dmg.m_PosFrom.z;
        len = sqrtf(dx * dx + dz * dz);
        if (len < 1.0f) {
            return 0;
        }
    }
    dx /= len;
    dz /= len;
    Vec hit, nrm;
    for (int k = 0; k < 2; k++) {  // the head's height first, then the hips': the hit kept is the hips'
        Vec a = em->pos, b;
        a.y += k ? 900.0f : 1500.0f;
        b = a;
        b.x += dx * kReach;
        b.z += dz * kReach;
        if (!EatMgr.hitCheck(&a, &b, &hit, &nrm, 0x800, 0)) {
            return 0;
        }
    }
    len = sqrtf(nrm.x * nrm.x + nrm.z * nrm.z);
    if (len < 0.8f) {
        return 0;
    }
    Vec n = {nrm.x / len, 0.0f, nrm.z / len};
    if (n.x * dx + n.z * dz > 0.0f) {
        n.x = -n.x;
        n.z = -n.z;
    }
    if (n.x * dx + n.z * dz > -0.5f) {
        return 0;  // along it, not into it
    }
    const bool back = sinf(em->ang.y) * n.x + cosf(em->ang.y) * n.z > 0.0f;
    const Row* row = 0;
    for (int i = 0; i < gRows && !row; i++) {
        if (strcmp(gRow[i].name, back ? "wall_back" : "wall_face") == 0) {
            row = &gRow[i];
        }
    }
    if (!row) {
        return 0;
    }
    Crash& c = crash[next];
    next = (next + 1) % 4;
    c.em = em;
    c.mot = row->mot;
    c.n = n;
    c.last = row->last;
    c.knees = false;
    c.sway = 0;
    c.seen = re4_pad_frame();
    MotionSetCore(em, &em->Motion, row->mot, 0, 3, 1, 0);
    em->ang.y = back ? atan2f(n.x, n.z) : atan2f(-n.x, -n.z);
    em->pos.x = hit.x + n.x * (back ? kBack : kFace);
    em->pos.z = hit.z + n.z * (back ? kBack : kFace);
    w->TmpF = 1.0f;
    w->Landing_ck = 1;
    w->Be_flg &= ~0x80000;
    em->atari.m_flag |= 8;
    w->No_adj_timer = 2;
    if (em->hp > 1) {
        em->hp = em->hp > kWallHurt + 1 ? (s16) (em->hp - kWallHurt) : 1;
    }
    SndCall(8, 0x77, &em->pos, em->id, 0, em);  // the thud of a fall
    QuakeExec(0, 0, 5, 4.0f, 2);
    static int said;
    if (said++ < 12) {
        re4_log("react: a kicked Ganado (id %#x) crashes into a wall, %s first", (unsigned) em->id, back ? "back" : "face");
    }
    return 0;
}

// Patch 1022 (em10.cpp em10SetWaitMotion, em10SetWalkMotion, em10SetDashMotion; DevJunior, 23.12.2026: "que se muevan más como en el
// remake"): the pack's stand (`what` 0), walk (1), run (2) for this Ganado (port/tools/gait_pack.py) in place of the game's plain
// ones: villagers and soldiers "m", village women "w", Iluminados "z", with a tool in one hand and Leon found "t". Each keeps his own
// style (his number in the room), as the game's five; while he has not found Leon he walks the plain one. The scythe, the
// chainsaw, the shield, the flail, the bowgun, the bosses keep the game's. The game's sequence gives the steps' sounds at the same shares;
// the clip's first frame is left out at the end (a loop).
void re4_ganado_gait(void* p, int what, void** mot, void** seq)
{
    cEm* em = (cEm*) p;
    if (!em || !on()) {
        return;
    }
    load();
    FREE_EM10* w = EM10_WK(em);
    const void* m = *mot;
    const bool found = (w->Be_flg & 0x100) != 0;
    bool tool = w->pWeapon != 0;
    if (what == 1) {
        tool = m == PL_ARC_PTR(em->subArc, 0xD8);
        if (!tool && m != PL_ARC_PTR(em->subArc, 8) && m != PL_ARC_PTR(em->subArc, 0xE) && m != PL_ARC_PTR(em->subArc, 0xCE)) {
            return;
        }
    } else if (m != PL_ARC_PTR(em->subArc, what ? 0xAE : 5)) {
        return;
    }
    static const char* const kWhat[] = {"idle", "walk", "run"};
    char name[re4ganado::kNameLen];
    char who = tool && (found || what) ? 't' : em->type == 0xB || em->type == 0xC ? 'w' : em->type >= 5 && em->type <= 9 ? 'z' : 'm';
    int have[8], n = 0, last;
    for (int again = 0; again < 2 && !n; again++, who = 'm') {  // (none of his own kind: the men's)
        for (int i = 0; i < 8; i++) {
            snprintf(name, sizeof(name), "gait_%c_%s%d", who, kWhat[what], i);
            if (!re4_react_clip(name, &last)) {
                break;
            }
            have[n++] = i;
        }
        if (n) {
            break;
        }
    }
    if (!n) {
        return;
    }
    const int own = em->emset_no;
    snprintf(name, sizeof(name), "gait_%c_%s%d", who, kWhat[what], have[what == 1 && !found ? 0 : (own * 5 + own / 5) % n]);
    void* clip = re4_react_clip(name, &last);
    if (!clip || !w || last < 8) {
        return;
    }
    *mot = clip;
    if (!seq) {
        return;
    }
    static const f32 kPace[] = {1.0f, 0.92f, 1.08f, 0.96f, 1.04f};
    Seq* s = 0;
    for (Seq& q : gSeq) {
        s = q.em == em ? &q : s;
    }
    if (!s) {
        s = &gSeq[gNextSeq];
        gNextSeq = (gNextSeq + 1) % kSeqs;
        s->em = em;
    }
    int keys = (int) ((f32) last / kPace[(unsigned) own % 5u] + 0.5f);
    keys = keys > kSeqMax ? kSeqMax : keys;
    const u16* game = (const u16*) *seq;
    u16* out = s->data;
    memset(out, 0, sizeof(s->data));
    out[0] = (u16) keys;
    re4ganado::Key* k = (re4ganado::Key*) (out + 2);
    for (int i = 0; i < keys; i++) {
        k[i].frame = (u16) ((f32) i * (f32) last / (f32) keys * 64.0f);
    }
    if (game && game[0] >= 2 && game[0] <= 1024) {
        const re4ganado::Key* in = (const re4ganado::Key*) (game + 2);
        for (int j = 0; j < game[0]; j++) {
            if (in[j].se || in[j].free_) {
                re4ganado::Key& to = k[j * keys / game[0]];
                to.se = in[j].se ? in[j].se : to.se;
                to.free_ |= in[j].free_;
            }
        }
    }
    *seq = out;
    static unsigned said;
    if (said < 24) {
        said++;
        re4_log("react: a Ganado (type %#x, number %d) moves as in the remake: %s, %d frames", (unsigned) em->type, own, name, keys);
    }
}

// For the runtime test: every kind of Ganado standing, walking and running with the library loaded; a bit per one that keeps the
// game's motion, has no end in his sequence or lost a step's sound; 0 all well
int re4_gait_probe(void)
{
    static unsigned long long mem[(sizeof(cEm10) + 7) / 8];
    static u32 arc[0x400];
    static struct Tool {
        u8 b[64];
    } tool;
    int bad = 0, bit = 0;
    for (u32 i = 0; i < 0x200; i++) {
        arc[4 + i] = arc[i] = 0x900 + i * 4;  // (an archive's table: any places of its own)
    }
    static u16 game[2 + 2 * 98];
    memset(game, 0, sizeof(game));
    game[0] = 98;
    re4ganado::Key* g = (re4ganado::Key*) (game + 2);
    g[14].se = g[60].se = 2;
    g[37].se = g[86].se = 1;
    static const u8 kType[] = {0, 0xB, 7, 0xE, 1};  // a man, a woman, an Iluminado, a soldier, a man with a tool
    for (int t = 0; t < 5; t++) {
        for (int what = 0; what < 3; what++, bit++) {
            memset(mem, 0, sizeof(mem));
            cEm10* em = (cEm10*) mem;
            em->type = kType[t];
            em->emset_no = (u8) (3 + t);
            em->subArc = (__typeof__(em->subArc)) arc;
            FREE_EM10* w = EM10_WK(em);
            w->Be_flg = 0x100;
            if (t == 4) {
                w->pWeapon = (__typeof__(w->pWeapon)) &tool;
            }
            void* mot = PL_ARC_PTR(em->subArc, what == 0 ? 5 : what == 2 ? 0xAE : t == 4 ? 0xD8 : 8);
            void* const was = mot;
            void* seq = game;
            re4_ganado_gait(em, what, &mot, what ? &seq : 0);
            bool ok = mot != was;
            if (what) {
                const u16* q = (const u16*) seq;
                const re4ganado::Key* k = (const re4ganado::Key*) (q + 2);
                int steps = 0;
                for (int i = 0; i < q[0]; i++) {
                    steps += k[i].se != 0;
                }
                ok = ok && q != game && q[0] >= 40 && q[0] <= 140 && steps == 4;
            }
            bad |= ok ? 0 : 1 << bit;
        }
    }
    return bad;
}

// runtime/crawl.cpp: a motion of the library by its name and its last frame; 0 none
void* re4_react_clip(const char* name, int* last)
{
    load();
    for (int r = 0; on() && r < gRows; r++) {
        if (strcmp(gRow[r].name, name) == 0) {
            *last = gRow[r].last;
            return gRow[r].mot;
        }
    }
    return 0;
}

// runtime/dodge.cpp: 1 while the Ganado plays one of the strikes that come level from the side (the sickle, the clubs, the torch)
int re4_ganado_level_strike(const void* p)
{
    const cEm* em = (const cEm*) p;
    if (!em || em->r_no_0 != 1 || !em->Motion.pMot) {
        return 0;
    }
    for (int r = 0; r < gRows; r++) {
        if ((const void*) em->Motion.pMot == (const void*) gRow[r].mot) {
            return !strcmp(gRow[r].name, kSide.clip) || !strcmp(gRow[r].name, kAcross.clip) ? 1 : 0;
        }
    }
    return 0;
}

}  // extern "C"
