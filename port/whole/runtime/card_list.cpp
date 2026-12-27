// The saved games beside the typewriter (DevJunior, 27.12.2026, with a picture: "te propongo esto para la máquina de escribir",
// "que se vea igual al concepto", "agrega la función de borrar partidas"): a card for each of the 20 places with its number, a
// picture of the game, the chapter, the task, the place, how often saved, the time, the round, the difficulty and the money;
// X deletes the chosen one after a question (the game's own way to delete a file, cCard::fileDelete), Y shows it larger. Compiled with the game's flags into libre4_main; patch
// 1052 (game/card.cpp) asks it.
//
// All of it stands in the file's head, which the game reads anyway (the first 0x200 bytes at 0x2000: the start of the save
// block, pG 0x4F80 on); nothing is read or written besides. The task goes by the chapter (words of our own, data/card-words.bin).
// The game's code stays in charge: its cursor, sounds, questions and messages (in its own letters, over our glass). Drawn by
//
// The pictures: a file holds none, so the core marks a picture of the game (re4_gx_shot) as the save screen opens and two seconds
// after a room was entered, the app writes it small to memcard/shots/new.565, and once a file is written it is named after the
// checksum of that file's head. A game saved before gets its picture when it is loaded the first time. Without one: a drawing.
// title_scene.cpp draws the list in place of the game's; without room for the pictures, or with the disc's look chosen, the game's list.
#include "types.h"
#include "global.h"
#include "id_sys.h"
#include "dolphin/os.h"
#include "main.h"
#include "pad.h"
#include "player.h"
#include "snd.h"
#include "title_menu.h"

#include <atomic>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" const char* re4_data_dir(void);                 // dvd.cpp
extern "C" void re4_gx_shot(void);                         // gx_decode.cpp
extern "C" int re4_title_classic(void);                    // title_scene.cpp
extern "C" void re4_card_shots_changed(void);              // title_scene.cpp
extern "C" void re4_add_frame_hook(void (*hook)(unsigned));  // pad.cpp
extern "C" const unsigned char* re4_card_words_data(unsigned* size);  // title_scene_file.cpp

using namespace titlescene;

namespace {

CardList gList;
Box gBox[kCWordCount];
bool gReady;                // the files' heads are read
float gFrom;                // how far the list is to be moved up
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
    u8 pad_52[6];
    u16 health, healthMost;
};

// what there is to do in a chapter, by its number of 0..18 (sce_com.cpp getChapterSection: 1-1 .. 5-4, then the last)
const signed char kTask[19] = {0, 1, 2, 3, 4, 5, 6, 6, 7, 7, 7, 8, 9, 10, 7, 11, 12, 13, 13};
const signed char kSections[5] = {3, 3, 4, 4, 4};
// where a room is, as far as the port's notes name it (title_words.py: the places' order); else only the village, castle, island
const struct {
    u16 room;
    signed char spot;
} kSpot[] = {{0x100, 0}, {0x101, 1}, {0x103, 2}, {0x104, 3}, {0x107, 3}, {0x10B, 8}, {0x10F, 4}, {0x117, 5}, {0x118, 6}, {0x119, 7}, {0x11B, 8}, {0x11C, 9},
             {0x201, 11}, {0x205, 10}, {0x20A, 11}, {0x214, 12}, {0x222, 13}, {0x223, 14}, {0x300, 15}};

// the pictures
const int kShotWide = 160, kShotHigh = 88, kShotBytes = kShotWide * kShotHigh * 2;
u32 gName[kSlots];          // the checksum of each file's head, 0 none
u32 gLoaded;                // the game that was loaded and has no picture yet
bool gWaiting;              // a file is being saved: the next new head gets the new picture
u16 gRoom;                  // the room whose picture was asked for last
int gPlayed, gAsked;        // frames played in it; frames since it was asked for

