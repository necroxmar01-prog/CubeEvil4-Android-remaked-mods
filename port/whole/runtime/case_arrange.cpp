// Mods: "Arrange the case" (wish of DevJunior, 25.11.2026: "an option to arrange the case automatically, so that the
// things fall into place"; "when the user wants, with an option"; "it has to be an option inside the inventory").
//
// Patch 0953 (Sscrn/ss_pzzl.cpp PieceSelect::move): on the case screen, with the cursor free (no item in hand), Z
// (R1 on the Retroid) calls re4_case_arrange on the live pzlPlayer: the case's items are taken out and put back the
// largest first, each at the first place from the top left that takes it, upright or turned a quarter (as PutInCase
// puts a picked-up item, puzzle.cpp), so that the free room ends up together at the bottom right; then the items left
// on the side space go into the case where they fit. Nothing changes when the case's own items do not all fit back
// (then the old places stay). The models follow by themselves: pieceModelDisp places every piece each frame.
#include "re4_runtime.h"

#include <string.h>

#include "puzzle.h"
#include "model.h"
#include "obj.h"
#include "pl_wep.h"
#include "player.h"
#include "item.h"
#include "mes.h"
#include "trans_ot.h"
#include "global.h"
#include "main.h"
#include "dvd.h"
#include <dolphin/dvd.h>
#include <math.h>
#include <stdint.h>

#include <atomic>
#include <stdio.h>

extern MessageFont MesFont[4];  // src/game/mes.cpp
extern MessageControl cMes;
void messageTrans(MSG_QUE* q);  // src/game/mes.cpp: one glyph (the OT's callback)

namespace {

struct Was {
    pzlPiece* p;
    f32 x, y;
    s8 orient;
};

}  // namespace

extern "C" int re4_stack_items(void);  // runtime/cheats.cpp (patch 0254)
extern "C" int re4_stack_kind(int id, int type);
extern "C" int re4_stack_merge(cItem* a, cItem* b);
int re4_case_pack(pzlBoard* board, pzlPiece** pieces, int n, int need, bool* in);  // runtime/case_sort.cpp

// (DevJunior, 26.11.2026: "if the user has the stack option on, the stacks combine by themselves with that move") with
// the cheat "Stack items" on, the ammo of one kind (item type 2, as the cheat stacks only ammo) is put together first,
// in the case and on the side space: the game's own combine (cItemMgr::combine, as dropping one box on another does),
// up to the slot's most (itemMaxNum: the cheat's value); emptied boxes leave the case (rehash). The item being picked up
// (the extra piece) stays apart. Returns how many boxes were emptied.
// (DevJunior, 22.12.2026: "el inventario no stackea con el botón de autoacomodar las plantas medicinales u
// combinaciones") all the cheat stacks: the grenades too, and the recovery items (herbs, their mixes, sprays, eggs, fish)
// of one kind onto one stack, never mixed with one another (re4_stack_merge, not the game's combine: green + green stays
// two green ones).
static int mergeStacks(pzlPlayer* pl)
{
    if (re4_stack_items() <= 0) {
        return 0;
    }
    int emptied = 0;
    for (int i = 0; i < pl->pieceMax(); i++) {
        pzlPiece* p = pl->pieceAt(i);
        if (p->isEmpty() || !p->isAlive() || p == pl->pieceExtra() || !p->item || p->item->isEmpty()) {
            continue;
        }
        const int type = itemType(p->item->id);
        if (!re4_stack_kind(p->item->id, type)) {
            continue;
        }
        for (int j = i + 1; j < pl->pieceMax() && !p->item->isEmpty(); j++) {
            pzlPiece* q = pl->pieceAt(j);
            if (q->isEmpty() || !q->isAlive() || q == pl->pieceExtra() || !q->item || q->item->isEmpty() ||
                q->item->id != p->item->id) {
                continue;
            }
            cItem *a = p->item, *b = q->item;
            if (b == ItemMgr.weapon()) {  // the grenade in his hands keeps its slot
                a = q->item;
                b = p->item;
            }
            if (type == 6) {
                if (!re4_stack_merge(a, b)) {
                    continue;
                }
                if (b->num == 0) {
                    ItemMgr.erase(b);
                }
            } else if (!ItemMgr.combine(a, b, 0)) {
                continue;
            }
            emptied += b->isEmpty() ? 1 : 0;
        }
    }
    if (emptied) {
        pl->rehash();
        re4_log("case: stacks put together, %d slots emptied", emptied);
    }
    return emptied;
}

