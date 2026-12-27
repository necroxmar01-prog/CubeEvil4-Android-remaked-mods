// The options in the look of the title's own menu (DevJunior, 27.12.2026, with pictures of the four screens: "falta mejorar la
// interfaz", "quisiera que más o menos todas siguieran ese formato"), from the title and over the paused game. Compiled with the
// game's flags into libre4_main; patch 1051 (game/option.cpp) asks it.
//
// The game's code stays in charge (OptionScreen: its cursors, keys, sounds and settings); this file says what is to be drawn
// (title_scene_draw.h optionsPanel, drawn by title_scene.cpp in place of the units of IDC_OPTION and IDC_OPTION_BG) and which key
// a tap means. Two things are simpler than on the disc: on the controller's screen a choice counts at once (there A had to
// confirm it) and A changes it, and a tap on the brightness' scale sets it. The help lines are ours, in the app's language
// (data/option-words.bin). Where the title is the disc's own (the app's "Title logo"), without room for the pictures, or with
// RE4_OPTIONS=0: the game's own screens, as before.
#include "types.h"
#include "global.h"
#include "id_sys.h"
#include "main.h"
#include "option.h"
#include "title_menu.h"

#include <atomic>
#include <stdlib.h>
#include <string.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" int re4_title_classic(void);          // title_scene.cpp: the title is the disc's own
extern "C" void re4_title_scene_keep(void);  // title_scene.cpp
extern "C" unsigned long long re4_mouse_menu_keys(ID_UNIT** units, int n, int first, int cursor);
extern "C" int re4_title_menu_hit(float u, float v);  // title_menu.cpp
extern "C" const unsigned char* re4_option_words_data(unsigned* size);  // title_scene_file.cpp

extern SYSTEM_SAVE_WORK* pSys;

using namespace titlescene;

namespace {

const int kMiddle = 0x40, kLow = -30, kHighest = 50;  // the brightness (option.cpp brightness_menu)

Options gOptions;
Box gBox[kOWordCount];
signed char gCursorOf[5];  // a row as it is seen: the game's cursor on it
std::atomic<int> gOwn(0);  // 1 from the title, 2 over the game
std::atomic<int> gLevel(0);  // a tap on the brightness' scale: the level + 1000, 0 none
int gFrames;               // since they opened
float gAtTime;

void row(int word, int cursor, int value = -1)
{
    gOptions.word[gOptions.n] = (unsigned char) word;
    gOptions.value[gOptions.n] = (signed char) value;
    gCursorOf[gOptions.n++] = (signed char) cursor;
}

// what the screen is now
void look(const OptionScreen& s, bool title, int ask, bool yes, bool noLoad, bool noKnife)
{
    Options& o = gOptions;
    const int was = o.screen * 2 + (o.ask != 0);
    o.n = 0;
    o.ask = 0;
    int cursor = s._rno2;
    if (s._rno0 == 0 || s._rno1 == 4) {
        static const unsigned char kWord[5] = {kORetryLoad, kOPad, kOBright, kOSound, kOBack};
        o.screen = kTopScreen;
        for (int i = title ? 1 : 0; i < 5; i++) {
            row(kWord[i], i);
        }
        cursor = s._rno1;
        o.help = kOHRetryLoad + (cursor < 0 ? 0 : cursor > 4 ? 4 : cursor);
    } else if (s._rno1 == 0) {
        static const unsigned char kWord[4] = {kORetry, kOLoad, kOToTitle, kOBack};
        o.screen = kRetryScreen;
        for (int i = 0; i < 4; i++) {
            if (i != 1 || !noLoad) row(kWord[i], i);
        }
        o.help = cursor == 0 ? kOHRetry : cursor == 1 ? kOHLoad : cursor == 2 ? kOHToTitle : kOHBack;
        o.ask = ask == 1 ? kOAskRetry : ask == 2 ? kOAskToTitle : 0;
        o.yes = yes;
    } else if (s._rno1 == 1) {
        o.screen = kPadScreen;
        row(kOInvert, 0, s.m_reverse ? 0 : 1);
        row(kOVibra, 1, s.m_vibration ? 0 : 1);
        if (!noKnife) row(kOKnife, 2, s.m_knife_key ? 1 : 0);
        row(kOBack, 3);
        o.help = cursor == 0 ? kOHInvert : cursor == 1 ? kOHVibra : cursor == 2 ? kOHKnife : kOHBack;
    } else if (s._rno1 == 2) {
        o.screen = kBrightScreen;
        row(kOBright, 0);
        row(kOBack, 1);
        o.help = cursor == 0 ? kOHLevel : kOHBack;
    } else {
        o.screen = kSoundScreen;
        row(kOStereo, 0, s.m_snd_mode == 0);
        row(kOMono, 1, s.m_snd_mode == 1);
        row(kODolby, 2, s.m_snd_mode == 2);
        row(kOBack, 3);
        o.help = cursor < 3 ? kOHMode : kOHBack;
    }
    for (int i = 0; i < o.n; i++) {
        if (gCursorOf[i] == cursor) o.cursor = i;
    }
    if (o.cursor >= o.n) {
        o.cursor = o.n - 1;
    }
    if (was != o.screen * 2 + (o.ask != 0)) {
        gAtTime = -1.0f;  // (another screen: the light is where it belongs at once)
    }
    o.low = kLow;
    o.high = kHighest;
}

int gAsk;
bool gYes;

}  // namespace