void path(char* to, unsigned size, u32 name)
{
    if (name) snprintf(to, size, "%s/memcard/shots/%08x.565", re4_data_dir(), (unsigned) name);
    else snprintf(to, size, "%s/memcard/shots/new.565", re4_data_dir());
}
// into `to` as the graphics chip reads RGB565, blocks of 4 x 4, `stride` pixels a row of the whole; 0: only whether it is there
bool shot(u32 name, u8* to, int stride)
{
    static u8 line[4 + kShotBytes + 1];
    char file[1200];
    path(file, sizeof(file), name);
    FILE* f = fopen(file, "rb");
    if (!f) {
        return false;
    }
    const size_t n = fread(line, 1, sizeof(line), f);
    fclose(f);
    if (n != 4 + kShotBytes || memcmp(line, "SHT1", 4)) {
        return false;
    }
    for (int y = 0; to && y < kShotHigh; y++) {
        for (int x = 0; x < kShotWide; x++) {
            u8* p = to + ((y / 4) * (stride / 4) + x / 4) * 32 + ((y & 3) * 4 + (x & 3)) * 2;
            const u8* q = line + 4 + (y * kShotWide + x) * 2;
            p[0] = q[1];
            p[1] = q[0];
        }
    }
    return true;
}
void give(u32 name)
{
    char from[1200], to[1200];
    path(from, sizeof(from), 0);
    path(to, sizeof(to), name);
    if (name && rename(from, to) == 0) {
        re4_log("saved games: the picture of %08x", (unsigned) name);
    }
}

bool gQuiet;                // the runtime test: no sounds are loaded
void sound(int no)
{
    if (!gQuiet) SndCall(0, (u16) no, 0, 0, 0, 0);
}

// two seconds after a room was entered: its picture, for a game saved at a chapter's end, or for one just loaded
void frameHook(unsigned)
{
    if (gAsked > 0 && ++gAsked > 60) {
        gAsked = 0;
        if (gLoaded && shot(0, 0, 0)) {
            give(gLoaded);
        }
        gLoaded = 0;
    }
    if (!pG || !pPL || pG->Rno0 != 3 || StaFlagChk(pG, STA_TITLE) || StaFlagChk(pG, STA_EVENT) || StaFlagChk(pG, STA_SUB_SCRN) || StaFlagChk(pG, STA_MOVIE_ON)) {
        return;
    }
    if (pG->room_id != gRoom) {
        gRoom = pG->room_id;
        gPlayed = 0;
    }
    if (++gPlayed == 60) {
        re4_gx_shot();
        gAsked = 1;
    }
}

Saved read(const Head& h, unsigned flags)
{
    Saved s;
    memset(&s, 0, sizeof(s));
    s.mission = s.place = s.level = s.spot = -1;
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
    for (unsigned i = 0; i < sizeof(kSpot) / sizeof(kSpot[0]); i++) {
        if (kSpot[i].room == h.room) s.spot = kSpot[i].spot;
    }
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
    s.continues = h.continues;
    s.health = h.health;
    s.healthMost = h.healthMost;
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
    static bool hooked;
    if (!hooked) {
        hooked = true;
        re4_add_frame_hook(frameHook);
    }
    const bool was = gReady;
    if (step == 0 || step == 1) {
        gReady = false;  // (the card is read)
    } else if (step == 2) {
        gReady = true;
    }
    if (!gReady) {
        gAtTime = -1.0f;
        gList.over = 0;
        return;
    }
    if (step != 2) {
        gList.over = 0;
    }
    gList.save = save != 0;
    gList.cursor = cursor < 0 ? 0 : cursor >= kSlots ? kSlots - 1 : cursor;
    gList.last = -1;
    long long newest = 0;
    for (int i = 0; i < kSlots; i++) {
        const Head* h = (const Head*) heads[i];
        const bool pictured = gList.slot[i].shot;
        Saved& s = gList.slot[i];
        static const Head kNone = {};
        s = read(h ? *h : kNone, h ? flags[i] : 0);
        // the head's checksum names the picture; another one: another file
        const u32 name = s.state == 1 ? h->crc : 0;
        if (!was || name != gName[i]) {
            if (was && name && gWaiting) {
                gWaiting = false;
                give(name);
                if (gName[i]) {
                    char old[1200];
                    path(old, sizeof(old), gName[i]);
                    unlink(old);
                }
            }
            gName[i] = name;
            s.shot = name && shot(name, 0, 0);
            re4_card_shots_changed();
        } else {
            s.shot = pictured;
        }
        if (s.state == 1) {
            const long long when = ((((s.year * 13LL + s.month) * 32 + s.day) * 24 + s.hour) * 60 + s.minute) * 64 + h->time.sec;
            if (when > newest) {
                newest = when;
                gList.last = i;
            }
        }
    }
    if (step == 3 && !save && gName[gList.cursor] && !gList.slot[gList.cursor].shot) {
        gLoaded = gName[gList.cursor];  // (it is loaded: its picture comes with the first room)
        gRoom = 0;
    }
    // the chosen card whole in sight, with a bit of the one before and after it
    const float high = kListLow - kListTop, top = cardTop(gList, gList.cursor), low = top + cardHigh(gList, gList.cursor), most = cardTop(gList, kSlots) - kCardGap - high;
    if (gAtTime < 0.0f) {
        gFrom = gList.cursor ? cardTop(gList, gList.cursor - 1) : 0.0f;
    }
    gFrom = gFrom > top - 24.0f ? top - 24.0f : gFrom < low - high + 24.0f ? low - high + 24.0f : gFrom;
    if (gList.cursor == 0 || gFrom < 0.0f) {
        gFrom = 0.0f;
    }
    gFrom = gFrom > most ? most : gFrom;
}

