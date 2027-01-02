// The music mod's choice (wish of DevJunior, 19.11.2026: "change the battle and the exploration songs, closer to the
// remake"; his choices: battle and exploration music, chosen by zone and situation, his own OGG / MP3 files): each
// game frame this picks a pack's track (runtime/mod_music.cpp plays it) and lets the game's music sequences give way
// as much as the track sounds (patch 0929, re4_music_duck). Without a music folder in the mods nothing changes.
//
// - The zone: the stage of the room (pG->room_id >> 8): 1 village, 2 castle, 3 island, others "other".
// - Battle (DevJunior, 19.11.2026: "it should come in as soon as the enemies see me, not while I sneak"): a Ganado
//   (cEm10: ids 0x10..0x20, not the merchant 0x18) who has found Leon (FREE_EM10 Be_flg 0x100, the end of his sight
//   check) within kNear, or within kSeenFar while he sees Leon (Mods, 19.11.2026: hunting), or another enemy within kNear (the dogs, the bosses: they have no such flag), for
//   kBattleIn frames; it lasts until none of that for kBattleOut frames. Not enemies: the village dog that runs off
//   (0x21), crows (0x23), fish (0x27), chickens (0x28), traps (0x2A, the log's "enemy 0x2a" of r100), helicopters,
//   carts, targets (0x3A, 0x3B, 0x3D, 0x3E). The track: <zone>_battle, else battle.
// - Exploration: in a room where an enemy was seen since it was entered (the save rooms, the merchant's and the
//   rooms cleared before keep the game's music), while the game itself plays room music (a BGM slot running and
//   audible): <zone>_explore, else explore. A room the game keeps silent stays silent.
// - More places (DevJunior, 23.12.2026: "una mejora para el mod de música para que pueda editar las canciones de más lugares
//   y zonas"), the narrowest name wins. In a fight: rNNN_battle (one room), boss_<name> (kBosses; near kBossNear), boss,
//   salvador (a chainsaw Ganado hunts Leon), rNNN, <zone>_<area>_battle (areaOf), <zone>_battle, battle. Else:
//   rNNN_explore, rNNN, merchant (within kMerchant of him), <zone>_<area>_explore: these play even where the game keeps
//   silent and before an enemy was seen, since they name the place; then <zone>_explore, explore by the rules above.
//   title (the title screen) and gameover (Leon's death) as well. The Mercenaries' stages are the zone "mercenaries",
//   for every character. The app's Mods page picks the songs by place (MusicPlaces.java, the pack "My music").
// - The game's music streams give way as its sequences do; its ambience streams (stream type 2) by half under the
//   battle track (patch 0929).
// - Nothing (the game's own music back) during cutscenes and movies (STA_EVENT, STA_MOVIE_ON), Leon's death and the
//   sub screens' fade (STA_DIEDEMO, STA_SUSPEND), and when the player is not Leon.
// The gain: the app's "Mod music" volume (AUDIO page, re4_sound_volume(2); Mods, 19.11.2026, before: the game's
// music volume) times kGain; the page's music button off silences it too.
#include "types.h"
#include "global.h"
#include "main.h"
#include "re4_runtime.h"
#include "player.h"
#include "em.h"
#include "em10.h"
#include "snd.h"
#include "snd_drv.h"
#include "id_sys.h"

#include <atomic>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" void re4_add_frame_hook(void (*hook)(unsigned));  // runtime/pad.cpp
extern "C" int re4_sound_volume(int music);                   // runtime/sound_volume.cpp
extern "C" int re4_stealth_victim(void* character);           // runtime/finisher.cpp
extern "C" int re4_codec_active(void);                        // runtime/codec_call.cpp
extern cPlayer* pPL;

