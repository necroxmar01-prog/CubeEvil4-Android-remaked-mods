// Keys and the pieces of the puzzles used where they belong, as in the 2023 remake (DevJunior, 02.01.2027: "quiero hacer un sistema de
// uso de llaves y cosas de los acertijos y puertas al estilo remake, que no tenga que ir a otra interfaz y pueda completarlos", with a
// video of the remake's church puzzle). Compiled with the game's flags into libre4_main; on with the app's "Remake movement".
//
// At a locked door, a statue, an altar ... the rooms look at it (SceUpCut, the camera at the place) and, when Leon holds what fits, open
// the key items' screen from the event (SubScreenOpen(SS_OPEN_ITEM, SS_ATTR_EVENT), over twenty places). Patch 1073 (sscrn.cpp
// SubScreenCall) runs re4_key_bar_task in that screen's task slot instead: the picture stays at the place, a row of the key items lies
// over it, left and right choose, A uses, B leaves. The room's own script waits for the item (ItemMgr.check) and goes on as it does after
// the screen; the event ends as SubScreenExit ends it.
//  - What fits comes first and is chosen (ItemMgr's "available" bits, set by the room's "use" areas); the other key items follow, and
//    using one of them says no.
//  - Halves that make the piece asked for (the door of r104, the insignia of r20b): either half fits, they are put together first.
//  - Nothing that fits: the game's own screen, as before.
//  - The item's name in the game's own words and language (sce_at.cpp re4_key_bar_name, the quick pick-up's short message).
// The row is drawn by the app (core_mode.cpp keyBarBuild, pictures of the discs' own item models): Re4CoreSnapshot::codec is 0x8000 | a
// number that changes with the row; re4_core_cheat_action(56 + place) gives the item there (bit 8 fits, 9 chosen, 10 just refused, 11 there).
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "sscrn.h"
#include "item.h"
#include "mes.h"
#include "pad.h"
#include "snd.h"
#include "sce.h"
#include "sce_sys.h"
#include "scheduler.h"

#include <atomic>

extern "C" void re4_log(const char* fmt, ...);
extern "C" int re4_move_on(void);          // runtime/locomotion.cpp
extern "C" void re4_key_bar_name(int id);  // game/sce_at.cpp (patch 1073)
extern GLOBAL_WK* pG;
int itemCombine(ITEM_ID srcA, ITEM_ID srcB, u16* dst);  // game/item.cpp

namespace {

const int kMost = 24;  // key items looked at
const int kShown = 7;  // places the app draws, the chosen one among them

struct Entry {
    u16 id;
    u16 with, makes;  // the other half and what both make, 0: none
    bool fits;
};
Entry gEntry[kMost];
int gCount, gAt, gRefused;
std::atomic<int> gPlace[kShown];
std::atomic<int> gShows(0);  // 0, or 0x8000 | the number of the row as it is
int gSerial;

// (the first word of ItemMgr: one bit an item, "usable here")
bool usable(int id)
{
    u32* const bits = *(u32**) &ItemMgr;
    return bits && id >= 0 && id < 0x100 && (bits[id >> 5] & (0x80000000u >> (id & 31)));
}

bool isKey(int id)
{
    ITEM_INFO info;
    itemInfo((ITEM_ID) id, &info);
    return info.type == 0 || info.type == 7;
}

// The items into the row, what fits first; how many fit
int gather(const u16* held, int n)
{
    gCount = 0;
    int fits = 0;
    for (int turn = 0; turn < 2; turn++) {
        for (int i = 0; i < n && gCount < kMost; i++) {
            Entry e = {held[i], 0, 0, usable(held[i])};
            for (int j = 0; !e.fits && j < n; j++) {
                u16 makes = 0;
                if (j != i && itemCombine((ITEM_ID) held[i], (ITEM_ID) held[j], &makes) && usable(makes)) {
                    e.with = held[j];
                    e.makes = makes;
                    e.fits = true;
                }
            }
            if (e.fits != (turn == 0) || (!e.fits && !isKey(e.id))) {
                continue;
            }
            gEntry[gCount++] = e;
            fits += e.fits;
        }
    }
    return fits;
}

int heldNow(u16* ids, int most)
{
    int n = 0;
    for (int i = 0;; i++) {
        cItem* p = ItemMgr.at(i);
        if (!p) {
            break;
        }
        if (n < most && p->num != 0 && p->id < 0x100 && ItemMgr.search(p->id) == p) {  // (of its kind the first, of who plays)
            ids[n++] = p->id;
        }
    }
    return n;
}

// The row as the app draws it: a window of kShown about the chosen one
void publish()
{
    int from = gAt - kShown / 2;
    if (from > gCount - kShown) from = gCount - kShown;
    if (from < 0) from = 0;
    for (int k = 0; k < kShown; k++) {
        const int i = from + k;
        gPlace[k].store(i < gCount ? 0x800 | gEntry[i].id | (gEntry[i].fits ? 0x100 : 0) | (i == gAt ? 0x200 : 0) | (i == gAt && gRefused ? 0x400 : 0) : 0);
    }
    gSerial = (gSerial + 1) & 0x7FFF;
    gShows.store(0x8000 | gSerial);
}

bool use(const Entry& e)
{
    int id = e.id;
    if (!e.fits) {
        return false;
    }
    if (e.makes) {
        cItem* a = ItemMgr.search(e.id);
        cItem* b = ItemMgr.search(e.with);
        if (!a || !b || !ItemMgr.combine(a, b, 0)) {
            return false;
        }
        re4_log("key bar: items 0x%x and 0x%x put together: 0x%x", (unsigned) e.id, (unsigned) e.with, (unsigned) e.makes);
        id = e.makes;
    }
    ItemMgr.setToWhom(0);
    return ItemMgr.use(ItemMgr.search((u16) id)) == 1;
}

}  // namespace

