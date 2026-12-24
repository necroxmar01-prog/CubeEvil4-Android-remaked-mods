// Leon's armour in three levels (DevJunior, 23.12.2026: "que tenga el precio por niveles 5000 pesetas nivel 1, nivel 2 25000, nivel 3
// 60000"; patch 1023). Compiled with the game's flags into libre4_main.
//
// The game's bulletproof vest (item 0xFE) takes three tenths off every blow for 60,000. The merchant sells it one level after the
// other: a tenth, two, three (level 3 is the game's own). The level is cItem::lv, which only weapons use, and in a save the slot's
// `bullet`, which is 0 for this kind of item: a vest without a level (an older save, the game's own gifts) is the whole one.
//
// (DevJunior, 24.12.2026: "falta que el chaleco lo pongas en mejoras especiales en el apartado trucos y mods donde se puede elegir el
// silenciador") the cheat page's "Upgrade" gives it too, at the level chosen (re4_vest_give, cheats.cpp 0x201..0x203). And whoever has it
// is protected (patch 1024): the game asked for its outfit, which Leon does not wear with an outfit chosen in the app (wardrobe.cpp).
#include "types.h"
#include "global.h"
#include "item.h"
#include "merchant.h"

#include <string.h>

#include "re4_runtime.h"

extern "C" void re4_log(const char* fmt, ...);
extern "C" void re4_wardrobe_vest(void);  // runtime/wardrobe.cpp
int PlIsArmor();  // pl_sub.cpp

namespace {

const int kVest = 0xFE, kLevels = 3;
const int kPrice[kLevels] = {5000, 25000, 60000};
const f32 kRate[kLevels] = {0.9f, 0.8f, 0.7f};
bool gShop;  // the merchant's Buy list asks for a text: the level he sells next
bool gDue;   // given by the cheat page: the room starts again for its outfit (wardrobe.cpp); where it cannot, his body follows when the
             // next sub screen closes, or with the next room

// The extra games, and the special costume, which is a whole armour already; on Professional (since 24.12.2026, DevJunior: "En
// profesional también que esté disponible"; the game has it do nothing there) the costume protects from nothing, the vest does
bool noUse()
{
    return SysFlagChk(pG, SYS_OMAKE_ADA_GAME) || SysFlagChk(pG, SYS_OMAKE_ETC_GAME) ||
           (pG->game_costume == 1 && !SysFlagChk(pG, SYS_HARD_MODE));
}

cItem* owned()
{
    cItem* p = ItemMgr.m_pItem;
    for (int i = 0; p && i < ItemMgr.m_array_num; i++, p++) {
        if (p->id == kVest && p->isAlive(0)) {
            return p;
        }
    }
    return 0;
}

int levelOf(const cItem* p)
{
    return !p ? 0 : p->lv >= 1 && p->lv <= kLevels ? p->lv : kLevels;
}

// In the message font's letters: 'A' 39, 'a' 65, the digits from 3; none of them accented
u16* text(int which, int lang, int level)
{
    static u16 made[kLevels][2][96];
    static const char* const kText[2][5] = {
        {"Body Armor Lv #", "Schutzweste Stufe #", "Armure niveau #", "Armadura nivel #", "Armatura livello #"},
        {"Wear it for protection\nBlows take $ percent less", "Zum Schutz am Leib getragen\nTreffer kosten $ Prozent weniger",
         "Se porte pour se proteger\nLes coups font $ pour cent de moins", "Se lleva puesta como defensa\nLos golpes quitan $ por ciento menos",
         "Si indossa per difesa\nI colpi tolgono il $ per cento in meno"}};
    const char* c = kText[which][lang < 2 || lang > 6 ? 0 : lang - 2];
    u16* const out = made[level - 1][which];
    int n = 0;
    if (which) {
        out[n++] = 0;  // page start
    }
    for (; *c && n < 92; c++) {
        if (*c == '\n') {
            out[n++] = 3;
        } else if (*c >= 'A' && *c <= 'Z') {
            out[n++] = (u16) (0x80 + 39 + (*c - 'A'));
        } else if (*c >= 'a' && *c <= 'z') {
            out[n++] = (u16) (0x80 + 65 + (*c - 'a'));
        } else if (*c == '#') {
            out[n++] = (u16) (0x80 + 3 + level);
        } else if (*c == '$') {
            out[n++] = (u16) (0x80 + 3 + level);
            out[n++] = 0x80 + 3;
        } else {
            out[n++] = 0x80;
        }
    }
    out[n++] = 1;  // end
    return out;
}

}  // namespace