static void back(pzlBoard* b, const Was& w)
{
    w.p->orientation(w.orient);
    w.p->m_pos_x = w.x;
    w.p->m_pos_y = w.y;
    b->putPiece(w.p);
}

// 1 = something moved
int re4_case_arrange(pzlPlayer* pl)
{
    if (pl == 0 || pl->pieceInHand()) {
        return 0;
    }
    const int merged = mergeStacks(pl);
    pzlBoard* b = pl->boardPtr();
    pzlBoard* space = pl->spacePtr();
    Was was[64];
    Was side[64];
    int n = 0, ns = 0;
    for (int i = 0; i < pl->pieceMax(); i++) {
        pzlPiece* p = pl->pieceAt(i);
        if (p->isEmpty() || !p->isAlive()) {
            continue;
        }
        Was* w = 0;
        if (b->search(p) && n < 64) {
            w = &was[n++];
        } else if (space->search(p) && ns < 64) {
            w = &side[ns++];
        } else {
            continue;
        }
        w->p = p;
        w->x = p->m_pos_x;
        w->y = p->m_pos_y;
        w->orient = p->m_orientation;
    }
    // the case's and the side's together: a weapon at the side needs its place kept free (runtime/case_sort.cpp)
    pzlPiece* all[128];
    bool in[128];
    for (int i = 0; i < n; i++) {
        b->rmPiece(was[i].p);
        all[i] = was[i].p;
    }
    for (int i = 0; i < ns; i++) {
        space->rmPiece(side[i].p);
        all[n + i] = side[i].p;
    }
    if (n + ns == 0) {
        return merged ? 1 : 0;
    }
    int put = re4_case_pack(b, all, n + ns, n, in);
    int fromSide = 0;
    if (put == 0) {
        for (int i = 0; i < n; i++) {
            back(b, was[i]);
        }
        re4_log("case: %d items did not fit back in order: left as they were", n);
    }
    for (int i = 0; i < ns; i++) {
        if (put && in[n + i]) {
            fromSide++;
        } else {
            back(space, side[i]);
        }
    }
    pl->rehash();
    if (put) {
        re4_log("case: %d items put in order, %d of %d from the side space put in", n, fromSide, ns);
    }
    return put || merged ? 1 : 0;
}

// Patch 0989 (PzzlThinking::move, Z with an item in hand; DevJunior, 18.12.2026: "el inventario no puede reacomodarse
// para permitir otra arma si el espacio es posible"): the case's items and the one in hand put in order together, the
// largest first, each at the first place that takes it; when all fit, the item in hand is put down there
// (pzlPlayer::putPiece: the hand empty, the cursor on it). Else every item goes back to its old place and the item stays
// in hand. 1 = the item was put in.
int re4_case_arrange_hand(pzlPlayer* pl)
{
    pzlPiece* hand = pl ? pl->pieceInHand() : 0;
    if (!hand) {
        return 0;
    }
    pzlBoard* b = pl->boardPtr();
    Was was[65];
    int n = 0;
    for (int i = 0; i < pl->pieceMax() && n < 64; i++) {
        pzlPiece* p = pl->pieceAt(i);
        if (p == hand || p->isEmpty() || !p->isAlive() || !b->search(p)) {
            continue;
        }
        Was& w = was[n++];
        w.p = p;
        w.x = p->m_pos_x;
        w.y = p->m_pos_y;
        w.orient = p->m_orientation;
    }
    const f32 hx = hand->m_pos_x, hy = hand->m_pos_y;
    const s8 ho = hand->m_orientation;
    pzlPiece* all[65];
    bool in[65];
    for (int i = 0; i < n; i++) {
        b->rmPiece(was[i].p);
        all[i] = was[i].p;
    }
    all[n] = hand;
    if (!re4_case_pack(b, all, n + 1, n + 1, in)) {
        for (int i = 0; i < n; i++) {
            back(b, was[i]);
        }
        hand->orientation(ho);
        hand->m_pos_x = hx;
        hand->m_pos_y = hy;
        hand->setInHand();
        re4_log("case: no room for the item in hand even in order (%d items): left as it was", n);
        return 0;
    }
    // the item in hand lies on the board now: put down through the player (its hand empty, the cursor there)
    b->rmPiece(hand);
    if (!pl->putPiece(b)) {
        b->putPiece(hand);  // cannot happen: the place was free a moment ago
    }
    pl->rehash();
    re4_log("case: %d items put in order and the item in hand put in", n);
    return 1;
}

