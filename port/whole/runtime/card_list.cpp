// The saved games beside the typewriter (DevJunior, 27.12.2026, with a picture: "te propongo esto para la máquina de escribir"):
// a card for each of the 20 places with its number, a small picture of where it is, the chapter, the task, the place, the date,
// how often saved, the time, the round, the difficulty and the money. Compiled with the game's flags into libre4_main; patch
// 1052 (game/card.cpp) asks it.
//
// All of it stands in the file's head, which the game reads anyway (the first 0x200 bytes at 0x2000: the start of the save
// block, pG 0x4F80 on); nothing is read or written besides. The task goes by the chapter (words of our own, data/card-words.bin).
// The game's code stays in charge: its cursor, sounds, questions and messages (in its own letters, over our glass). Drawn by
// title_scene.cpp in place of the game's list; without room for the pictures, or with the disc's look chosen, the game's list.
#include "types.h"
#include "global.h"
#include "id_sys.h"
#include "dolphin/os.h"
#include "title_menu.h"

#include <atomic>
#include <string.h>

extern "C" const unsigned char* re4_card_words_data(unsigned* size);  // title_scene_file.cpp

using namespace titlescene;

namespace {

CardList gList;
Box gBox[kCWordCount];
bool gReady;                // the files' heads are read
int gUp;                    // the first card in sight
float gAtTime = -1.0f;
std::atomic<unsigned> gTap(0);  // a tap: 1 << 31 | v | u, 15 bits each

// a file's head (card.cpp SaveInfo, and what follows in the save block)
struct Head {
    u32 crc, magic;
    OSCalendarTime time;
    u32 kind;
    u8 pad_34[9];
    u8 mode, chapter, mark;
    u16 saves, cleared, continues;
    u8 terminal, country;
    u32 seconds, pesetas;
    u16 room;
};

// what there is to do in a chapter, by its number of 0..18 (sce_com.cpp getChapterSection: 1-1 .. 5-4, then the last)
const signed char kTask[19] = {0, 1, 2, 3, 4, 5, 6, 6, 7, 7, 7, 8, 9, 10, 7, 11, 12, 13, 13};
const signed char kSections[5] = {3, 3, 4, 4, 4};

Saved read(const Head& h, unsigned flags)
{
    Saved s;
    memset(&s, 0, sizeof(s));
    s.mission = s.place = s.level = -1;
    if (!(flags & 1)) {
        return s;
    }
    s.state = (flags & 6) || h.magic != 0x116 ? 2 : 1;
    if (s.state == 2) {
        return s;
    }
    s.kind = (signed char) (h.kind == 2 || h.kind == 3 ? h.kind : 1);
    const int chapter = (int) h.chapter - (s.kind == 2 ? 1 : 0);
    if (s.kind != 3 && chapter >= 0 && chapter <= 18) {
        int left = chapter;
        s.chapter = 1;
        while (s.chapter <= 5 && left >= kSections[s.chapter - 1]) {
            left -= kSections[s.chapter++ - 1];
        }
        s.section = (signed char) (left + 1);
        s.mission = kTask[chapter];
    }
    const int stage = h.room >> 8;
    s.place = (signed char) (stage >= 1 && stage <= 3 ? stage - 1 : -1);
    if (s.place < 0) {
        s.mission = -1;  // (another game than Leon's)
    }
    s.level = h.mode == 1 || h.mode == 3 ? 0 : h.mode == 5 ? 1 : h.mode == 6 ? (h.mark == 0xB5 ? 3 : 2) : -1;
    s.month = (signed char) (h.time.mon + 1);
    s.day = (signed char) h.time.mday;
    s.hour = (signed char) h.time.hour;
    s.minute = (signed char) h.time.min;
    s.year = (short) h.time.year;
    s.saves = h.saves;
    s.seconds = (int) h.seconds;
    s.round = h.cleared + (s.kind == 3 ? 0 : 1);
    s.gold = (int) h.pesetas;
    return s;
}

}  // namespace

