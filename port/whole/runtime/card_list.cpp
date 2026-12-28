// The saved games beside the typewriter (DevJunior, 27.12.2026, with a picture: "te propongo esto para la máquina de escribir",
// "que se vea igual al concepto", "agrega la función de borrar partidas"): a card for each of the 20 places with its number, a
// picture of the game, the chapter, the task, the place, how often saved, the time, the round, the difficulty and the money;
// X deletes the chosen one after a question (the game's own way to delete a file, cCard::fileDelete), Y shows it larger. Behind it
// all stands his own picture of the desk ("Por si te sirve"). The questions (load, save, save over, leave) are ours too. Compiled
// with the game's flags into libre4_main; patch 1052 (game/card.cpp) asks it.
//
// All of it stands in the file's head, which the game reads anyway (the first 0x200 bytes at 0x2000: the start of the save
// block, pG 0x4F80 on); nothing is read or written besides. The place and the task go by
// the room (kRooms), else the task by the chapter (words of our own, data/card-words.bin).
// The game's code stays in charge: its cursor, sounds, questions and messages (in its own letters, over our glass). Drawn by
//
// The pictures: a file holds none, so the core marks a picture of the game (re4_gx_shot) as the save screen opens and two seconds
// after a room was entered, the app writes it small to memcard/shots/new.565, and once a file is written it is named after the
// checksum of that file's head. A game saved before gets its picture when it is loaded the first time. Without one (his
// "no hay fotos", the same day: all his games are older than that) the last picture of that room, which the port keeps of every
// room played in, else an empty frame ("no pongas eso, mejor toma captura cada que vaya guardar": no drawings in their place).
// title_scene.cpp draws the list in place of the game's; without room for the pictures, or with the disc's look chosen, the game's list.
#include "types.h"
#include "global.h"
#include "id_sys.h"
#include "dolphin/os.h"
#include "main.h"
#include "pad.h"
#include "player.h"
#include "snd.h"
#include "title_inflate.h"
#include "title_menu.h"

#include <atomic>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" const char* re4_data_dir(void);                 // dvd.cpp
extern "C" void re4_card_watch(void);
extern "C" void re4_gx_shot(void);                         // gx_decode.cpp
extern "C" int re4_title_classic(void);                    // title_scene.cpp
extern "C" int re4_title_going(void);                      // title_menu.cpp: two players start with 1 the latest save, 2 a new game
extern "C" void re4_title_go(int how);
extern "C" void re4_card_shots_changed(void);              // title_scene.cpp
extern "C" void re4_add_frame_hook(void (*hook)(unsigned));  // pad.cpp
extern "C" const unsigned char* re4_card_words_data(unsigned* size);  // title_scene_file.cpp
extern "C" const unsigned char* re4_card_scene_data(unsigned* size);

using namespace titlescene;