namespace {

const f32 kNear = 12000.0f;   // mm
const f32 kFar = 30000.0f;  // (20 m until 02.01.2027)
// (DevJunior, 02.01.2027: "en el pueblo también se baja la música de batalla a pesar de haber enemigos") so many Ganados who have found
// him, this near, whether they see him now or not: the fight goes on (one who lost him long ago does not hold it alone: 19.11.2026)
const int kCrowd = 3;
const f32 kCrowdFar = 60000.0f;
const f32 kSeenFar = 30000.0f;
const int kBattleIn = 15;     // frames (half a second)
const int kBattleOut = 450;   // frames (fifteen seconds; eight until 02.01.2027)
const f32 kGain = 0.85f;
// (Mods, 19.11.2026) a short break of the conditions keeps the track: the prompts of the kicks and finishers, a menu
// opened a moment (DevJunior's log: the battle track off and on again every few seconds during a fight)
const int kHold = 60;         // frames (two seconds)

std::atomic<int> gDuck(256);
std::atomic<int> gAmbience(256);  // the rooms' ambience streams under the battle track (half at full level)
int gRoom = -1;
bool gHostile;
bool gBattle;
int gNearFrames, gCalmFrames;
// (DevJunior, 18.12.2026, reports nointeriormusic / nomusicinterior2: the houses of the village were silent) frames the
// game has played no music of its own in this room: after kQuiet the mod's "interior" track, else its exploration one
int gQuietFrames;
const int kQuiet = 60;
int gTrack = -1;
int gBlocked;
// (DevJunior, 27.12.2026: "la canción que le puse no suena", on the title) frames the title's menu still counts as shown
int gTitle;
const f32 kBossNear = 40000.0f;
const f32 kMerchant = 9000.0f;

struct Boss {
    int id;
    const char* name;
};
const Boss kBosses[] = {{0x2B, "gigante"}, {0x2C, "verdugo"}, {0x2F, "dellago"}, {0x30, "saddler"}, {0x31, "saddler"},
                        {0x32, "u3"},      {0x34, "mendez"},  {0x35, "mendez"},  {0x36, "regenerator"},
                        {0x38, "salazar"}, {0x39, "krauser"}};

const char* bossName(int id)
{
    for (unsigned i = 0; i < sizeof(kBosses) / sizeof(kBosses[0]); i++) {
        if (kBosses[i].id == id) {
            return kBosses[i].name;
        }
    }
    return 0;
}

// (Mods, 21.11.2026: DevJunior's log, a crash on the way from r109 to r10a after the church, ARM64, a wild pointer
// read at cEm::next) a work of the enemy manager's array: while a room is torn down and the next one loaded, the
// alive list can point into memory already reused (as state_trace.cpp's inArray). The walk keeps to the array
// and to its length, so a garbage list can neither crash it nor turn it into an endless loop (a black screen).
bool inEmArray(const cEm* m)
{
    const unsigned long a = (unsigned long) m, base = (unsigned long) EmMgr.pArray;
    return base >= 0x80000000ul && EmMgr.size != 0 && a >= base &&
           a < base + (unsigned long) EmMgr.nArray * EmMgr.size && (a - base) % EmMgr.size == 0;
}

bool ganado(const cEm* m)
{
    return m->id >= 0x10 && m->id <= 0x20 && m->id != 0x18;
}

bool threat(const cEm* m)
{
    const int id = m->id;
    if (m->hp <= 0 || id < 0x10 || id >= 0x40 || id == 0x18) {
        return false;
    }
    switch (id) {
    // not enemies to fight: the village dog, the crow, the cow (0x26: DevJunior, 19.11.2026, the battle music by the
    // cow in r101), the fish, the chicken, the traps, the helicopters, the carts, the targets
    case 0x21: case 0x23: case 0x26: case 0x27: case 0x28: case 0x2A: case 0x3A: case 0x3B: case 0x3D: case 0x3E: case 0x3F:
        return false;
    default:
        return true;
    }
}

// the Ganado has found Leon (his sight check stops then: em10FindCk); not the stealth kill's
bool seen(cEm* m)
{
    return ganado(m) && m->r_no_0 != 3 && (EM10_WK(m)->Be_flg & 0x100) && !re4_stealth_victim(m);
}

// (Mods, 19.11.2026, DevJunior: "the battle music went on ... and did not match the situation") a Ganado who has
// found Leon counts while near (`near`), or farther (up to kSeenFar) while he sees Leon (FREE_EM10 Be_flg bit 0, the
// route's sight check): the found flag stays on a Ganado who has long lost Leon
bool hunting(cEm* m, f32 d, f32 near)
{
    return seen(m) && (d < near || ((EM10_WK(m)->Be_flg & 1) && d < kSeenFar));
}

const char* zone(int room)
{
    switch (room >> 8) {
    case 1:
        return "village";
    case 2:
        return "castle";
    case 3:
        return "island";
    case 4:
        return room == 0x400 || (room >= 0x402 && room <= 0x404) ? "mercenaries" : "other";
    default:
        return "other";
    }
}

// the part of the zone a room lies in ("" none), as the app's list has it (MusicPlaces.java; the rooms by the
// descriptions in src/st1 .. st3)
const char* areaOf(int room)
{
    switch (room) {
    case 0x100: case 0x120: case 0x10E: return "forest";
    case 0x101: case 0x103: case 0x111: case 0x113: return "town";
    case 0x102: case 0x112: return "farm";
    case 0x104: case 0x106: case 0x10A: return "valley";
    case 0x107: case 0x10B: case 0x11A: case 0x11B: return "lake";
    case 0x105: case 0x108: case 0x117: case 0x118: return "church";
    case 0x10C: case 0x10D: return "dam";
    case 0x109: case 0x11C: return "cabin";
    case 0x10F: case 0x119: case 0x11D: case 0x11E: case 0x11F: return "paths";
    case 0x200: case 0x201: case 0x202: case 0x203: return "gate";
    case 0x204: case 0x205: case 0x206: case 0x207: case 0x209: case 0x20A: case 0x20B: case 0x20C: case 0x20D:
    case 0x211: case 0x215: case 0x216: case 0x217: case 0x218: case 0x220: case 0x222: return "halls";
    case 0x208: case 0x20E: return "garden";
    case 0x221: case 0x229: return "sewer";
    case 0x210: case 0x212: case 0x219: case 0x21A: case 0x21B: case 0x223: case 0x224: case 0x22A: return "mines";
    case 0x21D: case 0x225: return "ruins";
    case 0x213: case 0x214: case 0x226: case 0x227: case 0x228: case 0x22B: return "tower";
    case 0x22C: return "range";
    case 0x300: case 0x301: case 0x303: case 0x320: case 0x321: return "landing";
    case 0x304: case 0x305: case 0x306: case 0x307: case 0x308: case 0x309: case 0x312: case 0x31D: case 0x326:
        return "lab";
    case 0x30A: case 0x30B: case 0x30C: case 0x30D: case 0x30E: case 0x315: case 0x316: return "prison";
    case 0x30F: case 0x310: case 0x311: case 0x327: return "works";
    case 0x317: case 0x31B: case 0x31C: return "ruins";
    case 0x318: case 0x31A: return "laser";
    case 0x325: case 0x328: case 0x329: case 0x330: case 0x331: case 0x332: case 0x333: return "final";
    default: return "";
    }
}

int trackf(const char* fmt, const char* a, const char* b, const char* c)
{
    char name[64];
    snprintf(name, sizeof(name), fmt, a, b, c);
    return re4_mod_music_find(name);
}

// rNNN_<what>; -1 none
int roomTrack(const char* what)
{
    char name[64];
    snprintf(name, sizeof(name), "r%03x%s", (unsigned) pG->room_id, what);
    return re4_mod_music_find(name);
}

int areaTrack(const char* what)
{
    const char* a = areaOf(pG->room_id);
    return a[0] ? trackf("%s_%s_%s", zone(pG->room_id), a, what) : -1;
}

// <zone>_<what>, else <what>; -1 none
int track(const char* what)
{
    char name[64];
    snprintf(name, sizeof(name), "%s_%s", zone(pG->room_id), what);
    const int t = re4_mod_music_find(name);
    return t >= 0 ? t : re4_mod_music_find(what);
}

// the game plays room music: a BGM slot running at an audible volume
bool gameMusic()
{
    if (!pSnd) {
        return false;
    }
    for (int i = 0; i < 2; i++) {
        const BGM_STAT& w = pSnd->bgm_state[i];
        if (w.busy == 1 && w.stop_req == 0 && w.now_play_vol > 4) {
            return true;
        }
    }
    return false;
}

// the fight's track: the room's own, the boss, the chainsaw, the area, the zone, any
int battleTrack(const char* boss, bool saw)
{
    int t = roomTrack("_battle");
    if (t < 0 && boss) {
        t = trackf("boss_%s%s%s", boss, "", "");
        t = t >= 0 ? t : re4_mod_music_find("boss");
    }
    if (t < 0 && saw) {
        t = re4_mod_music_find("salvador");
    }
    t = t >= 0 ? t : roomTrack("");
    t = t >= 0 ? t : areaTrack("battle");
    return t >= 0 ? t : track("battle");
}

// a calm place's own track (the room, the merchant beside Leon, the area); -1 none
int placeTrack(bool merchant)
{
    int t = roomTrack("_explore");
    t = t >= 0 ? t : roomTrack("");
    t = t < 0 && merchant ? re4_mod_music_find("merchant") : t;
    return t >= 0 ? t : areaTrack("explore");
}

const char* gBoss;  // the boss of this fight, 0 none
bool gSaw;          // ... a chainsaw Ganado in it

// (DevJunior, 02.01.2027: "No se reproduce la musica en la cueva", r102) the mod's calm track that plays in this room because the game
// was silent in it; -1 none. Once it plays it stays: r102's own music comes up over 20 seconds (SndRoomBgmVolReset 600) as Leon leaves
// the part where the game keeps it down, and the mod's stopped at its first audible step: silence. (The rooms whose own music plays from
// the start keep it: the save rooms, the merchant's.)
int gOurs = -1;

// The calm track by the rules above: `hostile` an enemy was seen in the room, `game` the game's music is heard, `quiet` it has not been
// for a while (or stopped under ours), `ours` gOurs
int calmTrack(bool hostile, bool game, bool quiet, int ours, int explore, int interior)
{
    if (game) {
        return ours >= 0 ? ours : hostile ? explore : -1;
    }
    return quiet ? (interior >= 0 ? interior : explore) : -1;
}

// (DevJunior, 02.01.2027: "en la pelea contra el monstruo de lago a veces dejaba de sonar la musica de combate") a boss's fight lasts as
// long as he lives: Del Lago dives and turns farther away than kBossNear for over eight seconds, and the calm track came. Not the
// Regenerators: they are left behind alive.
bool bossStays(int id, int hp, const char* fight)
{
    const char* const b = bossName(id);
    return fight && b && hp > 0 && id != 0x36 && strcmp(b, fight) == 0;
}

// ... and through the scenes within it, as long as he lives (DevJunior, 02.01.2027: "Al jefe gigante se le corta la canción que le
// puse": El Gigante's parasite, the climb on his back, the throws are events of two to fifteen seconds). His death's scene ends it
bool bossHolds()
{
    int guard = 0;
    for (cEm* m = EmMgr.getActiveWork(); m && inEmArray(m) && guard < (int) EmMgr.nArray; m = EmMgr.getNext(m), guard++) {
        if (bossStays(m->id, m->hp, gBoss)) {
            return true;
        }
    }
    return false;
}

void frame(unsigned)
{
    const bool menu = gTitle > 0;
    gTitle -= menu ? 1 : 0;
    if (re4_mod_music_count() == 0) {
        return;
    }
    int want = -1;
    // the title's menu, its options too; not under a movie
    const bool title = menu && !(pG && StaFlagChk(pG, STA_MOVIE_ON));
    // a remake radio call: the mod's music stops dead (no crossfade), the fight state stays as it was
    const bool call = re4_codec_active() != 0;
    re4_mod_music_cut(call ? 1 : 0);
    const bool mercs = pG && (pG->room_id >> 8) == 4;
    const bool hard = title || call || !pG || !pPL || (pG->pl_type != 0 && !mercs) || StaFlagChk(pG, STA_MOVIE_ON) || StaFlagChk(pG, STA_DIEDEMO);
    // (Mods, 21.11.2026) only while the room's main loop runs (Rno0 3): not while a room is loaded or torn down
    const bool soft = !hard && (pG->Rno0 != 3 || StaFlagChk(pG, STA_EVENT) || StaFlagChk(pG, STA_SUSPEND));
    gBlocked = hard || soft ? gBlocked + 1 : 0;
    if (hard && !call && gBattle) {
        // Leon's death, a movie: the fight is over (after a continue the room starts anew with the same id)
        gBattle = false;
        gNearFrames = gCalmFrames = 0;
        re4_log("music: the battle ends (death, movie or another player)");
    }
    if (hard && !call) {
        if (title) {
            want = re4_mod_music_find("title");
        } else if (pG && pPL && StaFlagChk(pG, STA_DIEDEMO) && !StaFlagChk(pG, STA_MOVIE_ON)) {
            want = re4_mod_music_find("gameover");
        }
    }
    if (soft && gTrack >= 0 && (gBlocked < kHold || (gBattle && pG->Rno0 == 3 && bossHolds()))) {
        want = gTrack;  // a moment's break: the track plays on
    } else if (!hard && !soft) {
        if (pG->room_id != gRoom) {
            gRoom = pG->room_id;
            gHostile = false;
            gBattle = false;
            gNearFrames = gCalmFrames = gQuietFrames = 0;
            gOurs = -1;
        }
        bool near = false, far = false, merchant = false, saw = false;
        const char* boss = 0;
        int nearId = 0;
        int guard = 0;
        int crowd = 0;
        for (cEm* m = EmMgr.getActiveWork(); m && inEmArray(m) && guard < (int) EmMgr.nArray; m = EmMgr.getNext(m), guard++) {
            if (m == (cEm*) pPL) {
                continue;
            }
            const f32 dx = m->pos.x - pPL->pos.x, dy = m->pos.y - pPL->pos.y, dz = m->pos.z - pPL->pos.z;
            const f32 d = sqrtf(dx * dx + dy * dy + dz * dz);
            merchant = merchant || (m->id == 0x18 && m->hp > 0 && d < kMerchant);
            if (!threat(m)) {
                continue;
            }
            gHostile = true;
            crowd += seen(m) && d < kCrowdFar ? 1 : 0;
            const char* const b = bossName(m->id);
            const bool alert = ganado(m) ? hunting(m, d, kNear) : d < (b ? kBossNear : kNear);
            boss = alert && b ? b : boss;
            saw = saw || (alert && ganado(m) && EM10_WK(m)->Wep_type == 4);
            if (alert && !near) {
                near = true;
                nearId = m->id;
            }
            far = far || (gBattle && bossStays(m->id, m->hp, gBoss)) || (ganado(m) ? hunting(m, d, kFar) : d < (b ? kBossNear : kFar));
        }
        gNearFrames = near ? gNearFrames + 1 : 0;
        if (!gBattle && gNearFrames >= kBattleIn) {
            gBattle = true;
            gBoss = 0;
            gSaw = false;
            gCalmFrames = 0;
            re4_log("music: battle (enemy id 0x%x %s, room %03x)", nearId,
                    nearId >= 0x10 && nearId <= 0x20 ? "has seen Leon" : "near", (unsigned) pG->room_id);
        }
        if (gBattle) {
            gCalmFrames = far || crowd >= kCrowd ? 0 : gCalmFrames + 1;
            if (gCalmFrames >= kBattleOut) {
                gBattle = false;
                re4_log("music: calm again (room %03x)", (unsigned) pG->room_id);
            }
        }
        if (gBattle) {
            gBoss = boss ? boss : gBoss;  // until the fight is over
            gSaw = gSaw || saw;
            want = battleTrack(gBoss, gSaw);
        }
        if (want < 0) {
            want = placeTrack(merchant);
        }
        const bool game = gameMusic();
        gQuietFrames = game ? 0 : gQuietFrames + 1;
        if (want < 0) {
            const int in = track("interior");
            want = calmTrack(gHostile, game, gQuietFrames >= kQuiet || gTrack >= 0, gOurs, track("explore"), in);
            gOurs = game ? gOurs : want;
            static unsigned saidRoom = 0xFFFFu;
            if (want >= 0 && !game && saidRoom != pG->room_id) {
                saidRoom = pG->room_id;
                re4_log("music: room %03x without the game's music: the mod's %s track", (unsigned) pG->room_id,
                        in >= 0 ? "interior" : "exploration");
            }
        }
    }
    if (want != gTrack) {
        gTrack = want;
        re4_log("music: track %d (room %03x)", want, pG ? (unsigned) pG->room_id : 0u);
    }
    re4_mod_music_want(want, (int) (256.0f * kGain * (f32) re4_sound_volume(2) / 100.0f));
    // the game's music gives way as much as the mod's sounds (both fade over the mixer's crossfade)
    const int duck = 256 - re4_mod_music_level();
    const int clamped = duck < 0 ? 0 : duck > 256 ? 256 : duck;
    // (the title and Leon's death: `want` alone, the fight is over)
    // the ambience: half under the battle track at its full level (DevJunior, 19.11.2026: "the ambient sounds
    // overlap too"), whole under the exploration track
    const int amb = gBattle && gTrack >= 0 ? 128 + clamped / 2 : 256;
    if (abs(clamped - gDuck.load()) >= 8 || (clamped != gDuck.load() && (clamped == 0 || clamped == 256))
        || abs(amb - gAmbience.load()) >= 8 || (amb != gAmbience.load() && amb == 256)) {
        gDuck.store(clamped);
        gAmbience.store(amb);
        Snd_reset_vol_all();
    }
}

void hookFrames()
{
    static bool hooked = false;
    if (!hooked) {
        hooked = true;
        re4_add_frame_hook(frame);
    }
}

}  // namespace

