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
    int area;
};

int areaOf(pzlPiece* p)
{
    const int sx = p->size_x(), sy = p->size_y();
    int n = 0;
    for (int i = 0; i != sx; sx > 0 ? i++ : i--) {
        for (int j = 0; j != sy; sy > 0 ? j++ : j--) {
            n += p->shape((s8) i, (s8) j) ? 1 : 0;
        }
    }
    return n;
}

// the first place from the top left (row by row) that takes p, in orientation 0 or 1 (the pieces are bars and
// blocks: 2 and 3 give the same places); 1 = put
int putFirst(pzlBoard* b, pzlPiece* p)
{
    const int h = b->size_y(), w = b->size_x();
    for (int o = 0; o < 2; o++) {
        p->orientation(o);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                p->set_ver0_x((f32) x);
                p->set_ver0_y((f32) y);
                if (b->putPiece(p)) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

}  // namespace

extern "C" int re4_stack_items(void);  // runtime/cheats.cpp (patch 0254)

// (DevJunior, 26.11.2026: "if the user has the stack option on, the stacks combine by themselves with that move") with
// the cheat "Stack items" on, the ammo of one kind (item type 2, as the cheat stacks only ammo) is put together first,
// in the case and on the side space: the game's own combine (cItemMgr::combine, as dropping one box on another does),
// up to the slot's most (itemMaxNum: the cheat's value); emptied boxes leave the case (rehash). The item being picked up
// (the extra piece) stays apart. Returns how many boxes were emptied.
static int mergeAmmo(pzlPlayer* pl)
{
    if (re4_stack_items() <= 0) {
        return 0;
    }
    int emptied = 0;
    for (int i = 0; i < pl->pieceMax(); i++) {
        pzlPiece* p = pl->pieceAt(i);
        if (p->isEmpty() || !p->isAlive() || p == pl->pieceExtra() || !p->item || p->item->isEmpty() ||
            itemType(p->item->id) != 2) {
            continue;
        }
        for (int j = i + 1; j < pl->pieceMax(); j++) {
            pzlPiece* q = pl->pieceAt(j);
            if (q->isEmpty() || !q->isAlive() || q == pl->pieceExtra() || !q->item || q->item->isEmpty() ||
                q->item->id != p->item->id) {
                continue;
            }
            if (!ItemMgr.combine(p->item, q->item, 0)) {
                break;  // p is full
            }
            if (q->item->isEmpty()) {
                emptied++;
            }
        }
    }
    if (emptied) {
        pl->rehash();
        re4_log("case: stacks put together, %d boxes emptied", emptied);
    }
    return emptied;
}

// 1 = something moved
int re4_case_arrange(pzlPlayer* pl)
{
    if (pl == 0 || pl->pieceInHand()) {
        return 0;
    }
    const int merged = mergeAmmo(pl);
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
        w->area = areaOf(p);
    }
    // the largest first (ties: as they were)
    for (int i = 1; i < n; i++) {
        Was w = was[i];
        int j = i - 1;
        while (j >= 0 && was[j].area < w.area) {
            was[j + 1] = was[j];
            j--;
        }
        was[j + 1] = w;
    }
    for (int i = 0; i < n; i++) {
        b->rmPiece(was[i].p);
    }
    int put = 0;
    while (put < n && putFirst(b, was[put].p)) {
        put++;
    }
    if (put < n) {
        // not all back: the old places
        for (int i = 0; i < put; i++) {
            b->rmPiece(was[i].p);
        }
        for (int i = 0; i < n; i++) {
            was[i].p->orientation(was[i].orient);
            was[i].p->m_pos_x = was[i].x;
            was[i].p->m_pos_y = was[i].y;
            b->putPiece(was[i].p);
        }
        re4_log("case: %d items, %d did not fit back in order: left as they were", n, n - put);
        return merged ? 1 : 0;
    }
    // the side space's items into the free room, where they fit
    int in = 0;
    for (int i = 0; i < ns; i++) {
        space->rmPiece(side[i].p);
        if (putFirst(b, side[i].p)) {
            in++;
        } else {
            side[i].p->orientation(side[i].orient);
            side[i].p->m_pos_x = side[i].x;
            side[i].p->m_pos_y = side[i].y;
            space->putPiece(side[i].p);
        }
    }
    pl->rehash();
    re4_log("case: %d items put in order, %d of %d from the side space put in", n, in, ns);
    return 1;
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
        w.area = areaOf(p);
    }
    const f32 hx = hand->m_pos_x, hy = hand->m_pos_y;
    const s8 ho = hand->m_orientation;
    was[n].p = hand;
    was[n].x = hx;
    was[n].y = hy;
    was[n].orient = ho;
    was[n].area = areaOf(hand);
    const int all = n + 1;
    for (int i = 1; i < all; i++) {
        Was w = was[i];
        int j = i - 1;
        while (j >= 0 && was[j].area < w.area) {
            was[j + 1] = was[j];
            j--;
        }
        was[j + 1] = w;
    }
    for (int i = 0; i < all; i++) {
        if (was[i].p != hand) {
            b->rmPiece(was[i].p);
        }
    }
    int put = 0;
    while (put < all && putFirst(b, was[put].p)) {
        put++;
    }
    if (put < all) {
        for (int i = 0; i < put; i++) {
            b->rmPiece(was[i].p);
        }
        for (int i = 0; i < all; i++) {
            if (was[i].p == hand) {
                continue;
            }
            was[i].p->orientation(was[i].orient);
            was[i].p->m_pos_x = was[i].x;
            was[i].p->m_pos_y = was[i].y;
            b->putPiece(was[i].p);
        }
        hand->orientation(ho);
        hand->m_pos_x = hx;
        hand->m_pos_y = hy;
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
MSG_QUE gHint[2][48];  // two frames' glyphs (the OT draws the last frame's while this one is filled)
int gHintBuf;

int glyphOf(char c)
{
    if (c >= 'A' && c <= 'Z') return 39 + (c - 'A');
    if (c >= 'a' && c <= 'z') return 65 + (c - 'a');
    if (c >= '0' && c <= '9') return 3 + (c - '0');
    if (c == ':') return 13;
    if (c == '-') return 17;
    return -1;  // a space
}
}  // namespace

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
    const f32 kMaxWidth = 92.0f;
    f32 sx = 18.0f / 32.0f;
    int h = 24, space = 8;
    int width = 0;
    for (const char* c = text; *c; c++) {
        const int g = glyphOf(*c);
        width += g < 0 ? space : (int) (((s8) f.pWidth[g * 2 + 1] - (s8) f.pWidth[g * 2]) * sx + 0.5f);
    }
    if (width > kMaxWidth) {
        const f32 k = kMaxWidth / (f32) width;
        sx *= k;
        space = (int) (space * k + 0.5f);
        width = 0;
        for (const char* c = text; *c; c++) {
            const int g = glyphOf(*c);
            width += g < 0 ? space : (int) (((s8) f.pWidth[g * 2 + 1] - (s8) f.pWidth[g * 2]) * sx + 0.5f);
        }
    }
    // (DevJunior, 06.12.2026: "en el inventario no aparece el botón de reorganizar automáticamente") in the message
    // space (512 x 384, ss_pzzl.cpp: x = (pos.x + 320) * 0.8): until now at the bottom right (x up to 500, y 340), under
    // Leon's picture, which covers it; now under the case, its right end at the case's right foot, below its handle
    int x = 330 - width;
    const int y = 282 + (24 - h) / 2;
    MSG_QUE* q = gHint[gHintBuf];
    gHintBuf ^= 1;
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

