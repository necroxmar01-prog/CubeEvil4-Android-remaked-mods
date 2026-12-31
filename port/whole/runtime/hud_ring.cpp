// The life ring of a mod pack in place of the game's (DevJunior, 31.12.2026: "traje añadidos para el hud", a PC mod in the
// manner of the newest game): the ring's picture is the pack's ui/hud.dat (port/tools/hud_ring.py makes it), the life's line, the
// rounds, the weapon's shape (runtime/shortcuts.cpp's), Ashley's small ring and the parry's knife are drawn by
// titlescene::Scene::hud. Compiled with the game's flags into libre4_main.
//
// The game's own meter goes on working and moving: title_scene.cpp's re4_title_scene, asked before each unit of the HUD is
// drawn, leaves its units out and draws ours at the first of them. So the ring shows exactly when the game's would (events, sub
// screens, "HUD off", the recording mode), and what it shows is read from the meter's units, which the game has set by then.
// Without the pack nothing changes; without room for its picture the game's meter shows.
#include "types.h"
#include "global.h"
#include "main.h"
#include "id_sys.h"
#include "item.h"
#include "player.h"
#include "pl_npc.h"
#include "title_inflate.h"
#include "title_menu.h"

#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" const char* re4_hud_ring_path(void);                            // mod_sound.cpp: "" none
extern "C" void re4_hud_ring_path_set(const char* path);
extern "C" void re4_hud_ring_fresh(int other);                             // title_scene.cpp
extern "C" int re4_shortcut_cell(int id);                                  // shortcuts.cpp
extern "C" int re4_quick_state(float* charges, int* step, int* dual);     // quick_shot.cpp
extern "C" int re4_parry_glow(void);                                       // parry.cpp
extern "C" int re4_ashley_hud(int* wepNo, int* num);                       // ashley_gun.cpp
extern "C" void re4_add_frame_hook(void (*hook)(unsigned));                // pad.cpp

using namespace titlescene;