// The hint on the case screen (DevJunior, 26.11.2026: "the auto-arrange option is missing from the inventory's HUD, so
// that the user knows which button to press"): "<button>: Auto-arrange" at the bottom right while the cursor is free
// (patch 0953, SsPzzlMain::move with cur the PieceSelect), in the game's message font (MesFont[0], Font/common_p.fnt:
// glyph 3 + d the digit d, 13 ':', 17 '-', 39 + k 'A' + k, 65 + k 'a' + k), each glyph one MSG_QUE drawn through the
// OT as the game's messages are (Message::trans). The button: what the app's controller layout puts on the map action
// (the GameCube Z), sent in bits 22..29 of the third aim word (re4_case_key_set; 0 unknown: "Z").
namespace {
std::atomic<int> gCaseKey(0);
const char* const kKeyNames[] = {"Z", "A", "B", "X", "Y", "L1", "R1", "L2", "R2", "L3", "R3", "START", "SELECT"};
MSG_QUE gHint[2][2][48];  // two lines, two frames' glyphs (the OT draws the last frame's while this one is filled)
int gHintBuf[2];

int glyphOf(char c)
{
    if (c >= 'A' && c <= 'Z') return 39 + (c - 'A');
    if (c >= 'a' && c <= 'z') return 65 + (c - 'a');
    if (c >= '0' && c <= '9') return 3 + (c - '0');
    if (c == ':') return 13;
    if (c == '-') return 17;
    return -1;  // a space
}

// `text` in the message space (512 x 384), its right end at `right`, at most `most` wide (narrower letters), line `line`'s glyphs
void drawHint(int line, const char* text, int right, int y, f32 most)
{
    MessageFont& f = MesFont[0];
    f32 sx = 18.0f / 32.0f;
    int h = 24, space = 8;
    int width = 0;
    for (const char* c = text; *c; c++) {
        const int g = glyphOf(*c);
        width += g < 0 ? space : (int) (((s8) f.pWidth[g * 2 + 1] - (s8) f.pWidth[g * 2]) * sx + 0.5f);
    }
    if (width > most) {
        const f32 k = most / (f32) width;
        sx *= k;
        space = (int) (space * k + 0.5f);
        width = 0;
        for (const char* c = text; *c; c++) {
            const int g = glyphOf(*c);
            width += g < 0 ? space : (int) (((s8) f.pWidth[g * 2 + 1] - (s8) f.pWidth[g * 2]) * sx + 0.5f);
        }
    }
    int x = right - width;
    MSG_QUE* q = gHint[line][gHintBuf[line]];
    gHintBuf[line] ^= 1;
    const Message& slot = *(const Message*) cMes.getWork();
    int n = 0;
    for (const char* c = text; *c && n < 48; c++) {
        const int g = glyphOf(*c);
        if (g < 0) {
            x += space;
            continue;
        }
        const int w = (int) (((s8) f.pWidth[g * 2 + 1] - (s8) f.pWidth[g * 2]) * sx + 0.5f);
        MSG_QUE& m = q[n++];
        m.px = (s16) x;
        m.py = (s16) y;
        m.mes = (u16) g;
        m.width = (u8) w;
        m.height = (u8) h;
        m.col = 0xFFFFFFFF;
        m.m_p_font = &f;
        AddOtDirect(slot.m_ot_type, &m, (void (*)()) messageTrans, slot.m_ot_no, 0x1000, NULL, 0.0f);
        x += w;
    }
}
}  // namespace

extern "C" int re4_backpack_state(void);  // runtime/mod_items.cpp

