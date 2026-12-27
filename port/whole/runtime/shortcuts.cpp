// The shortcut cross as in the 2023 game (DevJunior, 27.12.2026, with a mod's pictures: "meter la mecánica de la cruceta de
// objetos y armas de Resident Evil 4 remake", "debe de ser igual que en el remake"): eight places, two in each direction of the
// D-pad. A press takes what lies in the inner place, another press of the same direction what lies in the outer one, and round.
// The cross shows for a moment with each weapon's shape and its rounds. Compiled with the game's flags into libre4_main;
// runtime/quick_slots.cpp asks it (the switch "D-pad quick slots": the change itself, its motion, its sound, holding a direction
// to put the weapon away).
//
// What lies where: a weapon or grenade Leon gets goes to the first free place, of its kind's direction before the others; in the
// case, with a weapon's commands open, X opens the cross and the player puts it where he wants (patch 1053, ss_pzzl.cpp
// PieceCommand); what lay there takes its old place. A place whose weapon is gone is free again. Kept in memcard/shortcuts.dat,
// one for all saved games.
//
// The shapes: data/shortcut-icons.bin, plain ones of our own; a mod's file ui/shortcuts.dat takes their place (dvd.cpp;
// port/tools/shortcut_icons.py makes both).
#include "types.h"
#include "global.h"
#include "main.h"
#include "item.h"
#include "mes.h"
#include "snd.h"
#include "trans_ot.h"
#include "title_inflate.h"
#include "title_menu.h"

#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" const char* re4_data_dir(void);                                  // dvd.cpp
extern "C" const unsigned char* re4_shortcut_icons_data(unsigned* size);    // title_scene_file.cpp
extern "C" const char* re4_shortcut_icons_path(void);                       // mod_sound.cpp: a mod's, "" none
extern "C" void re4_cross_draw(int assign);                                 // title_scene.cpp
extern "C" void re4_cross_fresh(void);
extern "C" int re4_quick_slots_on(void);                                    // aim_options.cpp
extern "C" int re4_hud_off_now(void);                                       // health_bars.cpp
extern "C" int re4_shortcut_at(float u, float v);
extern MessageControl cMes;

using namespace titlescene;