namespace {

const int kSpare = 54, kKnifeMark = 57;  // cockpit.cpp's classes: the spare rounds' figures (54..56), the parry's mark
Hud gHud;
std::atomic<int> gTouch(0);
unsigned gFrame, gSeen = ~0u, gKnown = ~0u;  // frames; the last the ring was asked in; the last its values were worked out in
int gGlow;
int gTick = 1000;         // game frames since the moment to parry began
char gPath[1200];         // the picture read last
bool gHooked;

void tick(unsigned) { gFrame++; }

f32 glide(f32 from, f32 to, f32 by) { return size(to - from) < 0.002f ? to : from + (to - from) * by; }

int levelOf(f32 share) { return share > 0.75f ? 0 : share > 0.25f ? 1 : 2; }  // (LifeMeter::move's for Ashley)

// the figure a unit of the meter shows, 0 for one that is hidden
int figure(int mark, int cls)
{
    const ID_UNIT* u = IdSys.unitPtr((u8) mark, (ID_CLASS) cls);
    return u && u->classNo == cls && (u->be_flag & 8) ? u->texNo : 0;
}
bool shows(int mark, int cls)
{
    const ID_UNIT* u = IdSys.unitPtr((u8) mark, (ID_CLASS) cls);
    return u && u->be_flag != 0xFF && u->classNo == cls && (u->be_flag & 8);
}

// how the rounds are coloured: few from three tenths of the weapon's own on down
int colourOf(int rounds, int most)
{
    return rounds == 0 ? 3 : most <= 0 || most >= 0x8000 ? 0 : rounds >= most ? 1 : rounds * 10 <= most * 3 ? 2 : 0;
}

void values(bool anew)
{
    Hud& h = gHud;
    const f32 most = (f32) (s16) pG->pl_life_max, life = most > 0.0f ? clamp01((f32) (s16) pG->pl_life / most) : 0.0f;
    if (anew) {
        h.shown = 0.0f;
        h.life = life;
        h.heal = h.flash = h.pair = 0.0f;
    }
    // (in with the game's, out with its slide: its root's way)
    const ID_UNIT* root = IdSys.unitPtr(0, IDC_LIFE_METER);
    const bool leaves = root && root->classNo == IDC_LIFE_METER && !(root->rev_flag & 0xF);
    h.shown = clamp01(h.shown + (leaves ? -0.16f : 0.12f));
    if (life > h.life + 0.01f && h.heal <= 0.0f) {
        h.heal = 1.0f;
    }
    h.heal = h.heal > 0.02f ? h.heal * 0.93f : 0.0f;
    h.life = glide(h.life, life, 0.18f);
    h.level = pPL ? pPL->getLifeLevel() : 0;
    h.beat = (f32) (gFrame % 3000) / 30.0f;
    const bool with = pSUB && pSUB->id == 3 && (s16) pG->ashley_life_max > 0;
    const f32 hers = with ? clamp01((f32) (s16) pG->ashley_life / (f32) (s16) pG->ashley_life_max) : -1.0f;
    h.ashley = !with ? -1.0f : h.ashley < 0.0f ? hers : glide(h.ashley, hers, 0.18f);
    h.ashleyLevel = levelOf(hers);
    // the rounds as BulletInfo::move has set the figures; 13: endless
    const int c = IDC_LIFE_METER;
    const bool empty = shows(0x3F, c), figures = shows(0xB, c);
    int most_ = 0;
    cItem* gun = ItemMgr.weapon();
    const int herGun = re4_ashley_hud(0, 0);
    if (gun && !herGun && itemType(gun->id) == 1) {
        most_ = WeaponId2ChargeNum(gun->id, gun->getBulletLevel() + 1);
    }
    h.rounds = empty ? 0 : !figures ? -1 : figure(0xB, c) == 13 ? -1 : figure(0x17, c) * 100 + figure(0xA, c) * 10 + figure(0xB, c);
    h.spare = -1;
    if (figures && shows(0xB, kSpare + 2)) {
        h.spare = figure(0xB, kSpare + 2) == 13 ? -2 : figure(0xB, kSpare) * 100 + figure(0xB, kSpare + 1) * 10 + figure(0xB, kSpare + 2);
    }
    h.colour = h.rounds < 0 ? 0 : colourOf(h.rounds, most_);
    h.cell = (short) re4_shortcut_cell(herGun ? 0x23 : gun ? gun->id : 0);
    // the quick shot's charges and its burst
    float charges = 0.0f;
    int step = -1, dual = 0;
    h.quick = !herGun && gun && re4_quick_state(&charges, &step, &dual) ? charges : -1.0f;
    h.step = h.quick >= 0.0f ? step : -1;
    h.pair = glide(h.pair, h.quick >= 0.0f && dual ? 1.0f : 0.0f, 0.45f);
    // the parry's moment: cockpit.cpp's knifeMark has the same light, and the sound
    const int glow = re4_parry_glow();
    if (glow >= 3 && gGlow < 3 && gTick > 6) {
        gTick = 0;
    } else if (gTick < 1000) {
        gTick++;
    }
    gGlow = glow;
    h.flash = gTick == 0 ? 0.6f : gTick < 14 ? 1.0f - (f32) (gTick - 1) / 13.0f : 0.0f;
    h.flash = glow >= 3 && h.flash < 0.35f ? 0.35f : h.flash;
    h.knife = glow;
    h.touch = gTouch.load() != 0 && !StaFlagChk(pG, STA_SUB_SCRN);  // (in the case the buttons are others)
}

}  // namespace