extern "C" {

// em_sub.cpp LifeDownSet2, while PlIsArmor: what is left of a blow. The special costume, a stand-in of the story: the whole armour
float re4_vest_rate(void)
{
    const int level = levelOf(owned());
    return kRate[(level ? level : kLevels) - 1];
}

// merchant.cpp stockNum: a level left to buy (not where it is of no use: noUse)
int re4_vest_stock(void)
{
    return levelOf(owned()) < kLevels && !noUse();
}

// merchant.cpp sellPrice: the next level's price; another item's stays
int re4_vest_price(int id, int price)
{
    if (id != kVest) {
        return price;
    }
    const int level = levelOf(owned());
    return kPrice[level < kLevels ? level : kLevels - 1];
}

// merchant.cpp buyupPrice: what he pays for it: half of what the levels cost (`price`, half the table's, for one without a level)
int re4_vest_back(int price)
{
    const cItem* p = owned();
    if (!p || !p->lv || p->lv > kLevels) {
        return price;
    }
    int paid = 0;
    for (int i = 0; i < p->lv; i++) {
        paid += kPrice[i];
    }
    return paid / 2;
}

// ss_shop.cpp buyItem, the money already taken: 1 = the vest he wears is one level better, no second one is given
int re4_vest_upgrade(int id)
{
    cItem* p = id == kVest ? owned() : 0;
    if (!p) {
        return 0;
    }
    p->lv = (u16) (levelOf(p) < kLevels ? levelOf(p) + 1 : kLevels);
    re4_log("vest: level %d", (int) p->lv);
    return 1;
}

// ... and after the game gave him one: the first level
void re4_vest_new(void* item)
{
    cItem* p = (cItem*) item;
    if (p && p->id == kVest) {
        p->lv = 1;
        re4_log("vest: level 1");
    }
}

// Patch 1024 (pl_sub.cpp PlIsArmor, Leon himself): 1 when he has it, whatever he wears
int re4_vest_worn(void)
{
    return owned() != 0;
}

// cheats.cpp, the cheat page's "Upgrade": the vest at `level` (1..3). 1 given or changed, 2 it is at this level, 4 of no use here,
// -1 no free slot
int re4_vest_give(int level)
{
    if (level < 1 || level > kLevels) {
        return 0;
    }
    if (noUse()) {
        return 4;
    }
    cItem* p = owned();
    if (p) {
        if (levelOf(p) == level) {
            return 2;
        }
    } else {
        if (!ItemMgr.get(kVest, 1) || !(p = owned())) {
            return -1;
        }
        gDue = true;
        re4_wardrobe_vest();
    }
    p->lv = (u16) level;
    re4_log("vest: level %d from the cheat page", level);
    return 1;
}

// mod_items.cpp re4_backpack_changed (sscrn.cpp, a sub screen closes): 1 once when his body still has to follow
int re4_vest_changed(void)
{
    const bool due = gDue && owned() && pG->pl_type == 0 && pG->pl_costume != 2;
    gDue = false;
    return due;
}

// ss_shop.cpp, around the Buy list's texts
void re4_vest_shop(int on)
{
    gShop = on != 0;
}

// mes.cpp MessageData::getAddr: the vest's name (type 3) and text (type 2) with its level, in the items' tables (as re4_backpack_text)
unsigned short* re4_vest_text(int no, int type, int count, int lang)
{
    if (no != kVest || (type != 2 && type != 3) || count < 0xF0) {
        return 0;
    }
    int level = levelOf(owned());
    if (gShop && level < kLevels) {
        level++;
    }
    return level ? text(type == 2, lang, level) : 0;
}

// For the runtime test: bought three times over the game's own item list, saved and read again, sold; a bit per failed check
int re4_vest_selftest(void)
{
    static cItem items[4];
    static _ITEM_SAVE_DATA save;
    static MERCHANT_INFO info;
    static MERCHANT_DATA data;
    static PRICE_INFO table[] = {{0x2A, 6300, 1}, {kVest, 6000, 1}, {0xFFFF, 0, 0}};
    memset(items, 0, sizeof(items));
    memset(&data, 0xFF, sizeof(data));  // (nothing in stock)
    data.friendship = data.reduction_ratio = 0;
    MerchantCharacter who;
    who.setChar(&info, &data, table, table, 0);
    static Merchant shop(&who);
    Merchant* const m = &shop;
    cItem* const keep = ItemMgr.m_pItem;
    const int keepN = ItemMgr.m_array_num;
    const int keepMode = pG->game_mode, keepCostume = pG->game_costume;
    pG->game_mode = 3;
    pG->game_costume = 0;
    ItemMgr.m_pItem = items;
    ItemMgr.m_array_num = 4;
    int bad = 0;
    bad |= re4_vest_text(kVest, 3, 256, 5) ? 1 : 0;  // none, not in the shop: the disc's name
    for (int level = 1; level <= 3; level++) {
        bad |= m->stockNum(kVest) != 1 || m->sellPrice(kVest, 1) != kPrice[level - 1] ? 2 : 0;
        re4_vest_shop(1);
        const u16* name = re4_vest_text(kVest, 3, 256, 5);
        bad |= !name || name[0] != 0x80 + 39 || name[15] != 0x80 + 3 + level || name[16] != 1 ? 4 : 0;
        re4_vest_shop(0);
        if (!re4_vest_upgrade(kVest)) {
            bad |= level != 1 ? 8 : 0;
            items[1].flags = 1;
            items[1].id = kVest;
            items[1].num = 1;
            re4_vest_new(&items[1]);
        }
        ItemMgr.save(&save);
        memset(items, 0, sizeof(items));
        ItemMgr.load(&save);
        bad |= items[1].id != kVest || items[1].lv != level || ItemMgr.num(kVest, 0) != 1 ? 16 : 0;
        bad |= re4_vest_rate() != kRate[level - 1] ? 32 : 0;
        static const int kBack[] = {2500, 15000, 45000};
        bad |= m->buyupPrice(&items[1], 1) != kBack[level - 1] || m->buyupPrice((u16) kVest, 1) != kBack[level - 1] ? 64 : 0;
    }
    bad |= m->stockNum(kVest) != 0 || m->sellPrice(0x2A, 1) != 63000 ? 128 : 0;
    items[1].lv = 0;  // an older save's
    bad |= m->stockNum(kVest) != 0 || re4_vest_rate() != 0.7f || m->buyupPrice(&items[1], 1) != 30000 ? 256 : 0;
    // the cheat page: another level, the same again, taken off, given anew
    bad |= re4_vest_give(1) != 1 || items[1].lv != 1 || re4_vest_give(1) != 2 || re4_vest_give(3) != 1 || items[1].lv != 3 ? 1024 : 0;
    bad |= re4_vest_give(0) != 0 || re4_vest_give(4) != 0 || !re4_vest_worn() ? 2048 : 0;
    const int keepType = pG->pl_type, keepWorn = pG->pl_costume;
    pG->pl_type = pG->pl_costume = 0;  // Leon in his jacket: protected with it (patch 1024), not without
    bad |= !PlIsArmor() ? 16384 : 0;
    items[1].flags = 0;
    bad |= PlIsArmor() ? 16384 : 0;
    pG->pl_type = keepType;
    pG->pl_costume = keepWorn;
    gDue = false;
    bad |= re4_vest_worn() || re4_vest_changed() ? 4096 : 0;
    bad |= re4_vest_give(2) != 1 || !owned() || owned()->lv != 2 || ItemMgr.num(kVest, 0) != 1 || !gDue ? 8192 : 0;
    gDue = false;
    if (owned()) {
        owned()->flags = 0;
    }
    // Professional: sold, given and worth something, in the special costume too; without it nothing. The costume elsewhere: of no use
    const bool keepHard = SysFlagChk(pG, SYS_HARD_MODE) != 0;
    pG->game_mode = 6;
    SysFlagOn(pG, SYS_HARD_MODE);
    pG->pl_type = 0;
    pG->pl_costume = 2;
    for (int costume = 0; costume < 2; costume++) {
        pG->game_costume = costume;
        bad |= PlIsArmor() || m->stockNum(kVest) != 1 || re4_vest_give(2) != 1 || !PlIsArmor() || re4_vest_rate() != kRate[1] ||
               m->sellPrice(kVest, 1) != kPrice[2] ? 512 : 0;
        gDue = false;
        if (owned()) {
            owned()->flags = 0;
        }
    }
    pG->game_mode = 3;
    SysFlagOff(pG, SYS_HARD_MODE);
    bad |= m->stockNum(kVest) != 0 || re4_vest_give(1) != 4 || owned() ? 32768 : 0;
    pG->pl_type = keepType;
    pG->pl_costume = keepWorn;
    if (keepHard) {
        SysFlagOn(pG, SYS_HARD_MODE);
    }
    pG->game_mode = keepMode;
    pG->game_costume = keepCostume;
    ItemMgr.m_pItem = keep;
    ItemMgr.m_array_num = keepN;
    return bad;
}

}  // extern "C"
