// The title's own menu (DevJunior, 27.12.2026, with a picture: "Que opinas de esto?", "Si por favor"): a panel under the lettering
// with the main menu's rows and, below them, the mods and the way out; the difficulty in the same look. Compiled with the game's
// flags into libre4_main; patch 1050 (game/title.cpp) asks it.
//
// The game's code stays in charge: its cursor, its keys, its sounds, what a row does. Only the main menu's rows are ours (title.cpp
// has room for five): titleMenuInit takes their number from re4_title_menu_main, titleMenuSelect the meaning of the chosen one
// from re4_title_menu_pick, in the game's own numbers (1 new game, 2 Ada, 3 the Mercenaries, 4 load, 5 options, 6 new game by the
// difficulty). The rows' id units are stand-ins, never drawn; the game's own units of the menu are left out while ours shows
// (title_scene.cpp re4_title_scene). With the disc's lettering, or without the scene, the game's menu as before (patch 1046).
//
// The words: data/title-words.bin, in the app's language (RE4_APP_LANG, CoreActivity; English else).
#include "types.h"
#include "global.h"
#include "main.h"
#include "pad.h"
#include "id_sys.h"
#include "title_inflate.h"
#include "title_menu.h"

#include <atomic>
#include <stdlib.h>
#include <string.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" int re4_coop_on(void);                 // core_api.cpp
extern "C" void re4_coop_ask(void);               // core_api.cpp
extern "C" int re4_disc_retail_eu(void);          // dvd.cpp
extern "C" int re4_berserker_row(void);           // berserker.cpp
extern "C" void re4_mouse_menu_point(float u, float v, int click);
extern "C" int re4_card_screen_open(void);          // memcard.cpp
extern "C" void re4_card_tap(float u, float v);     // card_list.cpp
extern "C" int re4_options_hit(float u, float v);  // options_menu.cpp
extern "C" const unsigned char* re4_title_words_data(unsigned* size);  // title_scene_file.cpp

extern SYSTEM_SAVE_WORK* pSys;

using namespace titlescene;

namespace {

Menu gMenu;
Box gBox[kWordCount];
unsigned char gCursorOf[9];  // a row as it is seen: the game's cursor on it
ID_UNIT gUnit[8];            // stand-ins for the main menu's rows
ID_UNIT* gUnits[8];
int gMainRows;               // of the main menu while it is ours, else 0
float gAtTime;               // when `at` was moved last
int gSeen;                   // frames the menu still counts as shown
std::atomic<int> gNews(0), gAsked(0), gShown(0);

void row(int word, int cursor)
{
    gMenu.word[gMenu.n] = (unsigned char) word;
    gCursorOf[gMenu.n++] = (unsigned char) cursor;
}

}  // namespace

const unsigned char* re4_words_language(const unsigned char* p, unsigned size, int words)
{
    static const char* want = getenv("RE4_APP_LANG");
    if (size < 12 || memcmp(p, "TSW1", 4) || (p[8] | p[9] << 8) != words) {
        return 0;
    }
    const unsigned char *at = p + 12, *english = 0;
    for (unsigned i = 0; i < p[4]; i++) {
        if ((unsigned) (at - p) + 20 + (unsigned) words * 8 > size) {
            return 0;
        }
        char code[5] = {(char) at[0], (char) at[1], (char) at[2], (char) at[3], 0};
        const unsigned packed = at[12] | at[13] << 8 | at[14] << 16;
        if (want && strcmp(code, want) == 0) {
            return at;
        }
        if (strcmp(code, "en") == 0) {
            english = at;
        }
        at += 20 + words * 8 + packed;
    }
    return english;
}