extern "C" {

// Patch 0929 (snd_seq3.cpp Snd_seq_work_calc_ax_vol): the game's music sequences' share, 0..256. Its first call (the
// first music the game starts) hooks the choice into the frames.
int re4_music_duck(void)
{
    hookFrames();
    return gDuck.load();
}

// Patch 1049 (title.cpp titleMain, every frame of the title's menu): its song may play. The choice is hooked in here as
// well: with the logos skipped the title plays no music of the game's before this, so nothing had asked for the share
// above and a song for the title stayed silent until a game was loaded. 1: there is one
int re4_title_music(void)
{
    hookFrames();
    gTitle = 4;
    return re4_mod_music_find("title") >= 0;
}

// runtime-test: the calm track's rules (1 the exploration track, 2 the interior one). 0, else the failed check
int re4_music_calm_test(void)
{
    int bad = calmTrack(false, true, false, -1, 1, -1) != -1 ? 1 : 0;  // a save room with its own music
    bad |= calmTrack(true, true, false, -1, 1, -1) != 1 ? 2 : 0;       // a room with enemies
    bad |= calmTrack(false, false, false, -1, 1, 2) != -1 ? 4 : 0;     // silent a moment
    bad |= calmTrack(false, false, true, -1, 1, 2) != 2 || calmTrack(false, false, true, -1, 1, -1) != 1 ? 8 : 0;
    bad |= calmTrack(false, true, true, 1, 1, -1) != 1 ? 16 : 0;       // the cave: the game's comes up under ours
    bad |= !bossStays(0x2F, 560, "dellago") || bossStays(0x2F, 0, "dellago") || bossStays(0x2F, 560, 0) ? 32 : 0;  // the lake
    bad |= bossStays(0x36, 100, "regenerator") || bossStays(0x24, 100, "dellago") || !bossStays(0x31, 1, "saddler") ? 64 : 0;
    return bad;
}

// tests/runtime_tests.cpp: n frames of the choice without the game, the menu shown in them or not
void re4probe_title_music(int menu, int n)
{
    for (int i = 0; i < n; i++) {
        if (menu) {
            gTitle = 4;
        }
        frame(0);
    }
}

// Patch 0929 (snd_str4.cpp Snd_str_work_calc_ax_vol): the streams' share, 0..256: the music streams (str_type not 2)
// as the sequences, the ambience (type 2) re4_music_duck's half under the battle track
int re4_music_duck_stream(int ambience)
{
    return ambience ? gAmbience.load() : gDuck.load();
}

}  // extern "C"