extern "C" {

unsigned re4_card_words(unsigned char* to, int* w, int* h)
{
    unsigned size = 0;
    const unsigned char* p = re4_card_words_data(&size);
    const unsigned bytes = re4_words_open(re4_words_language(p, size, kCWordCount), kCWordCount, to, w, h, gBox, &gList.rtl);
    if (to && bytes) {
        gList.box = gBox;
        gList.wide = (float) *w;
        gList.high = (float) *h;
    }
    return bytes;
}

// Patch 1052, cCard::screenTrans, every frame of the load (0) and save (1) screen: the step it is in, the chosen place, the
// files' flags and heads
void re4_card_list(int save, int step, int cursor, const u32* flags, u8* const* heads)
{
    if (step == 0 || step == 1) {
        gReady = false;  // (the card is read)
    } else if (step == 2) {
        gReady = true;
    }
    if (!gReady) {
        gAtTime = -1.0f;
        return;
    }
    gList.save = save != 0;
    gList.cursor = cursor < 0 ? 0 : cursor >= kSlots ? kSlots - 1 : cursor;
    gList.last = -1;
    long long newest = 0;
    for (int i = 0; i < kSlots; i++) {
        const Head* h = (const Head*) heads[i];
        Saved& s = gList.slot[i];
        static const Head kNone = {};
        s = read(h ? *h : kNone, h ? flags[i] : 0);
        if (s.state == 1) {
            const long long when = ((((s.year * 13LL + s.month) * 32 + s.day) * 24 + s.hour) * 60 + s.minute) * 64 + h->time.sec;
            if (when > newest) {
                newest = when;
                gList.last = i;
            }
        }
    }
    const int rows = cardPlace(0.0f, 1.0f).rows;
    if (gAtTime < 0.0f) {
        gUp = gList.cursor - 1;
    } else if (gList.cursor < gUp) {
        gUp = gList.cursor;
    } else if (gList.cursor >= gUp + rows) {
        gUp = gList.cursor - rows + 1;
    }
    gUp = gUp < 0 ? 0 : gUp > kSlots - rows ? kSlots - rows : gUp;
}

// title_scene.cpp, each picture: 0 while the card is read
const CardList* re4_card_saved(float t)
{
    CardList& l = gList;
    if (!gReady || !l.box) {
        return 0;
    }
    const float by = t - gAtTime, at = (float) l.cursor, from = (float) gUp, part = 1.0f - expf(-by * 18.0f);
    const bool jump = gAtTime < 0.0f || by <= 0.0f || by > 0.25f;
    gAtTime = t;
    l.at = jump || size(at - l.at) < 0.004f ? at : l.at + (at - l.at) * part;
    l.from = jump || size(from - l.from) < 0.004f ? from : l.from + (from - l.from) * part;
    return &l;
}

// title_menu.cpp re4_title_menu_tap, any thread
void re4_card_tap(float u, float v)
{
    gTap.store(0x80000000u | (unsigned) (clamp01(v) * 32767.0f) << 15 | (unsigned) (clamp01(u) * 32767.0f));
}

// Patch 1052, cCard::dataSelect while a place is chosen: the place that was tapped, -1 none
int re4_card_tapped(void)
{
    const unsigned tap = gTap.exchange(0);
    if (!tap || !gReady || gAtTime < 0.0f) {
        return -1;
    }
    float left, right, top, bottom;
    re4_title_view(&left, &right, &top, &bottom);
    const float x = left + (right - left) * (float) (tap & 0x7FFF) / 32767.0f, y = top + (bottom - top) * (float) (tap >> 15 & 0x7FFF) / 32767.0f;
    const CardPlace p = cardPlace(left, right);
    const int row = (int) floorf((y - p.y0) / p.step);
    return x < p.x0 || x > p.x1 || row < 0 || row >= p.rows ? -1 : gUp + row;
}

// The runtime test: heads as files have them; the failed bits. `draw`: the list stays for a picture
int re4_card_list_test(int draw)
{
    static u8 room[3][0x200];
    static u8* heads[kSlots];
    static u32 flags[kSlots];
    memset(room, 0, sizeof(room));
    int bad = sizeof(OSCalendarTime) == 0x28 && (u8*) &((Head*) room)->mode == room[0] + 0x3D && (u8*) &((Head*) room)->saves == room[0] + 0x40 &&
                      (u8*) &((Head*) room)->seconds == room[0] + 0x48 && (u8*) &((Head*) room)->room == room[0] + 0x50 ? 0 : 1;
    for (int i = 0; i < kSlots; i++) {
        heads[i] = room[i % 3];
        flags[i] = 0;
    }
    Head* h = (Head*) room[0];
    h->magic = 0x116, h->kind = 2, h->mode = 5, h->chapter = 1, h->saves = 4, h->seconds = 1661, h->pesetas = 12400, h->room = 0x117;
    h->time.year = 2026, h->time.mon = 11, h->time.mday = 26, h->time.hour = 21, h->time.min = 5;
    *(Head*) room[1] = *h;
    h = (Head*) room[1];
    h->kind = 1, h->mode = 6, h->chapter = 16, h->room = 0x320, h->cleared = 1, h->time.mday = 27;
    flags[0] = flags[1] = flags[2] = 1;
    flags[3] = 3;
    re4_card_list(0, 1, 0, flags, heads);
    bad |= re4_card_saved(1.0f) == 0 ? 0 : 2;
    re4_card_list(0, 2, 1, flags, heads);
    const Saved &a = gList.slot[0], &b = gList.slot[1];
    bad |= a.state == 1 && a.chapter == 1 && a.section == 1 && a.kind == 2 && a.place == 0 && a.mission == 0 && a.level == 1 && a.month == 12 && a.gold == 12400 && a.round == 1 ? 0 : 4;
    bad |= b.chapter == 5 && b.section == 3 && b.place == 2 && b.mission == 12 && b.level == 2 && b.round == 2 && gList.last == 1 ? 0 : 8;
    bad |= gList.slot[2].state == 2 && gList.slot[3].state == 2 && gList.slot[4].state == 0 ? 0 : 0x10;
    if (draw) {
        return bad;
    }
    gList.box = gList.box ? gList.box : gBox;
    re4_card_saved(1.0f);
    float left, right, top, bottom;
    re4_title_view(&left, &right, &top, &bottom);
    const CardPlace p = cardPlace(left, right);
    re4_card_tap(0.5f, (p.y0 + p.step * 2.5f - top) / (bottom - top));
    bad |= re4_card_tapped() == 2 && re4_card_tapped() == -1 ? 0 : 0x20;
    re4_card_list(0, 2, 12, flags, heads);
    bad |= gUp == 9 ? 0 : 0x40;
    re4_card_list(0, 2, 19, flags, heads);
    bad |= gUp == 16 ? 0 : 0x80;
    re4_card_list(0, 0, 0, flags, heads);
    memset(gList.slot, 0, sizeof(gList.slot));
    return bad | (re4_card_saved(2.0f) == 0 ? 0 : 0x100);
}

}  // extern "C"