extern "C" void re4_case_key_set(int code)
{
    const int k = code >= 0 && code < (int) (sizeof kKeyNames / sizeof kKeyNames[0]) ? code : 0;
    if (gCaseKey.exchange(k) != k) {
        re4_log("case: the arrange button shown as %s", kKeyNames[k]);
    }
}

void re4_case_arrange_hint()
{
    MessageFont& f = MesFont[0];
    static int told;
    if (!(f.be_flag & 1) || f.m_char_w != 32 || f.m_char_h != 32 || !f.pWidth) {
        if (told != 1) {
            told = 1;
            re4_log("case: the arrange hint not drawn: not the Latin message font (flag 0x%x, %dx%d)",
                    (unsigned) f.be_flag, (int) f.m_char_w, (int) f.m_char_h);
        }
        return;  // not the Latin font (Japanese: common_j)
    }
    if (told != 2) {
        told = 2;
        re4_log("case: the arrange hint drawn (%s)", kKeyNames[gCaseKey.load()]);
    }
    // (DevJunior, 06.12.2026: "que la opción de autoacomodado esté en español y los otros idiomas porque si no entonces
    // va a quedar raro") in the game's language (pSys->language: 2 English, 3 German, 4 French, 5 Spanish, 6 Italian;
    // English otherwise), letters the font has (no accents needed)
    static const char* const kWords[7] = {"Auto-arrange", "Auto-arrange", "Auto-arrange", "Automatisch ordnen",
                                          "Rangement auto", "Autoacomodar", "Riordino automatico"};
    const int lang = pSys && pSys->language < 7 ? pSys->language : 2;
    char text[48];
    snprintf(text, sizeof text, "%s: %s", kKeyNames[gCaseKey.load()], kWords[lang]);
    // the size of the case's item names (ss_pzzl.cpp pzzl_font_w / _h: 18 x 24 for a 32-texel cell); a longer text is
    // drawn narrower to the English one's width (kMaxWidth), clear of a long item name on the left of the bar
    // (06.12.2026, DevJunior's picture: "Mezcla de hierbas (V+R)" ran into the hint) the hint at the bar's right end
    // and at most kMaxWidth wide (the item names start at the bar's left and reach a third of it)
    // (DevJunior, 06.12.2026: "en el inventario no aparece el botón de reorganizar automáticamente") in the message
    // space (512 x 384, ss_pzzl.cpp: x = (pos.x + 320) * 0.8): until now at the bottom right (x up to 500, y 340), under
    // Leon's picture, which covers it; now under the case, its right end at the case's right foot, below its handle
    drawHint(0, text, 330, 282, 92.0f);
    // (DevJunior, 26.12.2026) with the backpack: what R does with it (patch 1043), a line higher, between the case and the bar
    const int pack = re4_backpack_state();
    if (pack) {
        static const char* const kPack[2][7] = {
            {"Hide backpack", "Hide backpack", "Hide backpack", "Rucksack ausblenden", "Cacher le sac", "Ocultar mochila", "Nascondi zaino"},
            {"Show backpack", "Show backpack", "Show backpack", "Rucksack zeigen", "Montrer le sac", "Mostrar mochila", "Mostra zaino"}};
        // the menus keep the controller's default layout: beside Z on R1 the GameCube's R is R2; else its own name (touch)
        snprintf(text, sizeof text, "%s: %s", gCaseKey.load() == 6 ? "R2" : "R", kPack[pack - 1][lang]);
        drawHint(1, text, 330, 243, 130.0f);
    }
}

// The mods' weapons in the sub screen (DevJunior, 18.12.2026: "falta que las pistolas modificadas aparezcan en el
// inventario"; his choice: the game shows the mod's weapon itself, without files of its own).
extern u8 oldWepId;  // game/read.cpp: the weapon module loaded (its slot of wep_data_leon)
struct Re4ReadFile {  // game/read.cpp ReadFile
    u16 file;
    u16 dll;
    u32 flag;
};
extern Re4ReadFile wep_data_leon[46];  // game/read.cpp: Leon's weapon files by slot
extern "C" int re4_mod_file_bytes(const char* name);  // runtime/dvd.cpp
extern "C" int re4_mod_em_release(const void* p);    // runtime/mod_place.cpp
extern "C" void re4_formats_part_loaded(const char* name, int nest, int index, const void* part, unsigned addr);