// Patch 0991 (Sscrn/ss_model.cpp playerModelInit, Leon; DevJunior, 18.12.2026: "falta que las pistolas modificadas
// aparezcan en el inventario", his choice: the game shows the mod's weapon itself): the weapon of the sub screen's Leon
// is the model of the weapon loaded in the game (its bin and palette, data of em/wepNN.drs of the mod) when a mod
// replaces em/wepNN.drs and module `no` is the one loaded (oldWepId: after an equip in the menu the new one loads only
// when the menu closes). Mod weapons are built on the disc's model (same skeleton, hand space): the menu's poses fit.
extern u8 oldWepId;  // game/read.cpp: the weapon module loaded
extern "C" int re4_mod_file_bytes(const char* name);  // runtime/dvd.cpp
void re4_ss_mod_weapon(cModel* pl, cModel* wep, int no)
{
    if (!pl || !wep || !pPL || no <= 0 || no != oldWepId || !pPL->Wep) {
        return;
    }
    char name[24];
    snprintf(name, sizeof name, "em/wep%02d.drs", no);
    if (re4_mod_file_bytes(name) <= 0) {
        return;
    }
    cObjWep* o = WEP_OBJ(pPL);
    cModelInfo* mi = o ? o->pModelInfo : 0;
    if (!mi || !mi->model_addr || !mi->tpl_addr) {
        return;
    }
    wep->modelInit(mi->model_addr, mi->tpl_addr);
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