extern "C" {

const Hud* re4_hud_ring(void) { return &gHud; }

// core_api.cpp "hud:touch0/1", any thread
void re4_hud_ring_touch(int on) { gTouch.store(on); }

// title_scene.cpp, before a unit is drawn: 1 when ours stands in for it
int re4_hud_ring_unit(int classNo)
{
    if (classNo != IDC_LIFE_METER && classNo != IDC_BLLT_ICON && (classNo < kSpare || classNo > kKnifeMark)) {
        return 0;
    }
    const char* const path = re4_hud_ring_path();
    if (!path[0] || !pG) {
        return 0;
    }
    if (!gHooked) {
        gHooked = true;
        re4_add_frame_hook(tick);
    }
    if (gKnown != gFrame) {
        const bool anew = gSeen == ~0u || gFrame - gSeen > 3;
        gKnown = gFrame;
        if (strcmp(path, gPath) != 0) {
            snprintf(gPath, sizeof(gPath), "%s", path);
            re4_hud_ring_fresh(1);
        } else if (anew) {
            re4_hud_ring_fresh(0);
        }
        values(anew);
        gSeen = gFrame;
    }
    return 1;
}

// title_scene.cpp: the ring's picture (RGBA8) into `to`, 0: only its size; the bytes, 0 when the file is not whole
unsigned re4_hud_ring_picture(unsigned char* to, int* wide, int* high)
{
    const u32 kMost = 1024 * 1024;
    FILE* f = fopen(re4_hud_ring_path(), "rb");
    if (!f) {
        return 0;
    }
    u8 b[24];
    u32 bytes = 0, packed = 0;
    if (fread(b, 1, sizeof(b), f) == sizeof(b) && memcmp(b, "HUD1", 4) == 0) {
        int v[6];
        for (int i = 0; i < 6; i++) {
            v[i] = b[4 + i * 2] | b[5 + i * 2] << 8;
        }
        bytes = b[16] | b[17] << 8 | b[18] << 16 | (u32) b[19] << 24;
        packed = b[20] | b[21] << 8 | b[22] << 16 | (u32) b[23] << 24;
        const bool fine = v[0] <= 512 && v[1] <= 512 && v[2] > 0 && v[3] > 0 && v[2] <= 512 && v[3] <= 512 && v[4] > 0 && v[4] <= 512 && v[5] > 0 && v[5] <= 512 &&
                          !(v[4] & 3) && !(v[5] & 3) && bytes == (u32) (v[4] * v[5] * 4) && bytes <= kMost && packed > 0 && packed <= kMost;
        if (!fine) {
            bytes = 0;
        } else {
            *wide = v[4];
            *high = v[5];
            for (int i = 0; i < 4; i++) {
                gHud.pic[i] = (f32) v[i];
            }
            if (to) {
                u8* const in = (u8*) malloc(packed);
                if (!in || fread(in, 1, packed, f) != packed || !inflate(in, packed, to, bytes)) {
                    bytes = 0;
                }
                free(in);
            }
        }
    }
    fclose(f);
    if (!bytes) {
        re4_log("hud: %s cannot be read", re4_hud_ring_path());
    }
    return bytes;
}

// title_scene.cpp's picture for the test: a file of 8 x 4 pixels at `file` and a ring with everything on it (0: the pack's again)
static u8 gTry[24 + 5 + 128];
void re4_hud_ring_try(const char* file)
{
    static char keep[1200];
    if (!file) {
        remove(re4_hud_ring_path());
        re4_hud_ring_path_set(keep);
        memset(&gHud, 0, sizeof(gHud));
        return;
    }
    snprintf(keep, sizeof(keep), "%s", re4_hud_ring_path());
    // stored without packing: 01, the length, its complement
    static const u8 head[29] = {'H', 'U', 'D', '1', 8, 0, 16, 0, 8, 0, 4, 0, 8, 0, 4, 0, 128, 0, 0, 0, 133, 0, 0, 0, 1, 128, 0, 127, 255};
    memcpy(gTry, head, sizeof(head));
    for (int i = 0; i < 128; i++) {
        gTry[29 + i] = (u8) (i * 3);
    }
    if (FILE* f = fopen(file, "wb")) {
        fwrite(gTry, 1, sizeof(gTry), f);
        fclose(f);
    }
    re4_hud_ring_path_set(file);
    Hud& h = gHud;
    h.shown = h.life = h.flash = h.heal = 1.0f;
    h.ashley = 0.5f;
    h.rounds = 110;
    h.spare = 72;
    h.cell = 3;
    h.knife = 3;
    h.quick = 1.4f;
    h.step = 1;
    h.pair = 1.0f;
}

// The runtime test; bits: 1 a unit taken without a pack, 2 a broken file taken, 4 a whole one not, or its pixels wrong, 8 the
// meter's units not taken with it or another class taken, 0x10 the rounds' colours
int re4_hud_ring_test(const char* folder)
{
    char keep[1200], file[1200];
    snprintf(keep, sizeof(keep), "%s", re4_hud_ring_path());
    snprintf(file, sizeof(file), "%s/hud-ring-test.dat", folder);
    re4_hud_ring_path_set("");
    int bad = re4_hud_ring_unit(IDC_LIFE_METER) ? 1 : 0, w = 0, h = 0;
    re4_hud_ring_try(file);
    re4_hud_ring_try(0);
    u8* const b = gTry;
    u8 out[128] = {};
    for (int turn = 0; turn < 2; turn++) {
        b[16] = turn ? 128 : 64;  // (a size that does not fit the picture)
        if (FILE* f = fopen(file, "wb")) {
            fwrite(b, 1, sizeof(gTry), f);
            fclose(f);
        }
        re4_hud_ring_path_set(file);
        const unsigned got = re4_hud_ring_picture(0, &w, &h);
        if (!turn) {
            bad |= got ? 2 : 0;
        } else {
            bad |= got == 128 && w == 8 && h == 4 && re4_hud_ring_picture(out, &w, &h) == 128 && memcmp(out, b + 29, 128) == 0 && gHud.pic[1] == 16.0f ? 0 : 4;
        }
    }
    bad |= colourOf(0, 10) == 3 && colourOf(10, 10) == 1 && colourOf(3, 10) == 2 && colourOf(4, 10) == 0 && colourOf(5, 0x8000) == 0 ? 0 : 0x10;
    bad |= re4_hud_ring_unit(IDC_TITLE) || re4_hud_ring_unit(IDC_ACT_BUTTON) ? 8 : 0;
    remove(file);
    re4_hud_ring_path_set(keep);
    return bad;
}

}  // extern "C"