extern "C" {

unsigned re4_option_words(unsigned char* to, int* w, int* h)
{
    unsigned size = 0;
    const unsigned char* p = re4_option_words_data(&size);
    const unsigned bytes = re4_words_open(re4_words_language(p, size, kOWordCount), kOWordCount, to, w, h, gBox, &gOptions.rtl);
    if (to && bytes) {
        gOptions.box = gBox;
        gOptions.wide = (float) *w;
        gOptions.high_ = (float) *h;
        re4_cross_words(gBox, (float) *w, (float) *h, gOptions.rtl);
    }
    return bytes;
}

int re4_options_shown(void) { return gOwn.load(); }
float re4_options_in(void) { return gFrames >= 8 ? 1.0f : (float) gFrames / 8.0f; }

void re4_options_refused(void)
{
    gOwn.store(0);
}

// Patch 1051, OptionScreen::init: `title` 1 from the title. OptionScreen::quit: -1
void re4_options_open(int title)
{
    static const char* off = getenv("RE4_OPTIONS");
    int w, h;
    const bool own = title >= 0 && !(off && off[0] == '0') && !re4_title_classic() && re4_option_words(0, &w, &h) > 0;
    gOptions.n = gFrames = gAsk = 0;
    gLevel.store(0);
    gAtTime = -1.0f;
    gOwn.store(!own ? 0 : title ? 1 : 2);
    if (own) {
        look(OptScrn, title != 0, 0, false, false, false);
        re4_title_scene_keep();
    }
}

// Patch 1051, retry_load_menu: the question it asks (0 none, 1 retry, 2 back to the title) and its answer as it stands
void re4_options_ask(int question, int yes)
{
    gAsk = question;
    gYes = yes != 0;
}

// Patch 1051, OptionScreen::move, every frame before the game reads Key: the keys a tap or the mouse stands for
unsigned long long re4_options_frame(OptionScreen* s)
{
    const int own = gOwn.load();
    if (!own) {
        return 0;
    }
    gFrames++;
    re4_title_scene_keep();
    if (s->_rno0 == 0 || s->_rno1 != 0 || s->_rno3 != 1) {
        gAsk = 0;
    }
    look(*s, own == 1, gAsk, gYes, FlagChkSignW(pG->System_flg, SYS_OMAKE_ADA_GAME) || SysFlagChk(pG, SYS_OMAKE_ETC_GAME),
         pG->pl_type != 0 && pG->pl_type != 4);
    if (s->_rno0 == 0) {
        return 0;  // (top_menu asks the mouse itself, patch 0239)
    }
    if (s->_rno1 == 0 && s->_rno3 > 1) {
        return 0;  // (it loads or leaves)
    }
    if (gOptions.ask) {
        const unsigned long long key = re4_mouse_menu_keys(0, 2, 0, gYes ? 0 : 1);
        return key == KEY_UP ? KEY_LEFT : key == KEY_DOWN ? KEY_RIGHT : key;
    }
    const unsigned long long key = re4_mouse_menu_keys(0, s->_rno1 == 2 ? 2 : 4, 0, s->_rno2);
    if (s->_rno1 == 2) {
        const int level = gLevel.exchange(0);
        if (level && s->_rno2 == 0) {
            pSys->brightness = (u8) (kMiddle + level - 1000);
            pRK->base_brightness = pSys->brightness;
        }
    }
    return key;
}

// Patch 1051, controller_menu: A changes the row's choice, as left and right do
unsigned long long re4_options_change(const OptionScreen* s)
{
    if (!gOwn.load() || !(Key.trg & KEY_A) || s->_rno2 > 2) {
        return 0;
    }
    const bool left = s->_rno2 == 0 ? s->m_reverse != 0 : s->_rno2 == 1 ? s->m_vibration != 0 : s->m_knife_key == 0;
    return left ? KEY_RIGHT : KEY_LEFT;
}

// title_scene.cpp, each picture
const Options* re4_options(float t)
{
    Options& o = gOptions;
    if (!o.n || !o.box) {
        return 0;
    }
    const float by = t - gAtTime, want = (float) o.cursor;
    o.at = gAtTime < 0.0f || by <= 0.0f || by > 0.25f ? want : o.at + (want - o.at) * (1.0f - expf(-by * 20.0f));
    gAtTime = t;
    if (size(want - o.at) < 0.004f) {
        o.at = want;
    }
    const int level = pSys->brightness - kMiddle;
    o.level = level < kLow ? kLow : level > kHighest ? kHighest : level;
    return &o;
}

// mouse_menu.cpp (title_menu.cpp re4_title_menu_hit): the game's cursor for the place (u, v) of the picture, -1 beside the rows
int re4_options_hit(float u, float v)
{
    const Options& o = gOptions;
    float left, right, top, bottom;
    re4_title_view(&left, &right, &top, &bottom);
    const float mid = (left + right) * 0.5f, x = left + (right - left) * u, y = top + (bottom - top) * v;
    const MenuPlace p = place(o, mid);
    if (o.ask) {
        const float from = size(y - (p.first + p.step * 1.75f)), side = (o.rtl ? -1.0f : 1.0f) * (x - mid);
        return from > 26.0f || size(size(side) - kAnswer) > kAnswerWide ? -1 : side < 0.0f ? 0 : 1;
    }
    if (x < p.x0 || x > p.x1) {
        return -1;
    }
    for (int i = 0; i < o.n; i++) {
        const bool scale = o.screen == kBrightScreen && i == 0;
        if (size(y - rowAt(o, p, (float) i)) <= (scale ? 42.0f : p.step * 0.5f)) {
            if (scale) {
                const float at = clamp01((x - mid + kScale) / (kScale * 2.0f));
                gLevel.store(1000 + kLow + (int) (at * (float) (kHighest - kLow) + 0.5f));
            }
            return gCursorOf[i];
        }
    }
    return -1;
}

// The runtime test's: screen 0..4 of the options as if they were open, `ask` with its question; -1 closed again
void re4_options_try(int screen, int ask)
{
    OptionScreen s;
    memset(&s, 0, sizeof(s));
    if (screen < 0) {
        gOptions.n = 0;
        gOwn.store(0);
        return;
    }
    s._rno0 = screen ? 1 : 0;
    s._rno1 = (s8) (screen ? screen - 1 : 1);
    gOwn.store(1);
    look(s, true, ask ? 2 : 0, true, false, false);
    gAtTime = -1.0f;
}

// The runtime test: each screen's rows, the taps on them, the question's answers; the failed bits
int re4_options_test(void)
{
    int bad = 0;
    float l, r, t, b;
    re4_title_view(&l, &r, &t, &b);
    const float mid = (l + r) * 0.5f;
    static const int kRows[5] = {4, 4, 4, 2, 4};
    const Options& o = gOptions;
    for (int k = 0; k < 5; k++) {
        re4_options_try(k, 0);
        bad |= o.screen == k && o.n == kRows[k] && o.cursor == 0 ? 0 : 1 << k;
        const MenuPlace p = place(o, mid);
        for (int i = 0; i < o.n; i++) {
            bad |= re4_title_menu_hit(0.5f, (rowAt(o, p, (float) i) - t) / (b - t)) == gCursorOf[i] ? 0 : 0x20;
        }
        bad |= re4_title_menu_hit(0.01f, 0.5f) == -1 && p.y1 + 40.0f < kHigh ? 0 : 0x40;
    }
    re4_options_try(3, 0);
    re4_options_hit((mid + kScale - l) / (r - l), (rowAt(o, place(o, mid), 0.0f) - t) / (b - t));
    bad |= gLevel.exchange(0) == 1000 + kHighest ? 0 : 0x80;
    re4_options_try(1, 1);
    const float y = (place(o, mid).first + 44.0f * 1.75f - t) / (b - t), side = o.rtl ? -kAnswer : kAnswer;
    bad |= re4_options_hit((mid - side - l) / (r - l), y) == 0 && re4_options_hit((mid + side - l) / (r - l), y) == 1 && re4_options_hit(0.5f, 0.1f) == -1 ? 0 : 0x100;
    re4_options_try(-1, 0);
    bad |= re4_options_shown() == 0 && re4_options(0.0f) == 0 ? 0 : 0x200;
    return bad;
}

}  // extern "C"