namespace {

// Leon's weapon item: its slot of wep_data_leon (read.cpp ReadWepData, pl_type 0: the types with a file of their own)
// and that file's name (".drs"); false for other items and for files a mod does not replace. `remapped`: the type
// has a file of its own (its model is that file's first).
bool modWeaponFile(int item, int& slot, char* name, size_t cap, bool& remapped, int& type)
{
    ITEM_INFO info;
    itemInfo((ITEM_ID) item, &info);
    if (info.type != 1 && info.type != 3) {
        return false;
    }
    int no = WeaponId2WeaponNo((ITEM_ID) item);
    type = WeaponId2WeaponType((ITEM_ID) item);
    if (no <= 0 || no >= 46 || no == 0xD) {  // knife, rocket launcher (Leon's archive)
        return false;
    }
    const int was = no;
    if (no == 0x19 || no == 0x1F || no == 0x20 || no == 0x16 || no == 0x17) {
        no = 0x13;
    } else if (no == 3 && type == 2) {
        no = 0x12;
    } else if (no == 0xB && type > 1) {
        no = 0x14;
    } else if (no == 9 && (type == 1 || type == 2)) {
        no = type == 1 ? 0x15 : 0x18;
    } else if (no == 0xA && (type == 1 || type == 2)) {
        no = type == 1 ? 0x1F : 0x20;
    } else if (no == 0xE && type == 1) {
        no = 0x19;
    } else if (no == 0xD && type == 2) {
        no = 0x1E;
    }
    remapped = no != was && was != 0xB;
    const u16 file = wep_data_leon[no].file;
    if (file == 0 || !FileTbl[file].name) {
        return false;
    }
    snprintf(name, cap, "%s", FileTbl[file].name);
    char* dot = strrchr(name, '.');
    if (!dot || strlen(dot) != 4) {
        return false;
    }
    strcpy(dot, ".drs");
    slot = no;
    return re4_mod_file_bytes(name) > 0;
}

u32 rd32(const u8* p) { return *(const u32*) p; }  // converted archives: host order

bool isBin(const u8* p, u32 size)
{
    if (size < 0x48) {
        return false;
    }
    const u32 v = rd32(p + 0x3C);
    return v == 0x20010801u || v == 0x20030817u || v == 0x20030818u;
}

bool isTpl(const u8* p, u32 size) { return size >= 0x20 && rd32(p) == 0x0020AF30u; }

// One model of a mod's weapon made a case piece: its own copy (bin and palette) in a block of the mods' place, kept.
struct ModPiece {
    char name[24];
    int index;     // the model's place in its file's leading models
    u8* bin;
    u8* tpl;
    float w, h;    // the model's size as the piece lies (length, height)
    bool bad;
};
ModPiece gPieces[24];
int gPieceCount;

// The weapon's archive (the file's first part) to a block of the mods' place, converted as a read archive is
// (runtime/wardrobe.cpp loadArchive); the model `index` of its leading models and its palette copied out.
// `hand` 1: as it is, for Leon's hand in the menu (index + kInHand in the table), not laid flat.
const int kInHand = 100;
ModPiece* loadPiece(const char* name, int index, int hand)
{
    const int key = index + (hand ? kInHand : 0);
    for (int i = 0; i < gPieceCount; i++) {
        if (gPieces[i].index == key && strcmp(gPieces[i].name, name) == 0) {
            return gPieces[i].bad ? 0 : &gPieces[i];
        }
    }
    if (gPieceCount >= (int) (sizeof gPieces / sizeof gPieces[0])) {
        return 0;
    }
    ModPiece* mp = &gPieces[gPieceCount++];
    memset(mp, 0, sizeof *mp);
    snprintf(mp->name, sizeof mp->name, "%s", name);
    mp->index = key;
    mp->bad = true;
    DVDFileInfo fi;
    if (!DVDOpen((char*) name, &fi)) {
        re4_log("case: %s not readable: the disc's piece stays", name);
        return 0;
    }
    u8* const base = (u8*) re4_mod_place_alloc(RE4_MOD_WEP_MAX, "a mod's weapon for the case");
    if (!base) {
        DVDClose(&fi);
        return 0;
    }
    u32 partOfs = 0, partSize = 0;
    if (DVDReadPrio(&fi, base, 0x400, 0, 2) == 0x400) {
        for (u32 at = 0x20; at + 0x20 <= 0x400; at += 0x20) {
            const u8* q = base + at;
            const u32 kind = (u32) q[0] << 24 | (u32) q[1] << 16 | (u32) q[2] << 8 | q[3];
            if (kind == 0xFFFFFFFFu) {
                break;
            }
            if (kind == TRANS_MRAM) {
                partSize = (u32) q[4] << 24 | (u32) q[5] << 16 | (u32) q[6] << 8 | q[7];
                partOfs = (u32) q[12] << 24 | (u32) q[13] << 16 | (u32) q[14] << 8 | q[15];
                break;
            }
        }
    }
    const u32 len = (partSize + 0x1F) & ~0x1Fu;
    const bool ok = partSize >= 0x20 && len <= RE4_MOD_WEP_MAX && DVDReadPrio(&fi, base, (s32) len, (s32) partOfs, 2) == (s32) len;
    DVDClose(&fi);
    u8* bin = 0;
    u8* tpl = 0;
    u32 binSize = 0, tplSize = 0;
    if (ok) {
        DvdHeader h;
        memset(&h, 0, sizeof(h));
        h.type = TRANS_MRAM;
        h.size = partSize;
        h.dest = (u32) (uintptr_t) base;
        re4_formats_part_loaded(name, 0, 0, &h, (u32) (uintptr_t) base);
        // entries: count, three words, offsets (read.cpp DataExtHeader); each runs to the next one or the part's end
        const u32 count = rd32(base);
        auto entry = [&](u32 e, u32& size) -> u8* {
            const u32 o = rd32(base + 0x10 + e * 4);
            if (!o || o >= partSize) {
                return 0;
            }
            u32 end = partSize;
            for (u32 k = 0; k < count; k++) {
                const u32 n = rd32(base + 0x10 + k * 4);
                if (n > o && n < end) {
                    end = n;
                }
            }
            size = end - o;
            return base + o;
        };
        // the palette: the first one; the models: the run of models next to it (before it, else after it), the
        // small ones (the cartridge case, under 2 KB) left out (wep02: 1 palette, 2 plain, 3 the silencer's; wep07:
        // 1 the shotgun, 2 palette; wep11: 1 palette, 2..5 by type; runtime/wardrobe.cpp backModel)
        int first = -1;
        for (u32 e = 0; e < count && e < 0x100 && first < 0; e++) {
            u32 sz = 0;
            u8* p = entry(e, sz);
            if (p && isTpl(p, sz)) {
                first = (int) e;
                tpl = p;
                tplSize = sz;
            }
        }
        int run[8];
        int n = 0;
        if (first >= 0) {
            for (int dir = -1; dir <= 1 && n == 0; dir += 2) {
                for (int e = first + dir; e >= 0 && e < (int) count && n < 8; e += dir) {
                    u32 sz = 0;
                    u8* p = entry((u32) e, sz);
                    if (!p || !isBin(p, sz)) {
                        break;
                    }
                    if (sz >= 0x800) {
                        run[n++] = e;
                    }
                }
            }
        }
        if (n > 0) {
            int e = run[index < n ? index : n - 1];
            bin = entry((u32) e, binSize);
        }
    }
    if (bin && tpl) {
        // a copy of its own: the case's model is changed (laid flat), the archive's block goes back
        u8* own = (u8*) re4_mod_place_alloc(((binSize + 31) & ~31u) + tplSize, "a mod's weapon as a case piece");
        if (own) {
            memcpy(own, bin, binSize);
            memcpy(own + ((binSize + 31) & ~31u), tpl, tplSize);
            mp->bin = own;
            mp->tpl = own + ((binSize + 31) & ~31u);
        }
    }
    re4_mod_em_release(base);
    if (!mp->bin) {
        re4_log("case: %s: no model of the weapon found (%s): the disc's piece stays", name, ok ? "archive" : "read");
        return 0;
    }
    if (hand) {
        mp->bad = false;
        re4_log("case: %s model %d for Leon's hand", name, index);
        return mp;
    }
    // laid as the disc's pieces lie (ss_pzzl.dat, measured 19.12.2026): the muzzle to +x, the top to +y, the left
    // side to the camera; the weapons' own axes (in Leon's hand): the muzzle to -x, the top to +z.
    // piece = (-x, z, y) (a turn: the triangles keep their side), centred, then scaled at the first use
    u8* b = mp->bin;
    const u32 nV = *(u16*) (b + 0x38), nN = *(u16*) (b + 0x3A);
    s16* v = (s16*) (b + rd32(b + 0x30));
    const float sc = (float) (1 << b[0x28]);
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (u32 i = 0; i < nV; i++) {
        const float q[3] = {-v[i * 4] / sc, v[i * 4 + 2] / sc, v[i * 4 + 1] / sc};
        for (int k = 0; k < 3; k++) {
            lo[k] = q[k] < lo[k] ? q[k] : lo[k];
            hi[k] = q[k] > hi[k] ? q[k] : hi[k];
        }
    }
    mp->w = hi[0] - lo[0];
    mp->h = hi[1] - lo[1];
    if (nV == 0 || mp->w < 1.0f || mp->h < 1.0f) {
        return 0;
    }
    // centred, the shift for at most 512 units (the largest piece is 9 cells of 100: 450)
    const float c[3] = {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f};
    float ext = 0.0f;
    for (int k = 0; k < 3; k++) {
        ext = hi[k] - c[k] > ext ? hi[k] - c[k] : ext;
    }
    const float fit = 500.0f / ext;  // as large as fits the s16 positions; re4_case_mod_piece scales to the cell
    b[0x28] = 6;
    for (u32 i = 0; i < nV; i++) {
        const float q[3] = {-v[i * 4] / sc, v[i * 4 + 2] / sc, v[i * 4 + 1] / sc};
        for (int k = 0; k < 3; k++) {
            float t = (q[k] - c[k]) * fit * 64.0f;
            t = t > 32767.0f ? 32767.0f : t < -32767.0f ? -32767.0f : t;
            v[i * 4 + k] = (s16) lrintf(t);
        }
    }
    mp->w *= fit;
    mp->h *= fit;
    if (*(u32*) (b + 0x20) & 0x20000000u) {
        s8* nr = (s8*) (b + rd32(b + 0x34));
        for (u32 i = 0; i < nN; i++) {
            const s8 x = nr[i * 4], y = nr[i * 4 + 1], z = nr[i * 4 + 2];
            nr[i * 4] = (s8) (x == -128 ? 127 : -x);
            nr[i * 4 + 1] = z;
            nr[i * 4 + 2] = y;
        }
    } else {
        s16* nr = (s16*) (b + rd32(b + 0x34));
        for (u32 i = 0; i < nN; i++) {
            const s16 x = nr[i * 4], y = nr[i * 4 + 1], z = nr[i * 4 + 2];
            nr[i * 4] = (s16) (x == -32768 ? 32767 : -x);
            nr[i * 4 + 1] = z;
            nr[i * 4 + 2] = y;
        }
    }
    mp->bad = false;
    re4_log("case: %s model %d as a case piece (%.0f x %.0f)", name, index, mp->w, mp->h);
    return mp;
}

}  // namespace