unsigned re4_words_open(const unsigned char* p, int words, unsigned char* to, int* w, int* h, Box* box, bool* rtl)
{
    if (!p) {
        return 0;
    }
    *w = p[4] | p[5] << 8;
    *h = p[6] | p[7] << 8;
    const unsigned bytes = p[8] | p[9] << 8 | p[10] << 16, packed = p[12] | p[13] << 8 | p[14] << 16;
    if (*w <= 0 || *w > 1024 || *h <= 0 || *h > 1024 || (*w & 7) || (*h & 7) || bytes != (unsigned) (*w * *h / 2)) {
        return 0;
    }
    if (to) {
        for (int i = 0; i < words; i++) {
            const unsigned char* b = p + 20 + i * 8;
            box[i].x = (unsigned short) (b[0] | b[1] << 8);
            box[i].y = (unsigned short) (b[2] | b[3] << 8);
            box[i].w = (unsigned short) (b[4] | b[5] << 8);
            box[i].h = (unsigned short) (b[6] | b[7] << 8);
        }
        *rtl = p[16] != 0;
        if (!inflate(p + 20 + words * 8, packed, to, bytes)) {
            return 0;
        }
    }
    return bytes;
}

extern "C" {

// the words' picture into `to` (0: only its size)
unsigned re4_title_words(unsigned char* to, int* w, int* h)
{
    unsigned size = 0;
    const unsigned char* p = re4_title_words_data(&size);
    const unsigned bytes = re4_words_open(re4_words_language(p, size, kWordCount), kWordCount, to, w, h, gBox, &gMenu.rtl);
    if (to && bytes) {
        gMenu.box = gBox;
        gMenu.wide = (float) *w;
        gMenu.high = (float) *h;
    }
    return bytes;
}

// title_scene.cpp, each picture: the menu as it is now, the light over the chosen row a little further on its way
const Menu* re4_title_menu(float t)
{
    if (!gMenu.which || !gMenu.n || !gMenu.box) {
        return 0;
    }
    const float by = t - gAtTime, want = (float) gMenu.cursor;
    gAtTime = t;
    gMenu.at = by <= 0.0f || by > 0.25f ? want : gMenu.at + (want - gMenu.at) * (1.0f - expf(-by * 20.0f));
    if (size(want - gMenu.at) < 0.004f) {
        gMenu.at = want;
    }
    gMenu.news = gMenu.which == 1 && gNews.load() != 0;
    return &gMenu;
}

// Patch 1050, titleMenuInit's end: the main menu's rows are ours; their number, 0: the game's own. `load` the row to begin with
int re4_title_menu_main(int hard, int* load)
{
    gMenu.which = gMenu.n = gMainRows = 0;
    if (!re4_title_own_menu()) {
        return 0;
    }
    row(kNew, 0);
    if (re4_coop_on()) row(kCoop, gMenu.n);
    if (hard) {
        row(kAda, gMenu.n);
        row(kMercs, gMenu.n);
    }
    *load = gMenu.n;
    row(kLoad, gMenu.n);
    if (re4_coop_on()) row(kMods, gMenu.n);  // (the app that has the one window has the other)
    row(kOptions, gMenu.n);
    if (re4_coop_on()) row(kExit, gMenu.n);
    gMenu.which = 1;
    gMenu.cursor = *load;
    gAtTime = -1.0f;
    gMainRows = gMenu.n;
    for (int i = 0; i < 8; i++) {
        gUnits[i] = &gUnit[i];
    }
    static int told = -1;
    if (told != gMainRows) {
        told = gMainRows;
        re4_log("title: the menu of our own, %d rows", gMainRows);
    }
    return gMainRows;
}

// the main menu's rows for the game's moves, 0: its own
ID_UNIT** re4_title_menu_rows(void)
{
    return gMainRows ? gUnits : 0;
}

// Two players start together (netplay.cpp): 1 the latest save, 2 a new game, 0 no more. The menu, the difficulty (Normal, where
// the cursor stands) and the saved games' list (card_list.cpp) then answer themselves; given up after a minute
static std::atomic<int> gGo(0);
static int gGoes;
void re4_title_go(int how)
{
    gGo = how;
    gGoes = 0;
}
int re4_title_going(void) { return gGo.load(); }

// Patch 1050, titleMenuSelect, A pressed: what the row means to the game; 0: the app has been asked
int re4_title_menu_pick(int cursor)
{
    if (cursor < 0 || cursor >= gMainRows) {
        return 0;
    }
    const int go = gGo.load();
    switch (go == 1 ? kLoad : go == 2 ? kNew : gMenu.word[cursor]) {
    case kNew:
        return ExtFlagChk(pSys, EXT_HARD_MODE) ? 6 : 1;
    case kAda:
        return 2;
    case kMercs:
        return 3;
    case kLoad:
        return 4;
    case kOptions:
        return 5;
    case kCoop:
        re4_coop_ask();
        return 0;
    case kMods:
        re4_log("title: the mods chosen");
        gAsked.fetch_or(2);
        return 0;
    case kExit:
        re4_log("title: exit chosen");
        gAsked.fetch_or(4);
        return 0;
    }
    return 0;
}

// Patch 1050, titleLevelInit's end: the difficulty's rows (the game's units stay its own): Berserker when it has a row, then
// Professional, Normal, Easy as many as there are; the European discs keep Professional away until it is unlocked
void re4_title_menu_level(int rows, int cursor)
{
    gMenu.which = gMenu.n = gMainRows = 0;
    if (!re4_title_own_menu() || rows < 2 || rows > 4) {
        return;
    }
    const int first = re4_berserker_row() ? 1 : 0;
    if (first) row(kBerserker, 0);
    for (int i = first; i < rows; i++) {
        const int word = kPro + i - first;
        if (word > kEasy || (word == kPro && re4_disc_retail_eu() && pSys->language != 1 && !ExtFlagChk(pSys, EXT_HARD_MODE))) {
            continue;
        }
        row(word, i);
    }
    gMenu.which = 2;
    gMenu.cursor = 0;
    for (int i = 0; i < gMenu.n; i++) {
        if (gCursorOf[i] == cursor) gMenu.cursor = i;
    }
    gAtTime = -1.0f;
}

// Patch 1050, titleMain, every frame: where the game's cursor is, `state` its step (1 the main menu, 2 the difficulty). 1: the
// lettering was changed in the app, the main menu is to be built anew
int re4_title_menu_frame(int cursor, int state)
{
    gSeen = 4;
    const int go = gGo.load();
    if (go && gMenu.which == state && (state == 1 || (state == 2 && go == 2))) {
        Key.trg |= KEY_A;
        if (state == 2) gGo = 0;
    }
    for (int i = 0; i < gMenu.n; i++) {
        if (gCursorOf[i] == cursor && gMenu.cursor != i) gMenu.cursor = i;
    }
    gShown.store(state == 1 || state == 2);
    return state == 1 && (gMenu.which == 1) != (re4_title_own_menu() != 0);
}

// the options or the card screen show
void re4_title_menu_seen(void)
{
    gSeen = 4;
    gShown.store(1);
}

// Patch 1050, titleSet: the title comes anew (its logos, back from the options): no menu until the game builds one
void re4_title_menu_off(void)
{
    gMenu.which = gMenu.n = gMainRows = 0;
}

// title_scene.cpp, each frame of the game: the title's menu is gone when nobody spoke of it for a while
void re4_title_menu_tick(void)
{
    if (gGo.load() && ++gGoes > 1800) {
        gGo = 0;
    }
    if (gSeen > 0 && --gSeen == 0) {
        gShown.store(0);
    }
}

// mouse_menu.cpp: the game's cursor for the row at (u, v) of the picture, -1 beside the rows, -2 the menu is not ours
int re4_title_menu_hit(float u, float v)
{
    if (re4_options_shown()) {
        return re4_options_hit(u, v);
    }
    if (!gMenu.which || !gMenu.n) {
        return -2;
    }
    float left, right, top, bottom;
    re4_title_view(&left, &right, &top, &bottom);
    const MenuPlace p = place(gMenu, (left + right) * 0.5f);
    const float x = left + (right - left) * u, y = top + (bottom - top) * v;
    const int i = (int) floorf((y - p.first) / p.step + 0.5f);
    return x < p.x0 || x > p.x1 || i < 0 || i >= gMenu.n ? -1 : gCursorOf[i];
}

// menu_touch.cpp re4_core_touch, any thread: a tap on the picture; on a row it chooses it
void re4_title_menu_tap(float u, float v)
{
    if (re4_card_screen_open()) {
        re4_card_tap(u, v);
        return;
    }
    if (gShown.load() && (gMenu.which || re4_options_shown())) {
        re4_mouse_menu_point(u, v, 1);
    }
}

// core_api.cpp, any thread: "title:state" what was chosen since (2 the mods, 4 the way out) and 8 while the title's menu, the options or the saved games
// show, 16 with the last (it takes X and Y too);
// "title:new" / "title:old": the library has something new
int re4_title_menu_state(void)
{
    return gAsked.exchange(0) | (gShown.load() ? 8 : 0) | (re4_card_screen_open() ? 16 : 0);
}

void re4_title_menu_news(int on)
{
    gNews.store(on);
}

// The runtime test: the rows of both menus, what each means, a tap's row; the failed bits
int re4_title_menu_test(void)
{
    int bad = 0, load = -1, w = 0, h = 0;
    const int coop = re4_coop_on();
    int n = re4_title_menu_main(0, &load);
    bad |= n == (coop ? 6 : 3) && load == (coop ? 2 : 1) && re4_title_menu_rows() == gUnits ? 0 : 1;
    bad |= re4_title_menu_pick(load) == 4 && re4_title_menu_pick(coop ? 4 : 2) == 5 ? 0 : 2;
    n = re4_title_menu_main(1, &load);
    bad |= n == (coop ? 8 : 5) && re4_title_menu_pick(load) == 4 && re4_title_menu_pick(load - 1) == 3 && re4_title_menu_pick(load - 2) == 2 ? 0 : 4;
    if (coop) {
        re4_title_menu_state();
        bad |= re4_title_menu_pick(load + 1) == 0 && re4_title_menu_pick(load + 3) == 0 && (re4_title_menu_state() & 6) == 6 && (re4_title_menu_state() & 6) == 0 ? 0 : 8;
    }
    bad |= re4_title_words(0, &w, &h) == (unsigned) (w * h / 2) && w > 0 ? 0 : 0x10;
    float l, r, t, b;
    re4_title_view(&l, &r, &t, &b);
    const MenuPlace p = place(gMenu, (l + r) * 0.5f);
    for (int i = 0; i < gMenu.n; i++) {
        bad |= re4_title_menu_hit(0.5f, (p.first + p.step * (float) i - t) / (b - t)) == i ? 0 : 0x20;
    }
    bad |= re4_title_menu_hit(0.02f, 0.5f) == -1 && p.y1 < 515.0f ? 0 : 0x40;
    // two players start: the rows answer themselves, whatever the cursor is on; not once it is over
    const u64 keys = Key.trg;
    for (int how = 1; how <= 2; how++) {
        re4_title_go(how);
        Key.trg = 0;
        re4_title_menu_frame(gMenu.n - 1, 1);
        bad |= (Key.trg & KEY_A) && re4_title_menu_pick(gMenu.n - 1) == (how == 1 ? 4 : ExtFlagChk(pSys, EXT_HARD_MODE) ? 6 : 1) ? 0 : 0x200;
    }
    re4_title_go(0);
    Key.trg = 0;
    re4_title_menu_frame(0, 1);
    bad |= Key.trg == 0 ? 0 : 0x400;
    Key.trg = keys;
    re4_title_menu_level(3, 1);
    bad |= gMenu.which == 2 && gMenu.word[gMenu.cursor] == kNormal && !re4_title_menu_rows() ? 0 : 0x80;
    re4_title_menu_off();
    bad |= re4_title_menu_hit(0.5f, 0.5f) == -2 && re4_title_menu(0.0f) == 0 ? 0 : 0x100;
    return bad;
}

}  // extern "C"