namespace {

// what can lie in a place, by its direction (0 up, 1 right, 2 down, 3 left), in the order new ones are put there
const struct {
    u8 dir;
    u16 id;
} kKind[] = {{0, 0x23}, {0, 0x24}, {0, 0x21}, {0, 0x22}, {0, 0x40}, {0, 0x25}, {0, 0x26}, {0, 0x27}, {0, 0x28}, {0, 0x03}, {0, 0x29}, {0, 0x2A}, {0, 0x2B}, {0, 0x37},
             {1, 0x2C}, {1, 0x94}, {1, 0x2D}, {1, 0x30}, {1, 0x31}, {1, 0x32}, {1, 0x33}, {1, 0x3E}, {1, 0x34}, {1, 0x36}, {1, 0xAB}, {1, 0x35}, {1, 0x17}, {1, 0x6D},
             {2, 0x2E}, {2, 0x6B}, {2, 0x99}, {2, 0x2F}, {2, 0x6C}, {2, 0x51}, {2, 0x52}, {3, 0x01}, {3, 0x02}, {3, 0x0E}, {3, 0x08}, {3, 0x09}, {3, 0x0A}};
const int kKinds = (int) (sizeof(kKind) / sizeof(kKind[0]));
const int kShow = 60, kFade = 9;  // frames the cross stands, and fades out in

u16 gPlace[8];              // direction * 2 + (0 inner, 1 outer): the item's number, 0 free
bool gRead, gChanged;
int gFrames;                // frames the cross still shows
int gChosen = -1;
u16 gSetting;               // the item that is being put into a place, 0 none
int gSettingAt;
bool gHint;                 // a weapon's commands are open: what X does
Cross gCross;
Box gWord[kOWordCount];
std::atomic<unsigned> gTap(0);
u16 gCell[256];             // an item's shape: cell + 1

cItem* owned(u16 id)
{
    cItem* p = id ? ItemMgr.search((ITEM_ID) id) : 0;
    return p && (p->flags & 1) && p->num ? p : 0;
}

int kindOf(u16 id)
{
    for (int i = 0; i < kKinds; i++) {
        if (kKind[i].id == id) return i;
    }
    return -1;
}

int placeOf(u16 id)
{
    for (int i = 0; i < 8; i++) {
        if (gPlace[i] == id) return i;
    }
    return -1;
}

void name(char* to, unsigned size) { snprintf(to, size, "%s/memcard/shortcuts.dat", re4_data_dir()); }

void read()
{
    gRead = true;
    char path[1200];
    u8 b[20];
    name(path, sizeof(path));
    FILE* f = fopen(path, "rb");
    if (!f) {
        return;
    }
    const size_t n = fread(b, 1, sizeof(b), f);
    fclose(f);
    if (n != sizeof(b) || memcmp(b, "SCT1", 4)) {
        return;
    }
    for (int i = 0; i < 8; i++) {
        const u16 id = (u16) (b[4 + i * 2] | b[5 + i * 2] << 8);
        gPlace[i] = kindOf(id) >= 0 && placeOf(id) < 0 ? id : 0;
    }
}

void write()
{
    gChanged = false;
    char path[1200];
    u8 b[20] = {'S', 'C', 'T', '1'};
    for (int i = 0; i < 8; i++) {
        b[4 + i * 2] = (u8) gPlace[i];
        b[5 + i * 2] = (u8) (gPlace[i] >> 8);
    }
    name(path, sizeof(path));
    if (FILE* f = fopen(path, "wb")) {
        fwrite(b, 1, sizeof(b), f);
        fclose(f);
    }
}

// new weapons into free places
void fill()
{
    if (!gRead) {
        read();
    }
    for (int i = 0; i < kKinds; i++) {
        const u16 id = kKind[i].id;
        if (placeOf(id) >= 0 || !owned(id)) {
            continue;
        }
        int to = -1;
        for (int k = 0; k < 8 && to < 0; k++) {
            const int at = (kKind[i].dir * 2 + k) % 8;
            if (!owned(gPlace[at])) to = at;
        }
        if (to < 0) {
            return;
        }
        gPlace[to] = id;
        gChanged = true;
    }
}

// the weapon put where the player wants it; what lay there goes to its old place
void put(u16 id, int at)
{
    const int was = placeOf(id);
    if (was >= 0) {
        gPlace[was] = gPlace[at];
    }
    gPlace[at] = id;
    write();
    re4_log("shortcuts: item 0x%x at place %d", (unsigned) id, at);
}

// what is to be drawn
void look(float shown)
{
    Cross& c = gCross;
    c.shown = shown;
    c.assign = gSetting != 0;
    c.hint = gHint && !gSetting;
    c.chosen = gSetting ? gSettingAt : gChosen;
    c.item = gSetting && gSetting < 256 ? (short) (gCell[gSetting] - 1) : -1;
    for (int i = 0; i < 8; i++) {
        cItem* p = owned(gPlace[i]);
        c.place[i].cell = p && gPlace[i] < 256 ? (short) (gCell[gPlace[i]] - 1) : -1;
        const int kind = p ? kindOf(gPlace[i]) : -1;
        c.place[i].rounds = !p ? -1 : kKind[kind].dir == 3 || gPlace[i] == 0x35 || gPlace[i] == 0x17 || gPlace[i] == 0x6D ? p->num : ItemMgr.bulletNum(p);
    }
}

void drawHud(void*) { re4_cross_draw(0); }
void drawCase(void*) { re4_cross_draw(1); }

}  // namespace

