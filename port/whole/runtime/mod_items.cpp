// Item models of the mods, and the backpack the merchant sells (DevJunior, 23.12.2026: "modificar los modelos de las
// plantas medicinales, tanto en el juego como inventario ... una mochila, quiero que sea un mod de accesorio pero que
// pueda ponerse al mismo tiempo que las armas y lo compres con el buhonero ... un nuevo modelo de pesetas"; patches 1019, 1020).
// Compiled with the game's flags into libre4_main.
//
// An item is drawn from three places: the room's ITM block (item_model.cpp), the case's and the shop's piece
// (ss_pzzl.dat, puzzle.cpp searchItemModelData) and the examine view (SS/item/idmXXX, ss_main.cpp). A mod pack may hold
// items/<name>.dat (port/tools/mod_items.py), any number of packs at once: "ITM1", the number of rows, the place of an archive
// (as em/salvador.dat: BIN and TPL entries, big-endian); a row: item, kind (0 in the rooms, 1 the piece, 2 the examine view, 3
// worn by Leon), Leon's costume (kind 3), entries of model and textures. Read once into the mods' place.
//
// The backpack is the item kPack, no item of the disc: for sale while a pack brings its worn models and Leon has none; its
// price, name and text are here. Worn, it is one more model of Leon's body (cModel::addModel, as his jacket), on his
// skeleton: it moves with him in every frame, in the menus and the cutscenes. The weapon on the back lies under it
// (runtime/wardrobe.cpp measures his back without it).
#include "shop_file.h"
#include "types.h"
#include "global.h"
#include "dvd.h"
#include "item.h"
#include "merchant.h"
#include "mes.h"
#include "model.h"
#include "player.h"

#include <stdio.h>
#include <string.h>

#include "re4_runtime.h"

extern "C" void re4_log(const char* fmt, ...);
extern "C" int re4_mod_items_count(void);  // runtime/dvd.cpp
extern "C" const char* re4_mod_items_path(int i);
extern "C" void* re4_mod_place_alloc(unsigned long size, const char* what);  // runtime/mod_place.cpp
extern "C" int re4_mod_em_release(const void* p);
extern "C" unsigned re4_mod_try(void);  // runtime/mod_place.cpp: the number of the room, a pack not read is tried again in the next

extern "C" int re4_backpack_is(const void* model);
extern "C" int re4_backpack_model(void* model, int where, void** bin, void** tpl);