// Patch 1052, CardSave: the save screen is about to come; the picture that stands is the game's
void re4_card_saving(int chapter)
{
    if (!chapter) {  // (at a chapter's end the last room's picture stays)
        re4_gx_shot();
    }
    gWaiting = true;
}

// title_scene.cpp: the pictures of all places into `to` (640 x 440, RGB565)
void re4_card_shots(unsigned char* to)
{
    memset(to, 0, kShotWide * 4 * kShotHigh * 5 * 2);
    for (int i = 0; i < kSlots; i++) {
        if (gList.slot[i].shot) {
            gList.slot[i].shot = shot(gName[i], to + (i / 4) * (kShotHigh / 4) * (kShotWide) * 32 + (i % 4) * (kShotWide / 4) * 32, kShotWide * 4);
        }
    }
}

// title_scene.cpp, each picture: 0 while the card is read
const CardList* re4_card_saved(float t)
{
    CardList& l = gList;
    if (!gReady || !l.box) {
        return 0;
    }
    const float by = t - gAtTime, at = (float) l.cursor, from = gFrom, part = 1.0f - expf(-by * 18.0f);
    const bool jump = gAtTime < 0.0f || by <= 0.0f || by > 0.25f;
    gAtTime = t;
    l.at = jump || size(at - l.at) < 0.004f ? at : l.at + (at - l.at) * part;
    l.from = jump || size(from - l.from) < 0.05f ? from : l.from + (from - l.from) * part;
    return &l;
}

// title_menu.cpp re4_title_menu_tap, any thread
void re4_card_tap(float u, float v)
{
    gTap.store(0x80000000u | (unsigned) (clamp01(v) * 32767.0f) << 15 | (unsigned) (clamp01(u) * 32767.0f));
}

// what lies at a place of the picture: 0..19 a card, 100 + 0..3 what a button does (A, X, B, Y), 200 yes, 201 no, -1 nothing
int re4_card_at(float u, float v)
{
    float left, right, top, bottom;
    re4_title_view(&left, &right, &top, &bottom);
    const float x = left + (right - left) * u, y = top + (bottom - top) * v;
    const CardPlace p = cardPlace(left, right);
    if (gList.over == 1) {
        const float side = (gList.rtl ? -1.0f : 1.0f) * (x - p.mid);
        return size(y - 350.0f) > 24.0f || size(size(side) - 95.0f) > 80.0f ? -1 : side < 0.0f ? 200 : 201;
    }
    struct None {
        void quad(int, int, const Corner*) {}
        void owner(int) {}
    } none;
    if (size(y - kHintY) < 24.0f) {
        const Scene<None> scene = {none, left, right, top, bottom, 0.0f, false, 0, 0, &gList};
        float hint[kHints + 1];
        scene.hints(hint);
        for (int i = 0; i < kHints; i++) {
            if ((x - hint[i]) * (x - hint[i + 1]) <= 0.0f) return 100 + i;
        }
        return -1;
    }
    if (x < p.x0 || x > p.x1 || y < kListTop || y > kListLow) {
        return -1;
    }
    for (int i = 0; i < kSlots; i++) {
        const float from = kListTop + cardTop(gList, i) - gList.from;
        if (y >= from && y <= from + cardHigh(gList, i)) return i;
    }
    return -1;
}