extern "C" {

// quick_slots.cpp, a direction pressed (0 up, 1 right, 2 down, 3 left): what to take, 0 nothing new; the cross shows
cItem* re4_shortcut_pick(int dir)
{
    fill();
    cItem *in = owned(gPlace[dir * 2]), *out = owned(gPlace[dir * 2 + 1]), *held = ItemMgr.weapon();
    cItem* p = in && in == held ? (out ? out : in) : in ? in : out;
    gChosen = p ? dir * 2 + (p == out) : -1;
    return p == held ? 0 : p;
}

void re4_shortcut_show(void)
{
    if (gFrames == 0) {
        re4_cross_fresh();
    }
    gFrames = kShow;
}

// health_bars.cpp, every frame of the game after its HUD: the cross while it shows
void re4_shortcut_frame(void)
{
    if (gFrames <= 0) {
        return;
    }
    if (gChanged) {
        write();
    }
    if (re4_hud_off_now() || StaFlagChk(pG, STA_SUB_SCRN) || StaFlagChk(pG, STA_EVENT)) {
        gFrames = 0;
        return;
    }
    const float in = (float) (kShow - gFrames + 1) / 4.0f, out = (float) gFrames / (float) kFade;
    gFrames--;
    gHint = false;
    gSetting = 0;
    look(clamp01(in < out ? in : out));
    AddOtDirect(0x13, &gCross, (void (*)()) drawHud, 0xFFFF, 0x1000, 0, 0.0f);
}

// Patch 1053, PieceCommand::move, every frame a piece's commands are open: X opens the cross for it. 1: the keys are ours
int re4_shortcut_command(cItem* item)
{
    const int kind = item && re4_quick_slots_on() && pG->pl_type != 1 ? kindOf(item->id) : -1;
    const unsigned tap = gTap.exchange(0);
    if (kind < 0) {
        gSetting = 0;
        return 0;
    }
    int ours = 0;
    if (gSetting) {
        ours = 1;
        const int dir = Key.trg & KEY_UP ? 0 : Key.trg & KEY_RIGHT ? 1 : Key.trg & KEY_DOWN ? 2 : Key.trg & KEY_LEFT ? 3 : -1;
        const int at = tap ? re4_shortcut_at((float) (tap & 0x7FFF) / 32767.0f, (float) (tap >> 15 & 0x7FFF) / 32767.0f) : -1;
        if (at >= 0 && at == gSettingAt) {
            put(gSetting, at);
            gSetting = 0;
            SndCall(0, 4, 0, 0, 0, 0);
        } else if (at >= 0 || dir >= 0) {
            gSettingAt = at >= 0 ? at : gSettingAt / 2 == dir ? gSettingAt ^ 1 : dir * 2;
            SndCall(0, 6, 0, 0, 0, 0);
        } else if (Key.trg & KEY_A) {
            put(gSetting, gSettingAt);
            gSetting = 0;
            SndCall(0, 4, 0, 0, 0, 0);
        } else if (Key.trg & (KEY_B | 0x00020000)) {
            gSetting = 0;
            SndCall(0, 5, 0, 0, 0, 0);
        }
    } else if (Key.trg & 0x00020000) {
        fill();
        gSetting = item->id;
        gSettingAt = placeOf(item->id) >= 0 ? placeOf(item->id) : kKind[kind].dir * 2;
        ours = 1;
        SndCall(0, 0xC, 0, 0, 0, 0);
    }
    if (!gHint) {
        re4_cross_fresh();
    }
    gHint = true;
    look(1.0f);
    const Message& like = *(const Message*) cMes.getWork();
    AddOtDirect(like.m_ot_type, &gCross, (void (*)()) drawCase, like.m_ot_no, 0x1000, 0, 0.0f);
    return ours;
}

// menu_touch.cpp, any thread
void re4_shortcut_tap(float u, float v)
{
    gTap.store(0x80000000u | (unsigned) (clamp01(v) * 32767.0f) << 15 | (unsigned) (clamp01(u) * 32767.0f));
}

// the place at (u, v) of the picture while a weapon is being put into one, -1 beside them
int re4_shortcut_at(float u, float v)
{
    float left, right, top, bottom;
    re4_title_view(&left, &right, &top, &bottom);
    const float x = left + (right - left) * u, y = top + (bottom - top) * v;
    for (int i = 0; i < 8; i++) {
        float cx, cy, k;
        crossPlace(true, left, right, i, &cx, &cy, &k);
        if (size(x - cx) < 42.0f * k && size(y - cy) < 25.0f * k) return i;
    }
    return -1;
}

const Cross* re4_cross(void) { return &gCross; }

// title_scene.cpp: the words of the options' file for it
void re4_cross_words(const Box* box, float wide, float high, bool rtl)
{
    memcpy(gWord, box, sizeof(gWord));
    gCross.box = gWord;
    gCross.wide = wide;
    gCross.high = high;
    gCross.rtl = rtl;
}

// title_scene.cpp: the shapes' picture into `to` (1024 x 256, I4: 128 KB), the mod's if it is whole; 0 the file is not whole
int re4_shortcut_icons(unsigned char* to)
{
    static const unsigned kBytes = 1024 * 256 / 2, kMost = 512 * 1024;
    const char* mod = re4_shortcut_icons_path();
    for (int turn = mod[0] ? 0 : 1; turn < 2; turn++) {
        unsigned size = 0;
        u8* read_ = 0;
        const u8* p = 0;
        if (turn == 0) {
            FILE* f = fopen(mod, "rb");
            if (f && (read_ = (u8*) malloc(kMost)) != 0) {
                size = (unsigned) fread(read_, 1, kMost, f);
                p = read_;
            }
            if (f) fclose(f);
        } else {
            p = re4_shortcut_icons_data(&size);
        }
        bool ok = false;
        if (p && size > 12 && memcmp(p, "TSI1", 4) == 0) {
            const unsigned n = p[4] | p[5] << 8 | p[6] << 16 | (unsigned) p[7] << 24;
            if (n <= 256 && 12 + n * 4 <= size) {
                const u8* z = p + 8 + n * 4;
                const unsigned packed = z[0] | z[1] << 8 | z[2] << 16 | (unsigned) z[3] << 24;
                if (packed <= size - 12 - n * 4 && inflate(z + 4, packed, to, kBytes)) {
                    ok = true;
                    memset(gCell, 0, sizeof(gCell));
                    for (unsigned i = 0; i < n; i++) {
                        const unsigned id = p[8 + i * 4] | p[9 + i * 4] << 8, cell = p[10 + i * 4] | p[11 + i * 4] << 8;
                        if (id < 256 && cell < 28) gCell[id] = (u16) (cell + 1);
                    }
                }
            }
        }
        free(read_);
        if (ok) {
            for (int i = 0; i < 8; i++) {  // (the first picture was made before the shapes were known)
                gCross.place[i].cell = owned(gPlace[i]) && gPlace[i] < 256 ? (short) (gCell[gPlace[i]] - 1) : (short) -1;
            }
            gCross.item = gSetting && gSetting < 256 ? (short) (gCell[gSetting] - 1) : (short) -1;
            re4_log("shortcuts: %s", turn ? "our own shapes" : "a mod's shapes");
            return 1;
        }
        if (turn == 0) re4_log("shortcuts: %s cannot be read", mod);
    }
    return 0;
}

// The runtime tests. game_probe.cpp: with a stand-in case; `places` 0 forgets all places. The failed bits of its own checks
int re4_shortcut_test(int places)
{
    memset(gPlace, 0, sizeof(gPlace));
    gRead = true;  // (no file)
    gChanged = false;
    gFrames = 0;
    gSetting = 0;
    if (!places) {
        return 0;
    }
    fill();
    int bad = gPlace[0] == 0x23 && gPlace[1] == 0x25 && gPlace[2] == 0x2C && gPlace[4] == 0x2E && gPlace[6] == 0x01 ? 0 : 1;
    gPlace[0] = 0x2C, gPlace[2] = 0x23;  // (as after `put`: the shotgun up, the handgun right)
    bad |= re4_shortcut_pick(1) == ItemMgr.search((ITEM_ID) 0x23) || ItemMgr.weapon() == ItemMgr.search((ITEM_ID) 0x23) ? 0 : 2;
    memset(gPlace, 0, sizeof(gPlace));
    gChanged = false;
    return bad;
}

// title_scene.cpp's picture for the test: `assign` with a weapon being put into a place
void re4_shortcut_try(int assign)
{
    Cross& c = gCross;
    static const short kCells[8] = {0, 1, 2, 3, 6, -1, 9, 11}, kRounds[8] = {10, 6, 0, 30, 5, -1, 3, 1};
    for (int i = 0; i < 8; i++) {
        c.place[i].cell = kCells[i];
        c.place[i].rounds = kRounds[i];
    }
    c.shown = 1.0f;
    c.assign = assign != 0;
    c.hint = false;
    c.chosen = assign ? 5 : 2;
    c.item = 3;
}

}  // extern "C"