// Patch 0992 (Sscrn/ss_pzzl.cpp pieceModelSet): the case's piece of a weapon whose file a mod replaces shows the
// mod's model (laid flat, scaled into the disc piece's cells) instead of the disc's piece from ss_pzzl.dat. `m` was
// just made from the disc's piece: its box (the piece's cells) is the place.
void re4_case_mod_piece(cModel* m, int item, void* discBin, void* discTpl)
{
    if (!m || !m->pModelInfo) {
        return;
    }
    m->scale.x = m->scale.y = m->scale.z = 1.0f;  // the piece models are used again for other items
    if (pG->pl_type != 0) {
        return;
    }
    int slot = 0, type = 0;
    bool remapped = false;
    char name[24];
    if (!modWeaponFile(item, slot, name, sizeof name, remapped, type)) {
        return;
    }
    ModPiece* mp = loadPiece(name, remapped ? 0 : type, 0);
    if (!mp) {
        return;
    }
    const cBoundingBox box = m->pModelInfo->bound;  // the disc piece: its cells (a plate under the weapon)
    const float bw = box.size.x * 2.0f, bh = box.size.y * 2.0f;
    if (bw < 1.0f || bh < 1.0f) {
        return;
    }
    const float r = mp->w / mp->h, rb = bw / bh;
    if (r > rb * 2.5f || r * 2.5f < rb) {  // not the weapon's shape: the wrong model of the file
        static int said;
        if (said++ < 8) {
            re4_log("case: %s: its model (%.0f x %.0f) does not fit the piece (%.0f x %.0f): the disc's piece stays",
                    name, mp->w, mp->h, bw, bh);
        }
        return;
    }
    if (!m->modelInit(mp->bin, mp->tpl)) {  // (no parts left: modelInit logs it) the disc's piece again
        m->modelInit(discBin, discTpl);
        return;
    }
    const float s = 0.92f * (bw / mp->w < bh / mp->h ? bw / mp->w : bh / mp->h);
    m->scale.x = m->scale.y = m->scale.z = s;
    static int said;
    if (said++ < 12) {
        re4_log("case: the piece of item 0x%02x is the mod's %s (scale %.2f)", item, name, s);
    }
}