// Patch 1052, cCard::dataSelect while a place is chosen, before the game reads its keys. 0 the game goes on (a tap may have
// become A or B), 1 the keys were for us, 2 delete the chosen file, 100 + n the place n was tapped
int re4_card_keys(void)
{
    const unsigned tap = gTap.exchange(0);
    CardList& l = gList;
    if (!gReady || gAtTime < 0.0f || re4_title_classic()) {
        return 0;
    }
    const int at = tap ? re4_card_at((float) (tap & 0x7FFF) / 32767.0f, (float) (tap >> 15 & 0x7FFF) / 32767.0f) : -1;
    const int state = l.slot[l.cursor].state;
    const bool x = (Joy[0].trg & 0x400) || at == 101, y = (Joy[0].trg & 0x800) || at == 103;
    if (l.over == 1) {
        if ((Key.trg & KEY_B) || at == 201 || x) {
            l.over = 0;
            sound(5);
        } else if (at == 200 || ((Key.trg & KEY_A) && l.yes)) {
            l.over = 0;
            return 2;
        } else if (Key.trg & KEY_A) {
            l.over = 0;
            sound(5);
        } else if (Key.trg & (KEY_LEFT | KEY_RIGHT)) {
            l.yes = !l.yes;
            sound(0x34);
        }
        return 1;
    }
    if (l.over == 2) {
        if ((Key.trg & (KEY_A | KEY_B)) || y || tap) {
            l.over = 0;
            sound(5);
        }
        return 1;
    }
    if (x && state) {
        l.over = 1;
        l.yes = false;
        sound(0x37);
        return 1;
    }
    if (y && state == 1) {
        l.over = 2;
        sound(4);
        return 1;
    }
    if (at == 100 || at == l.cursor) {
        Key.trg |= KEY_A;
    } else if (at == 102) {
        Key.trg |= KEY_B;
    } else if (at >= 0 && at < kSlots) {
        return 100 + at;
    }
    return 0;
}

// Patch 1052: the chosen file is being deleted; its picture goes with it
void re4_card_deleted(int slot)
{
    if (slot >= 0 && slot < kSlots && gName[slot]) {
        char file[1200];
        path(file, sizeof(file), gName[slot]);
        unlink(file);
    }
    re4_log("saved games: file %02d deleted by the player", slot + 1);
}

// The runtime test: heads as files have them; the failed bits. `draw`: the list stays for a picture
int re4_card_list_test(int draw)
{
    static u8 room[3][0x200];
    static u8* heads[kSlots];
    static u32 flags[kSlots];
    memset(room, 0, sizeof(room));
    gQuiet = true;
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
        gList.over = draw - 1;
        return bad;
    }
    bad |= a.spot == 5 && a.health == 0 && cardTop(gList, 2) == 2.0f * (kCardHigh + kCardGap) && cardTop(gList, 5) == 4.0f * (kCardHigh + kCardGap) + kEmptyHigh + kCardGap ? 0 : 0x20;
    int w = 0, high = 0;
    static u8 words[1024 * 1024 / 2];
    bad |= re4_card_words(words, &w, &high) ? 0 : 0x40;
    re4_card_saved(1.0f);
    float left, right, top, bottom;
    re4_title_view(&left, &right, &top, &bottom);
    const float step = kCardHigh + kCardGap;
    Joy[0].trg = 0;
    Key.trg = 0;
    // (the second card is chosen: a tap on the first one, on the second, on "delete", then "no", then "yes")
    re4_card_tap(0.5f, (kListTop + 20.0f - gList.from - top) / (bottom - top));
    bad |= re4_card_keys() == 100 ? 0 : 0x80;
    re4_card_tap(0.5f, (kListTop + step + 20.0f - gList.from - top) / (bottom - top));
    bad |= re4_card_keys() == 0 && (Key.trg & KEY_A) ? 0 : 0x100;
    Key.trg = 0;
    Joy[0].trg = 0x400;
    bad |= re4_card_keys() == 1 && gList.over == 1 && !gList.yes ? 0 : 0x200;
    Joy[0].trg = 0;
    Key.trg = KEY_A;
    bad |= re4_card_keys() == 1 && gList.over == 0 ? 0 : 0x400;  // ("no" stands first)
    Key.trg = 0;
    Joy[0].trg = 0x400;
    re4_card_keys();
    Joy[0].trg = 0;
    Key.trg = KEY_LEFT;
    re4_card_keys();
    Key.trg = KEY_A;
    bad |= re4_card_keys() == 2 && gList.over == 0 ? 0 : 0x800;
    Key.trg = 0;
    re4_card_list(0, 2, 19, flags, heads);
    bad |= size(gFrom - (cardTop(gList, 20) - kCardGap - kListLow + kListTop)) < 0.1f ? 0 : 0x1000;
    re4_card_list(0, 0, 0, flags, heads);
    memset(gList.slot, 0, sizeof(gList.slot));
    memset(gName, 0, sizeof(gName));
    gQuiet = false;
    return bad | (re4_card_saved(2.0f) == 0 ? 0 : 0x2000);
}

}  // extern "C"