extern "C" {

// Patch 1073, sscrn.cpp SubScreenCall: 1 the row takes this screen's place
int re4_key_bar_takes(int type, int attr)
{
    if (type != SS_OPEN_ITEM || !(attr & SS_ATTR_EVENT) || !re4_move_on()) {
        return 0;
    }
    u16 ids[kMost * 2];
    const int fits = gather(ids, heldNow(ids, kMost * 2));
    gAt = 0;
    gRefused = 0;
    if (!fits) {
        re4_log("key bar: nothing that fits here (r%03x): the game's own screen", pG->room_id);
    }
    return fits > 0;
}

// In the sub screen's task slot; ends as SubScreenExit does for a screen of an event
void re4_key_bar_task(void)
{
    re4_log("key bar: r%03x, %d items, first 0x%x", pG->room_id, gCount, (unsigned) gEntry[0].id);
    SndCall(0, 4, 0, 0, 0, 0);
    publish();
    TaskSleep(1);  // (the press that closed the look at the place is not the row's)
    for (;;) {
        bool now = false;
        if (gRefused > 0 && --gRefused == 0) {
            now = true;
        }
        if (Key.trg & 0x40000000) {
            SndCall(0, 5, 0, 0, 0, 0);
            re4_log("key bar: left");
            break;
        }
        if (Key.trg & 0x80000000) {
            if (use(gEntry[gAt])) {
                SndCall(0, 8, 0, 0, 0, 0);
                re4_log("key bar: item 0x%x used", (unsigned) gEntry[gAt].id);
                break;
            }
            SndCall(0, 7, 0, 0, 0, 0);
            gRefused = 20;
            now = true;
        }
        const int step = gCount < 2 ? 0 : (Key.rep & 0x08000000) ? -1 : (Key.rep & 0x04000000) ? 1 : 0;
        if (step) {
            gAt = (gAt + step + gCount) % gCount;
            gRefused = 0;
            SndCall(0, 0xA, 0, 0, 0, 0);
            now = true;
        }
        if (now) {
            publish();
        }
        re4_key_bar_name(gEntry[gAt].id);
        TaskSleep(1);
    }
    gShows.store(0);
    SubScreenWk.open_flag = SS_OPEN_NULL;
    SubScreenWk.attr_flag = SS_ATTR_NULL;
    StaFlagOn(pG, STA_SSCRN_ENABLE);
    StaFlagOff(pG, STA_SSCRN_REQUEST);
    SceEventEnd(0);
    TaskExit();
}

// core_bridge.cpp, touch_scene.cpp: 0x8000 | the row's number, 0 none
int re4_key_bar_shows(void)
{
    // the room went while it was up (game over, a new room): its task is gone with it
    if (gShows.load() && (!pG || pG->Rno0 != 3 || !(SubScreenWk.open_flag & SS_OPEN_ITEM))) {
        gShows.store(0);
    }
    return gShows.load();
}

// core_api.cpp, 56..62; any thread
int re4_key_bar_place(int k) { return k >= 0 && k < kShown ? gPlace[k].load() : 0; }

// (the runtime test) bits: what was answered wrong
int re4probe_key_bar(void)
{
    int bad = 0;
    u32** const bits = (u32**) &ItemMgr;
    u32* const was = *bits;
    u32 mine[8] = {0};
    *bits = mine;
    const u16 held[] = {0x3B, 0xA4, 0xA5, 0x01};
    bad |= gather(held, 4) != 0 ? 1 : 0;
    mine[0x3B >> 5] |= 0x80000000u >> (0x3B & 31);
    bad |= gather(held, 4) != 1 || gEntry[0].id != 0x3B || gEntry[0].makes || gCount != 3 ? 2 : 0;
    mine[0x3B >> 5] = 0;
    mine[0xA6 >> 5] |= 0x80000000u >> (0xA6 & 31);
    bad |= gather(held, 4) != 2 || gEntry[0].id != 0xA4 || gEntry[0].with != 0xA5 || gEntry[0].makes != 0xA6 || gEntry[1].id != 0xA5 ? 4 : 0;
    gAt = 1;
    gRefused = 0;
    publish();
    bad |= re4_key_bar_place(0) != (0x900 | 0xA4) || re4_key_bar_place(1) != (0xB00 | 0xA5) || re4_key_bar_place(2) != (0x800 | 0x3B) || re4_key_bar_place(3) != 0 ? 8 : 0;
    gShows.store(0);
    gCount = gAt = 0;
    *bits = was;
    return bad;
}

}  // extern "C"