namespace {

const int kPack = 0x11;       // an item number the disc does not use (item.cpp itemInfo: its default, one a slot)
const int kPrice = 30;        // x 10 pesetas (DevJunior, 18:52: "que cueste unos 300 pesetas", for the first visit)
const long kMost = 0x400000;  // one file at most
const int kRows = 64;

struct Row {
    u16 item;
    u8 kind, costume;
    void* bin;
    void* tpl;
};
Row gRow[kRows];
int gRows;
char gRead[8][1600];  // the files read (one that failed counts as read)
int gReads;
unsigned gMissed[8];  // the room it could not be read in (re4_mod_try), 0: read, or no item file

u32 be32(const u8* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

u16 be16(const u8* p)
{
    return (u16) (p[0] << 8 | p[1]);
}

// Whether the file came in whole (then it is not tried again, right or not)
bool readFile(const char* path)
{
    FILE* f = re4_mod_fopen(path);
    long size = -1;
    if (f && fseek(f, 0, SEEK_END) == 0) {
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
    }
    u8* place = 0;
    if (f && size >= 0x80 && size <= kMost) {
        place = (u8*) re4_mod_place_alloc((unsigned long) size, "a mod's items (items/*.dat)");
    }
    const bool whole = place && fread(place, 1, (size_t) size, f) == (size_t) size;
    if (f) {
        fclose(f);
    }
    // everything is checked before the converter turns the archive: rows, entries, their kinds
    u32 rows = 0, at = 0, n = 0;
    bool ok = whole && memcmp(place, "ITM1", 4) == 0;
    if (ok) {
        rows = be32(place + 4);
        at = be32(place + 8);
        ok = rows >= 1 && rows <= (u32) kRows && at >= 0x10 + rows * 8 && !(at & 31) && at + 0x20 <= (u32) size;
    }
    if (ok) {
        n = be32(place + at);
        ok = n >= 2 && n <= 128 && at + 0x10 + n * 8 <= (u32) size;
    }
    for (u32 i = 0; ok && i < n; i++) {
        const u32 o = be32(place + at + 0x10 + i * 4);
        ok = !(o & 31) && o >= 0x10 + n * 8 && at + o + 0x20 <= (u32) size;
    }
    struct Raw {
        u16 item, bin, tpl;
        u8 kind, costume;
    } raw[kRows];
    u32 ofs[128];
    for (u32 i = 0; ok && i < rows; i++) {
        const u8* r = place + 0x10 + i * 8;
        Raw& w = raw[i];
        w.item = be16(r);
        w.kind = r[2];
        w.costume = r[3];
        w.bin = be16(r + 4);
        w.tpl = be16(r + 6);
        const u8* tag = place + at + 0x10 + n * 4;
        ok = w.kind <= 3 && w.bin < n && w.tpl < n && memcmp(tag + w.bin * 4, "BIN", 4) == 0 && memcmp(tag + w.tpl * 4, "TPL", 4) == 0;
    }
    if (!ok) {
        re4_log("items: %s is no item file, or there is no room (%ld bytes): the game's own models", path, size);
        if (place) {
            re4_mod_em_release(place);
        }
        return whole;
    }
    for (u32 i = 0; i < n; i++) {
        ofs[i] = be32(place + at + 0x10 + i * 4);
    }
    DvdHeader h;
    memset(&h, 0, sizeof(h));
    h.type = TRANS_MRAM;
    h.size = (u32) size - at;
    h.dest = (u32) (unsigned long) (place + at);
    re4_formats_part_loaded("mods/items.drs", 0, 0, &h, (unsigned) (unsigned long) (place + at));
    for (u32 i = 0; i < rows && gRows < kRows; i++) {
        Row& r = gRow[gRows++];
        r.item = raw[i].item;
        r.kind = raw[i].kind;
        r.costume = raw[i].costume;
        r.bin = place + at + ofs[raw[i].bin];
        r.tpl = place + at + ofs[raw[i].tpl];
    }
    re4_log("items: %s: %u models, %ld bytes at %p", path, (unsigned) rows, size, (void*) place);
    return true;
}

void load()
{
    for (int i = 0; i < re4_mod_items_count(); i++) {
        const char* path = re4_mod_items_path(i);
        bool have = false;
        for (int k = 0; k < gReads; k++) {
            if (strcmp(gRead[k], path) == 0) {
                have = true;
                if (gMissed[k] && gMissed[k] != re4_mod_try()) {
                    gMissed[k] = readFile(path) ? 0 : re4_mod_try();
                }
            }
        }
        if (!have && gReads < 8) {
            snprintf(gRead[gReads++], sizeof(gRead[0]), "%s", path);
            gMissed[gReads - 1] = readFile(path) ? 0 : re4_mod_try();
        }
    }
}

// the last file's row wins, as with the packs' other files
const Row* find(int item, int kind, int costume)
{
    load();
    const Row* any = 0;
    for (int i = gRows - 1; i >= 0; i--) {
        const Row& r = gRow[i];
        if (r.item == item && r.kind == kind) {
            if (r.costume == costume) {
                return &r;
            }
            any = any ? any : &r;
        }
    }
    return any;
}

bool story()
{
    return pG && pG->pl_type == 0 && !SysFlagChk(pG, SYS_OMAKE_ADA_GAME) && !SysFlagChk(pG, SYS_OMAKE_ETC_GAME);
}

// Leon has the backpack (its room in the case counts, shown or not)
const Row* had()
{
    if (!story() || !find(kPack, 3, 0) || ItemMgr.num(kPack, 0) == 0) {
        return 0;
    }
    return find(kPack, 3, pG->pl_costume == 3 ? 1 : pG->pl_costume);
}

// (DevJunior, 26.12.2026: "requerimos una función en el inventario para hacer la mochila invisible") hidden: the item's `lv`, which
// only weapons use, is kHidden; saved with the item (patch 1023, in the slot's `bullet`). An older save: 0, shown
const u16 kHidden = 1;

bool hidden()
{
    const cItem* p = ItemMgr.search(kPack);
    return p && p->lv == kHidden;
}

// ... and is to be seen on him
const Row* worn()
{
    const Row* r = had();
    return r && !hidden() ? r : 0;
}

// Takes every model of a backpack off `m`, whose models are of the pool in use (cModel::mm); how many
int takeOff(cModel* m)
{
    int n = 0;
    for (cModelInfo* i = m->pModelInfo; i;) {
        cModelInfo* const next = i->pList;
        if (re4_backpack_is(i->model_addr)) {
            n += m->deleteModelInfo(i);
        }
        i = next;
    }
    return n;
}

// Its name and text in the game's language (pSys->language: 2 English, 3 German, 4 French, 5 Spanish, 6 Italian); only
// letters the message font has at known places ('A' at 39, 'a' at 65)
u16 gText[2][96];

u16* text(int which, int lang)
{
    static const char* const kText[2][5] = {
        {"Combat Backpack", "Kampfrucksack", "Sac de combat", "Mochila de combate", "Zaino da combattimento"},
        {"Makes room for more items\nWorn over the long weapon", "Mehr Platz im Koffer\nWird auf dem Gewehr getragen",
         "Donne plus de place aux objets\nSe porte par dessus le fusil",
         "Aumenta el espacio del inventario\nSe lleva encima del arma larga",
         "Aumenta lo spazio degli oggetti\nSi porta sopra il fucile"}};
    const char* c = kText[which][lang < 2 || lang > 6 ? 0 : lang - 2];
    u16* o = gText[which];
    int n = 0;
    if (which) {
        o[n++] = 0;  // page start
    }
    for (; *c && n < 94; c++) {
        if (*c == '\n') {
            o[n++] = 3;
        } else if (*c >= 'A' && *c <= 'Z') {
            o[n++] = (u16) (0x80 + 39 + (*c - 'A'));
        } else if (*c >= 'a' && *c <= 'z') {
            o[n++] = (u16) (0x80 + 65 + (*c - 'a'));
        } else if (*c == ' ') {
            o[n++] = 0x80;
        }
    }
    o[n++] = 1;  // end
    return o;
}

}  // namespace

extern "C" {

// mod_preload.cpp: read now if it is not yet; 1 there, 0 no pack has one, -1 it could not be read (tried again)
int re4_items_preload(void)
{
    load();
    for (int i = 0; i < gReads; i++) {
        if (gMissed[i]) {
            return -1;
        }
    }
    return gRows > 0;
}

// Patch 1019 (item_model.cpp, puzzle.cpp, ss_main.cpp): the mods' model of an item (kinds above); 0: the game's own
int re4_mod_item_model(int item, int kind, void** bin, void** tpl)
{
    const Row* r = find(item, kind, 0);
    if (!r) {
        return 0;
    }
    *bin = r->bin;
    *tpl = r->tpl;
    return 1;
}

// Patch 1019 (puzzle.cpp searchItemModelData): the piece's pair as the table keeps it (two 32-bit words); 0 the disc's
unsigned* re4_mod_item_piece(int item)
{
    static unsigned pair[2];
    void *b, *t;
    if (!re4_mod_item_model(item, 1, &b, &t)) {
        return 0;
    }
    pair[0] = (unsigned) (unsigned long) b;
    pair[1] = (unsigned) (unsigned long) t;
    return pair;
}

// Patch 1020 (merchant.cpp): the backpack on the Buy list: its row when it is this item (0: another item) ...
void* re4_backpack_price(int item)
{
    static PRICE_INFO row;
    if (item != kPack || !find(kPack, 3, 0)) {
        return 0;
    }
    row.id = kPack;
    row.price = kPrice;
    row.unit = 1;
    return &row;
}

// ... and whether it is for sale: 1 while Leon has none, 0 sold, -1 no such thing here
int re4_backpack_stock(void)
{
    if (!story() || !find(kPack, 3, 0)) {
        return -1;
    }
    return ItemMgr.num(kPack, 0) == 0;
}

// Patch 1020 (mes.cpp MessageData::getAddr): its name (type 3) and text (type 2) in the tables of the items, which the
// messages' number tells apart from the other files' (an entry for every item)
unsigned short* re4_backpack_text(int no, int type, int count, int lang)
{
    if (no != kPack || (type != 2 && type != 3) || count < 0xF0 || !find(kPack, 3, 0)) {
        return 0;
    }
    return text(type == 2, lang);
}

// Patch 1020 (sscrn.cpp): 1 when what Leon wears is not what he has (bought in this menu): his body is made anew
int re4_backpack_changed(void)
{
    if (re4_vest_changed()) {  // the armour from the cheat page (vest.cpp)
        return 1;
    }
    const Row* r = worn();
    bool on = false;
    for (const cModelInfo* i = pPL ? pPL->pModelInfo : 0; i; i = i->pList) {
        for (int k = 0; k < gRows; k++) {
            on |= gRow[k].kind == 3 && (void*) i->model_addr == gRow[k].bin;
        }
    }
    return story() && on != (r != 0);
}

// Patch 1020: the backpack's model for a body of Leon's (where: 0 the player, 1 the menus' figure, 2 a cutscene's body): 1 when
// it is to be hung on it: he has one, the body stands on his skeleton and does not wear it yet
int re4_backpack_model(void* model, int where, void** bin, void** tpl)
{
    cModel* m = (cModel*) model;
    const Row* r = worn();
    if (!m || !m->pModelInfo || !r) {
        return 0;
    }
    const cModelData* own = (const cModelData*) r->bin;
    if (m->nParts < own->nParts) {
        re4_log("items: the backpack needs %u joints, this body has %u", (unsigned) own->nParts, (unsigned) m->nParts);
        return 0;
    }
    for (const cModelInfo* i = m->pModelInfo; i; i = i->pList) {
        if ((void*) i->model_addr == r->bin) {
            return 0;
        }
    }
    static int said;
    if (said++ < 12) {
        re4_log("items: the backpack on Leon (%s, costume %d)", where == 0 ? "game" : where == 1 ? "menu" : "cutscene", (int) pG->pl_costume);
    }
    *bin = r->bin;
    *tpl = r->tpl;
    return 1;
}

// ... hung on it, in the game's pool of models (the menus have their own: ss_model.cpp does it there)
void re4_backpack_wear(void* model, int where)
{
    void *bin, *tpl;
    if (!re4_backpack_model(model, where, &bin, &tpl)) {
        return;
    }
    cModelInfo* info = ModInfoMgr.create(bin, tpl);
    if (!info) {
        re4_log("items: no room for the backpack's model");
        return;
    }
    ((cModel*) model)->addModel(info);
}

// free_move.cpp re4_player_after_routine, each frame while he moves (DevJunior, 26.12.2026: "me puse la mochila y no aparece de
// inmediato hasta pasar de zona"): the sub screen's end makes his body anew only on some ways out (the merchant's is not one),
// so it was hung on him at the next room's start. Now on the first frame he has it, before his matrices are made.
// Hidden in the case (re4_backpack_toggle) it goes the same way.
// Returns whether it was put on (the runtime test)
int re4_backpack_frame(void* player)
{
    if (!player || player != (void*) pPL || !had() || StaFlagChk(pG, STA_SUB_SCRN) || StaFlagChk(pG, STA_EVENT)) {
        return 0;
    }
    if (hidden()) {
        if (takeOff((cModel*) player)) {
            re4_log("items: the backpack off Leon (hidden)");
        }
        return 0;
    }
    static unsigned last;
    if (pG->Frame_cnt - last < 15u && pG->Frame_cnt >= last) {
        return 0;  // (looked for twice a second; no line a frame in the log if there is no room for it)
    }
    last = pG->Frame_cnt;
    const cModelInfo* before = ((cModel*) player)->pModelInfo;
    int n = 0, now = 0;
    for (const cModelInfo* i = before; i; i = i->pList) {
        n++;
    }
    re4_backpack_wear(player, 0);
    for (const cModelInfo* i = before; i; i = i->pList) {
        now++;
    }
    return now > n;
}

// Patch 1020 (sscrn.cpp SubScreenRoomInit, ss_shop.cpp buyItem; DevJunior, 23.12.2026, 18:52: "y te ofrezca un espacio extra en
// el inventario"): the case's size (0..3: 60, 77, 96, 120 cells) by the cases he has, one step more with the backpack;
// `size` (the game's own) without it. Counted from the items each time: the rooms call it again and again.
int re4_backpack_case(int size)
{
    if (!had()) {
        return size;
    }
    const int own = ItemMgr.search(0x7F) ? 3 : ItemMgr.search(0x7E) ? 2 : ItemMgr.search(0x7D) ? 1 : 0;
    return own < 3 ? own + 1 : 3;
}

// Patch 1043 (ss_pzzl.cpp, the case with the cursor free): 0 Leon has no backpack, 1 it is shown, 2 hidden (the hint's word)
int re4_backpack_state(void)
{
    return !had() ? 0 : hidden() ? 2 : 1;
}

// ... R: shown or hidden, on the menus' figure (`figure`, 0: none) at once and on his body when the menu closes. Whether it did
int re4_backpack_toggle(void* figure)
{
    cItem* p = had() ? ItemMgr.search(kPack) : 0;
    if (!p) {
        return 0;
    }
    p->lv = p->lv == kHidden ? 0 : kHidden;
    re4_log("items: the backpack %s", p->lv ? "hidden" : "shown");
    cModel* const m = (cModel*) figure;
    if (m && m->pModelInfo) {
        void *bin, *tpl;
        if (p->lv) {
            takeOff(m);
        } else if (re4_backpack_model(m, 1, &bin, &tpl)) {
            cModelInfo* const info = cModel::mm->create(bin, tpl);
            if (info) {
                m->addModel(info);
            }
        }
    }
    return 1;
}

// runtime/wardrobe.cpp: one of the backpack's models (the weapon on the back lies under it)
int re4_backpack_is(const void* model)
{
    for (int k = 0; k < gRows; k++) {
        if (gRow[k].kind == 3 && gRow[k].bin == model) {
            return 1;
        }
    }
    return 0;
}

// For the runtime test: bought, hidden, saved and loaded, shown again: seen on him or not, its room in the case in both. 0: as it
// should be
int re4_backpack_hide_test(void)
{
    static cItem items[4];
    alignas(16) static u8 save[0x1000];
    cItem* const keep = ItemMgr.m_pItem;
    const int keepN = ItemMgr.m_array_num, keepType = pG->pl_type, keepWorn = pG->pl_costume;
    load();
    const int rows = gRows;
    const Row first = gRow[0];
    gRows = 1;  // a pack's row of the backpack, for the story's first outfit
    memset(&gRow[0], 0, sizeof gRow[0]);
    gRow[0].item = kPack;
    gRow[0].kind = 3;
    memset(items, 0, sizeof items);
    memset(save, 0, sizeof save);
    ItemMgr.m_pItem = items;
    ItemMgr.m_array_num = 4;
    pG->pl_type = pG->pl_costume = 0;
    int bad = 0;
    bad |= re4_backpack_state() != 0 || re4_backpack_toggle(0) || re4_backpack_case(0) != 0 ? 1 : 0;
    items[1].flags = 1;
    items[1].id = kPack;
    items[1].num = 1;
    bad |= re4_backpack_state() != 1 || !worn() || re4_backpack_case(0) != 1 ? 2 : 0;
    bad |= !re4_backpack_toggle(0) || re4_backpack_state() != 2 || worn() || re4_backpack_case(0) != 1 ? 4 : 0;
    ItemMgr.save(save);
    memset(items, 0, sizeof items);
    ItemMgr.load(save);
    bad |= items[1].id != kPack || items[1].num != 1 || re4_backpack_state() != 2 ? 8 : 0;
    bad |= re4_backpack_stock() != 0 ? 16 : 0;
    bad |= !re4_backpack_toggle(0) || re4_backpack_state() != 1 || !worn() ? 32 : 0;
    gRow[0] = first;
    gRows = rows;
    pG->pl_type = keepType;
    pG->pl_costume = keepWorn;
    ItemMgr.m_pItem = keep;
    ItemMgr.m_array_num = keepN;
    return bad;
}

// For the runtime test: the rows read, and a row's points (0: none)
int re4_mod_items_probe(int row, int* item, int* kind)
{
    load();
    if (row < 0) {
        return gRows;
    }
    if (row >= gRows) {
        return 0;
    }
    *item = gRow[row].item;
    *kind = gRow[row].kind;
    return (int) ((const cModelData*) gRow[row].bin)->nVtx;
}

}  // extern "C"