namespace {

CardList gList;
Box gBox[kCWordCount];
bool gReady;                // the files' heads are read
bool gLeft;                 // the screen was left by our question, nothing read or written since it opened
float gFrom;                // how far the list is to be moved up
float gAtTime = -1.0f;
std::atomic<unsigned> gTap(0);  // a tap: 1 << 31 | v | u, 15 bits each

// a file's head (card.cpp SaveInfo, and what follows in the save block)
struct Head {
    u32 crc, magic;
    OSCalendarTime time;
    u32 kind;
    u8 pad_34[8];
    u8 threat;                // pG->Game_level
    u8 mode, chapter, mark;
    u16 saves, cleared, continues;
    u8 terminal, country;
    u32 seconds, pesetas;
    u16 room;
    u8 pad_52[6];
    u16 health, healthMost, ashley, ashleyMost;
};

// what there is to do in a chapter, by its number of 0..18 (sce_com.cpp getChapterSection: 1-1 .. 5-4, then the last)
const signed char kTask[19] = {0, 1, 2, 3, 4, 5, 6, 6, 7, 7, 7, 8, 9, 10, 7, 11, 12, 13, 13};
const signed char kSections[5] = {3, 3, 4, 4, 4};
// where a room is and what is to do there (title_words.py: the places' and the tasks' order), by what the decompiled rooms do
// (src/st1..st3: the head of each file) and the port's notes; -1: only the village, castle or island, the chapter's task
const struct {
    u16 room;
    signed char spot, mission;
} kRooms[] = {
    {0x100, 0, 0}, {0x101, 1, 0}, {0x102, 16, 14}, {0x103, 2, 14}, {0x104, 17, 16}, {0x105, 18, 17}, {0x106, 19, 15}, {0x107, 3, 20}, {0x108, 6, 18}, {0x109, 9, -1}, {0x10a, 19, 19}, {0x10b, 8, 20}, {0x10c, 20, 21}, {0x10e, 16, 19}, {0x10f, 4, 5},
    {0x111, 1, 5}, {0x112, 16, 5}, {0x113, 2, 5}, {0x117, 5, 3}, {0x118, 6, 3}, {0x119, 7, 19}, {0x11a, 8, 20}, {0x11b, 8, 20}, {0x11c, 9, 4}, {0x11d, 17, 5}, {0x11e, 17, 5}, {0x11f, 21, 22}, {0x120, 0, 0},
    {0x200, 22, 6}, {0x201, 11, 6}, {0x202, 12, 6}, {0x203, 11, 7}, {0x204, 11, 7}, {0x205, 10, 7}, {0x206, 11, 7}, {0x207, 11, 23}, {0x208, 10, 23}, {0x209, 23, 23}, {0x20a, 11, -1}, {0x20b, 11, 23}, {0x20c, 23, 7}, {0x20d, 11, 7}, {0x20e, 25, 23}, {0x20f, 26, 8},
    {0x210, 26, 8}, {0x211, 11, 23}, {0x212, 26, 8}, {0x213, 10, 7}, {0x214, 12, 7}, {0x216, 11, 7}, {0x217, 28, 10}, {0x218, 11, 7}, {0x219, 14, 8}, {0x21a, 26, 8}, {0x21b, 14, 8}, {0x21d, 27, 9}, {0x220, 11, 7}, {0x221, 24, 24}, {0x222, 13, 7}, {0x223, 14, 8}, {0x224, 26, 8},
    {0x225, 27, 9}, {0x226, 11, 10}, {0x227, 28, 10}, {0x228, 29, 10}, {0x229, 24, 7}, {0x22a, 26, 8}, {0x22b, 26, 8},
    {0x300, 15, 25}, {0x301, 35, 25}, {0x303, 30, 26}, {0x304, 30, 26}, {0x305, 30, 26}, {0x306, 30, 26}, {0x307, 30, 26}, {0x308, 30, 26}, {0x309, 30, 26}, {0x30a, 30, 11}, {0x30b, 34, 11}, {0x30c, 31, 27}, {0x30d, 30, 11}, {0x30e, 30, 26}, {0x30f, 33, 11},
    {0x310, -1, 11}, {0x311, 34, 11}, {0x312, 27, -1}, {0x315, 31, 7}, {0x316, 30, 7}, {0x317, 27, 12}, {0x318, 32, 7}, {0x31a, 32, 7}, {0x31b, -1, 28}, {0x31c, 27, 12}, {0x31d, 27, 12}, {0x320, 33, 29}, {0x321, 33, 29}, {0x325, 31, 7}, {0x326, 30, 26}, {0x327, 33, 7},
    {0x329, 30, 13}, {0x330, 14, 11}, {0x331, 14, 11}, {0x332, 34, 13}, {0x333, 35, 11},
};
// the pictures
const int kShotWide = 160, kShotHigh = 88, kShotBytes = kShotWide * kShotHigh * 2;
u32 gName[kSlots];          // the checksum of each file's head, 0 none
u32 gLoaded;                // the game that was loaded and has no picture yet
bool gWaiting;              // a file is being saved: the next new head gets the new picture
u16 gWhere[kSlots];         // the room each file was saved in
u16 gRoom, gShotRoom;       // the room Leon is in; the one whose picture was asked for last
int gSince = 300;           // frames since the last such picture
int gPlayed, gAsked;        // frames played in it; frames since it was asked for

void path(char* to, unsigned size, u32 name)
{
    if (name >> 16 == 0xFFFF) snprintf(to, size, "%s/memcard/shots/room-%03x.565", re4_data_dir(), (unsigned) name & 0xFFFF);
    else if (name) snprintf(to, size, "%s/memcard/shots/%08x.565", re4_data_dir(), (unsigned) name);
    else snprintf(to, size, "%s/memcard/shots/new.565", re4_data_dir());
}
const u32 kRoomShot = 0xFFFF0000u;  // | the room: the last picture of it (a checksum like that would only share it)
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
    if (n != 4 + kShotBytes || memcmp(line, "SHT2", 4)) {  // (SHT1, until 28.12.2026: some show the list itself)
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
// the newest picture also under this name
void give(u32 name)
{
    char from[1200], to[1200];
    path(from, sizeof(from), 0);
    path(to, sizeof(to), name);
    static char all[4 + kShotBytes];
    FILE* f = name ? fopen(from, "rb") : 0;
    const bool read = f && fread(all, 1, sizeof(all), f) == sizeof(all) && memcmp(all, "SHT2", 4) == 0;
    if (f) fclose(f);
    if (!read) {
        return;
    }
    if (FILE* o = fopen(to, "wb")) {
        const bool whole = fwrite(all, 1, sizeof(all), o) == sizeof(all);
        if (fclose(o) != 0 || !whole) unlink(to);
        else if (name >> 16 != 0xFFFF) re4_log("saved games: the picture of %08x", (unsigned) name);
    }
}

int gOpen = 1000;           // frames since the load or save screen was drawn last
bool cardOpen() { return gOpen < 30; }

bool gQuiet;                // the runtime test: no sounds are loaded
void sound(int no)
{
    if (!gQuiet) SndCall(0, (u16) no, 0, 0, 0, 0);
}

// The pictures of what matters on the way (DevJunior: "utiliza imágenes del gameplay que tomes de puntos importantes"): two
// seconds after a room was entered, a second and a half after an event ended, never two within ten seconds; for the room's games
// without their own, for one just loaded, and until the next one for a game saved at a chapter's end
void frameHook(unsigned)
{
    gSince += gSince < 300;
    gOpen += gOpen < 1000;
    if (gAsked > 0 && ++gAsked > 60) {
        gAsked = 0;
        give(kRoomShot | gShotRoom);
        if (gLoaded && shot(0, 0, 0)) {
            give(gLoaded);
        }
        gLoaded = 0;
    }
    // (28.12.2026, DevJunior: "en el primer nivel no toma bien la captura y pone la de la máquina de escribir": this hook came
    // with the first look at the list, so in a new game its two seconds in the room ran out while the list was open, and the
    // picture was the list's. Now it runs from the title on, and the open list stops the clock)
    if (cardOpen() || (pG && StaFlagChk(pG, STA_CARD_ACCESS))) {
        gPlayed = gPlayed > 15 && gPlayed < 60 ? 15 : gPlayed;
        return;
    }
    if (!pG || !pPL || pG->Rno0 != 3 || StaFlagChk(pG, STA_TITLE) || StaFlagChk(pG, STA_EVENT) || StaFlagChk(pG, STA_SUB_SCRN) || StaFlagChk(pG, STA_MOVIE_ON)) {
        if (pG && pG->Rno0 == 3 && StaFlagChk(pG, STA_EVENT) && gPlayed > 60) {
            gPlayed = 15;
        }
        return;
    }
    if (pG->room_id != gRoom) {
        gRoom = pG->room_id;
        gPlayed = 0;
    }
    if (++gPlayed == 60 && gSince < 300 && !gLoaded) {
        gPlayed = 59;
    } else if (gPlayed == 60) {
        gSince = 0;
        re4_gx_shot();
        gAsked = 1;
        gShotRoom = gRoom;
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
    for (unsigned i = 0; i < sizeof(kRooms) / sizeof(kRooms[0]); i++) {
        if (kRooms[i].room == h.room) {
            s.spot = kRooms[i].spot;
            if (s.mission >= 0 && kRooms[i].mission >= 0) s.mission = kRooms[i].mission;
        }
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
    s.threat = (signed char) (h.threat >= 1 && h.threat <= 10 ? h.threat : 0);
    if (h.chapter >= 4) {  // (from the church on)
        s.ashley = h.ashley;
        s.ashleyMost = h.ashleyMost;
    }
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

// title_scene.cpp hookFrames, from the title on
void re4_card_watch(void)
{
    static bool hooked;
    if (!hooked) {
        hooked = true;
        re4_add_frame_hook(frameHook);
    }
}
// health_bars.cpp hudOffWhy: the load or save screen shows
int re4_card_open(void)
{
    return cardOpen();
}

// Patch 1052, cCard::screenTrans, every frame of the load (0) and save (1) screen: the step it is in, the chosen place, the
// files' flags and heads
void re4_saved_list(int save, int step, int cursor, const u32* flags, u8* const* heads)
{
    re4_card_watch();
    gOpen = 0;
    const bool was = gReady;
    if (step == 3 || step == 6 || step == 7) {
        gLeft = false;
    }
    if (step == 0 || step == 1) {
        gLeft = false;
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
    gList.told = step != 2;  // (the game's own message stands over it: "saving", "saved")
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
            gWhere[i] = s.state == 1 ? h->room : 0;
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
    if (step == 3 && !save && gName[gList.cursor] && gLoaded != gName[gList.cursor] && !shot(gName[gList.cursor], 0, 0)) {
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

// Patch 1054, SceSetChapterEnd, before it fades: the last picture of the chapter
void re4_card_chapter_end(void)
{
    re4_gx_shot();
    gAsked = 1;
    gShotRoom = pG->room_id;
}

// title_scene.cpp: the desk into `to` (1024 x 472, RGB565)
int re4_card_desk(unsigned char* to)
{
    unsigned size = 0;
    const unsigned char* p = re4_card_scene_data(&size);
    return size > 8 && memcmp(p, "CSC2", 4) == 0 && (p[4] | p[5] << 8 | p[6] << 16 | (unsigned) p[7] << 24) == size - 8 && inflate(p + 8, size - 8, to, 1024 * 472 * 2);
}

// title_scene.cpp: the pictures of all games into `to` (640 x 440, RGB565): the game's own, else its room's
void re4_card_shots(unsigned char* to)
{
    const int stride = kShotWide * 4;
    memset(to, 0, stride * kShotHigh * 5 * 2);
    for (int i = 0; i < kSlots; i++) {
        u8* at = to + (i / 4) * (kShotHigh / 4) * (stride / 4) * 32 + (i % 4) * (kShotWide / 4) * 32;
        gList.slot[i].shot = gList.slot[i].state == 1 && ((gName[i] && shot(gName[i], at, stride)) || shot(kRoomShot | gWhere[i], at, stride));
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
    if (gList.over == 1 || gList.over > 2) {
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
    if (const int go = l.save || l.over ? 0 : re4_title_going()) {
        if (go == 1 && l.last >= 0) {
            if (l.cursor != l.last) return 100 + l.last;
            Key.trg |= KEY_A;
        } else {  // nothing to load: a new game
            re4_title_go(2);
            Key.trg |= KEY_B;
        }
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

// Patch 1052, cCard::dataSelect: ours instead of the game's question (3 load the chosen game? 4 save here? 5 save over it? 6 leave
// the screen?); 0 the game asks itself
int re4_card_ask(int what)
{
    if (!gReady || gAtTime < 0.0f || re4_title_classic()) {
        return 0;
    }
    gList.over = what;
    gList.yes = what != 5;
    gTap.store(0);
    return 1;
}
// ... every frame until it is answered: 0 not yet, 1 yes, 2 no, 9 yes to leaving; -1 the question is not ours
int re4_card_answer(void)
{
    CardList& l = gList;
    if (l.over < 3) {
        return -1;
    }
    const unsigned tap = gTap.exchange(0);
    const int at = tap ? re4_card_at((float) (tap & 0x7FFF) / 32767.0f, (float) (tap >> 15 & 0x7FFF) / 32767.0f) : -1;
    const int go = l.save ? 0 : re4_title_going();
    const bool yes = at == 200 || ((Key.trg & KEY_A) && l.yes) || (go == 1 && l.over == 3) || (go == 2 && l.over == 6), no = at == 201 || (Key.trg & (KEY_A | KEY_B));
    if (yes || no) {
        const int what = l.over;
        l.over = 0;
        if (yes && what == 3) re4_title_go(0);
        gLeft = yes && what == 6;
        return yes ? (what == 6 ? 9 : 1) : 2;
    }
    if (Key.trg & (KEY_LEFT | KEY_RIGHT)) {
        l.yes = !l.yes;
        sound(0x34);
    }
    return 0;
}

// Patch 1055, title.cpp, back from the load screen without a game: 1 the title can go on where it was (asked once)
int re4_card_left(void)
{
    const bool left = gLeft;
    gLeft = false;
    return left;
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
    h->kind = 1, h->mode = 6, h->chapter = 16, h->room = 0x320, h->cleared = 1, h->time.mday = 27, h->threat = 7, h->ashley = 500, h->ashleyMost = 600;
    flags[0] = flags[1] = flags[2] = 1;
    flags[3] = 3;
    re4_saved_list(0, 1, 0, flags, heads);
    bad |= re4_card_saved(1.0f) == 0 ? 0 : 2;
    re4_saved_list(0, 2, 1, flags, heads);
    const Saved &a = gList.slot[0], &b = gList.slot[1];
    bad |= a.state == 1 && a.chapter == 1 && a.section == 1 && a.kind == 2 && a.place == 0 && a.mission == 3 && a.level == 1 && a.month == 12 && a.gold == 12400 && a.round == 1 ? 0 : 4;
    bad |= b.chapter == 5 && b.section == 3 && b.place == 2 && b.mission == 29 && b.spot == 33 && b.threat == 7 && b.ashley == 500 && a.ashleyMost == 0 && b.level == 2 && b.round == 2 && gList.last == 1 ? 0 : 8;
    bad |= gList.slot[2].state == 2 && gList.slot[3].state == 2 && gList.slot[4].state == 0 ? 0 : 0x10;
    if (draw) {
        static const unsigned char kOver[4] = {0, 1, 2, 3};
        gList.over = kOver[draw - 1 & 3];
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
    // our questions: "load it?" stands on yes, "save over it?" on no, leaving answers 9; none open: the game's
    Key.trg = 0;
    bad |= re4_card_answer() == -1 && re4_card_ask(3) && re4_card_answer() == 0 ? 0 : 0x4000;
    Key.trg = KEY_A;
    bad |= re4_card_answer() == 1 && re4_card_ask(5) && re4_card_answer() == 2 && re4_card_ask(6) && re4_card_answer() == 9 ? 0 : 0x8000;
    Key.trg = KEY_B;
    bad |= re4_card_ask(4) && re4_card_answer() == 2 && re4_card_answer() == -1 ? 0 : 0x10000;
    // two players start: the latest save is gone to, chosen and taken by itself; without one the screen is left
    Key.trg = 0;
    re4_card_left();
    re4_title_go(1);
    re4_saved_list(0, 2, 0, flags, heads);
    re4_card_saved(1.05f);
    bad |= re4_card_keys() == 101 ? 0 : 0x100000;
    re4_saved_list(0, 2, 1, flags, heads);
    bad |= re4_card_keys() == 0 && (Key.trg & KEY_A) && re4_card_ask(3) ? 0 : 0x200000;
    Key.trg = 0;
    bad |= re4_card_answer() == 1 && re4_title_going() == 0 && !re4_card_left() ? 0 : 0x400000;
    re4_title_go(1);
    gList.last = -1;
    bad |= re4_card_keys() == 0 && (Key.trg & KEY_B) && re4_card_ask(6) ? 0 : 0x800000;
    Key.trg = 0;
    bad |= re4_card_answer() == 9 && re4_title_going() == 2 && re4_card_left() && !re4_card_left() ? 0 : 0x1000000;
    re4_title_go(0);
    // the desk is whole, the rooms in their order
    static u8 big[1024 * 472 * 2];
    bad |= re4_card_desk(big) ? 0 : 0x20000;
    for (unsigned i = 0; i < sizeof(kRooms) / sizeof(kRooms[0]); i++) {
        bad |= kRooms[i].spot < 36 && kRooms[i].mission < 30 && (i == 0 || kRooms[i].room > kRooms[i - 1].room) ? 0 : 0x80000;
    }
    re4_saved_list(0, 2, 19, flags, heads);
    bad |= size(gFrom - (cardTop(gList, 20) - kCardGap - kListLow + kListTop)) < 0.1f ? 0 : 0x1000;
    re4_saved_list(0, 0, 0, flags, heads);
    memset(gList.slot, 0, sizeof(gList.slot));
    memset(gName, 0, sizeof(gName));
    gQuiet = false;
    return bad | (re4_card_saved(2.0f) == 0 ? 0 : 0x2000);
}

}  // extern "C"