// Patch 0991 (Sscrn/ss_model.cpp playerModelInit, Leon; DevJunior, 18.12.2026: "falta que las pistolas modificadas
// aparezcan en el inventario", his choice: the game shows the mod's weapon itself): the weapon of the sub screen's Leon
// is the model of the weapon loaded in the game (its bin and palette, data of em/wepNN.drs of the mod) when a mod
// replaces em/wepNN.drs and module `no` is the one loaded (oldWepId: after an equip in the menu the new one loads only
// when the menu closes). Mod weapons are built on the disc's model (same skeleton, hand space): the menu's poses fit.
extern u8 oldWepId;  // game/read.cpp: the weapon module loaded
extern "C" int re4_mod_file_bytes(const char* name);  // runtime/dvd.cpp
// (DevJunior, 22.12.2026: "aún falta que en el inventario las armas que trae leon en la mano cambien para que sean las
// modificadas") Until then only the screen's opening asked here, and only the weapon loaded in the game was known: one
// equipped in the case (Sscrn/ss_main.cpp weaponChangeTask, patch 1004) and one whose type has a file of its own (the
// silencer, the scopes) showed the disc's. Now the model of its own file is read, as the case's pieces are.
void re4_ss_mod_weapon(cModel* pl, cModel* wep, int no, int type)
{
    if (!pl || !wep || no <= 0) {
        return;
    }
    void* bin = 0;
    void* tpl = 0;
    int slot = 0, t = 0;
    bool remapped = false;
    char name[24];
    const int item = WeaponNo2WeaponId((u8) no, (u8) type);
    if (modWeaponFile(item, slot, name, sizeof name, remapped, t)) {
        ModPiece* mp = loadPiece(name, remapped ? 0 : t, 1);
        if (mp) {
            bin = mp->bin;
            tpl = mp->tpl;
        }
    }
    if (!bin && pPL && pPL->Wep && no == oldWepId) {  // its file not readable: the one loaded in the game
        snprintf(name, sizeof name, "em/wep%02d.drs", no);
        cObjWep* o = re4_mod_file_bytes(name) > 0 ? WEP_OBJ(pPL) : 0;
        cModelInfo* mi = o ? o->pModelInfo : 0;
        if (mi && mi->model_addr && mi->tpl_addr) {
            bin = mi->model_addr;
            tpl = mi->tpl_addr;
        }
    }
    if (!bin || !tpl) {
        return;
    }
    wep->modelInit(bin, tpl);
    wep->pList->pParent = pl->getPartsPtr(10);  // as SS_WEP_HAND
    wep->scale.x = wep->scale.y = wep->scale.z = 1.0f;
    static const Vec ofs = {0.0f, 0.0f, 0.0f};
    static const Vec size = {1000.0f, 1000.0f, 0.0f};
    wep->LightInfo.init2(0, 1, &ofs, &size, 1);  // as ssModelLight
    static int said;
    if (said++ < 4) {
        re4_log("case: Leon's weapon in the menu is the mod's (%s)", name);
    }
}
