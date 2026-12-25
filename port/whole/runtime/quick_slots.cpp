// D-pad quick slots (the app menu's Controls page, "D-pad quick slots"; patch 0900's hook, a mod in the spirit of
// the 2023 remake). Compiled with the game's flags into libre4_main. Off (the default): nothing here changes the
// game.
//
// In the field (Leon's walk and aiming routines, no sub screen, event, scope or binoculars) a press of the D-pad
// equips at once a weapon of the attache case by its kind, without opening the case:
//   up     handguns and magnums     right  shotguns, the TMP, the Chicago Typewriter, the mine thrower, the
//                                          rocket launcher
//   down   rifles (and the bow)     left   grenades (hand, incendiary, flash)
// Pressed again it takes the next one of that kind the case holds (the order of the lists below), round. A
// direction held for kHolster frames instead puts the weapon away: bare hands (ItemMgr.arm(NULL), item 0x800,
// weapon 0, Leon's own files wep_data_leon[0]; the state the game itself goes to when the weapon in hand is sold),
// so Leon walks without a weapon as in the remake; the knife (L) and his kicks stay. A tap equips when the
// direction is let go, before kHolster frames. The
// change is the inventory's own (SubScreenExit, sscrn.cpp): ItemMgr.arm, the weapon's sounds stopped, then
// weaponRelease / weaponLoad / weaponInit. weaponLoad reads the weapon's module from the disc and sleeps while it
// does (ReadWepData: TaskSleep), so the change runs in a task of its own (slot 1, as the inventory; not while
// that slot is busy) with the game's main task suspended for those frames, as the inventory suspends it.
//
// A mod pack's sound/quickslot.wav plays at each change (runtime/mod_sound.cpp; wish of DevJunior, 12.11.2026).
//
// The D-pad no longer walks or turns meanwhile, and its fixed aiming steps are off: re4_quick_slots_input takes
// its bits out of Key (the stick's stay) and out of Joy[0].on for the rest of the frame. Its presses are found
// from the raw D-pad of each frame (gDpadPrev), not from Joy[0].trg, which would fire again every frame after the
// bits were taken out (PadRead's old = the cleared on).
#include "types.h"
#include "global.h"
#include "main.h"
#include "joy.h"
#include "item.h"
#include "player.h"
#include "scheduler.h"
#include "snd.h"

extern cPlayer* pPL;
extern u32 Key_type_tbl[2][64];          // game/pad.cpp
extern "C" int re4_quick_slots_on(void);  // runtime/aim_options.cpp
extern "C" int re4_move_crouched(void);    // runtime/locomotion.cpp
extern "C" void* re4_fists_clip(const char* name, unsigned* last, unsigned* hit, unsigned* start);  // runtime/fists.cpp
extern "C" int re4_legs_overlay(void* pl, void* mot, void* seq, int start, float speed, float at, float legW, float sway,
                                float shift, int upper);  // runtime/free_move.cpp
extern "C" void re4_log(const char* fmt, ...);
extern "C" int re4_mod_sound_play(int volume);  // runtime/mod_sound.cpp: a mod pack's sound/quickslot.wav
extern "C" int re4_sound_volume(int music);     // runtime/sound_volume.cpp

extern "C" int re4_plays_as_leon(void);  // runtime/cheats.cpp: Leon, or HUNK in the story (his skeleton and motions)
namespace {

// the slots' item ids (cItem::id, item.cpp wep_info), in the order a repeated press goes through them
const u16 kUp[] = {0x23, 0x24, 0x21, 0x22, 0x40, 0x25, 0x26, 0x27, 0x28, 0x03, 0x29, 0x2A, 0x2B, 0x37};
const u16 kRight[] = {0x2C, 0x94, 0x2D, 0x30, 0x31, 0x32, 0x33, 0x3E, 0x34, 0x36, 0xAB, 0x35, 0x17, 0x6D};
const u16 kDown[] = {0x2E, 0x6B, 0x99, 0x2F, 0x6C, 0x51, 0x52};
const u16 kLeft[] = {0x01, 0x02, 0x0E};

struct Slot {
    const u16* ids;
    int n;
    const char* name;
};
const Slot kSlots[4] = {
    {kUp, (int) (sizeof kUp / sizeof kUp[0]), "up"},
    {kRight, (int) (sizeof kRight / sizeof kRight[0]), "right"},
    {kDown, (int) (sizeof kDown / sizeof kDown[0]), "down"},
    {kLeft, (int) (sizeof kLeft / sizeof kLeft[0]), "left"},
};

const int kHolster = 15;  // game frames (half a second) a direction is held to put the weapon away

u32 gDpadPrev = 0;
int gHoldSlot = -1;     // the direction being held (slot 0..3), -1 none
int gHoldFrames = 0;
bool gHoldUsed = false; // the hold put the weapon away: its release equips nothing
// the change the task makes (statics, not the task's argument: TaskExec_hook passes that as an int,
// scheduler.cpp, which on LP64 is not a pointer): gSwapItem, or bare hands with gSwapBare
cItem* gSwapItem = 0;
bool gSwapBare = false;
// for the runtime test: the requests are only noted (1 a weapon, 2 bare hands), no task
bool gDry = false;
int gLastRequest = 0;
cItem* gLastItem = 0;

// The weapon of a slot to equip: the next one of its kind in the case after the one held, else the first; NULL
// when the case holds none of its kind, or only the one held.
cItem* pick(int slot)
{
    const Slot& s = kSlots[slot];
    cItem* held = ItemMgr.weapon();
    cItem* found[16];
    int n = 0;
    int heldAt = -1;
    for (int i = 0; i < s.n && n < 16; i++) {
        cItem* p = ItemMgr.search(s.ids[i]);
        if (!p || p->num == 0) {
            continue;
        }
        if (p == held) {
            heldAt = n;
        }
        found[n++] = p;
    }
    if (n == 0) {
        return 0;
    }
    cItem* p = found[heldAt < 0 ? 0 : (heldAt + 1) % n];
    return p == held ? 0 : p;
}

// The field: walk routines (0..4) and the weapon / knife routines (6, 0xB), nothing else running.
bool field(cPlayer* pl)
{
    if (pl->r_no_0 != 0) {
        return false;
    }
    if (pl->r_no_1 > 4 && pl->r_no_1 != 6 && pl->r_no_1 != 0xB) {
        return false;
    }
    if (pl->stat.check(cPlayer::F_EVENT) || pl->stat.check(cPlayer::F_BINOCULAR) || pl->stat.check(cPlayer::F_CROUCH)) {
        return false;
    }
    return !StaFlagChk(pG, STA_SUB_SCRN) && !StaFlagChk(pG, STA_EVENT) && !StaFlagChk(pG, STA_SCOPE_CAMERA)
        && !StaFlagChk(pG, STA_BINOCULAR) && !StaFlagChk(pG, STA_PL_BOAT);
}

// The change, in slot 1 (TaskExec), the game's main task suspended meanwhile (as SubScreenExit's).
void hideNew(cPlayer* pl);

void swapTask(int)
{
    cItem* p = gSwapItem;
    const bool bare = gSwapBare;
    gSwapItem = 0;
    gSwapBare = false;
    TaskSuspend(0);
    cPlayer* pl = pPL;
    if (pl && (bare ? ItemMgr.arm(0) : p && (p->flags & 1) && ItemMgr.arm(p))) {
        const int no = WeaponId2WeaponNo(ItemMgr.weaponId());
        const int type = WeaponId2WeaponType(ItemMgr.weaponId());
        const int lv = ItemMgr.weapon() ? ItemMgr.weapon()->getBulletType() : 0;
        if (pG->weapon_no != no || pG->weapon_type != type || pG->bullet_type != lv) {
            // (DevJunior, 06.12.2026: "las armas que rompen el ritmo al moverse trotando o corriendo, lo estoy haciendo
            // con la cruceta") weaponInit puts Leon back to standing (routine 0/0/0, frame 0): walking (1) or running
            // (3) he goes on in it with the new weapon's cycle at the same step, as the game's own change from running
            // to walking (player.cpp pl_R1_Walk / pl_R1_Run: r_no_3 4, m_Frame the cycle's share, m_Hokan 5)
            const bool moving = pl->r_no_0 == 0 && (pl->r_no_1 == 1 || pl->r_no_1 == 3) &&
                                !pl->stat.check(cPlayer::F_CROUCH) && pl->Motion.Seq_frame_num > 0;
            const u8 r1 = pl->r_no_1;
            const u8 step = moving ? (u8) (pl->Motion.Seq_frame * 255.0f / (f32) pl->Motion.Seq_frame_num) : 0;
            SndBlkStop(2);
            pl->weaponRelease();
            pl->weaponLoad(no, type);
            pG->bullet_type = lv;
            pl->weaponInit();
            hideNew(pl);
            if (moving && pl->r_no_1 == 0) {
                pl->r_no_1 = r1;
                pl->r_no_2 = 0;
                pl->r_no_3 = 4;
                pl->m_Hokan = 5;
                pl->m_Frame = step;
                re4_log("quick slot: %s on at the same step", r1 == 3 ? "running" : "walking");
            }
        }
        re4_log("quick slot: %s (item 0x%x, weapon %d, type %d)", bare ? "weapon put away" : "equipped",
                (unsigned) ItemMgr.weaponId(), no, type);
    }
    TaskSignal(0);
    TaskExit();
}

// Starts the change task
void change(cItem* p, bool bare, const char* name)
{
    if (TaskStatus(1) != 0) {
        re4_log("quick slot %s: busy (task slot 1 in use)", name);
        return;
    }
    gSwapItem = p;
    gSwapBare = bare;
    if (!TaskExec(1, (TaskFunc) swapTask, 0)) {
        gSwapItem = 0;
        gSwapBare = false;
    } else {
        re4_mod_sound_play(re4_sound_volume(0));  // at the press, not after the weapon's module is read
    }
}

// The weapon put away and the next one drawn (DevJunior, 22.12.2026: "tenemos pendiente las animaciones de cambios de
// arma"), the 2023 game's, on his upper body while he stands, walks or runs on (fists.dat sw_hg_* the hip, sw_lg_* over
// the shoulder; port/tools/weapon_switch_pack.py; re4_swap_pose below, each frame after his routine): away, the change
// itself where the hand is at the holster, then the new one drawn. Aiming, hit or in an event he changes at once, as
// before; without the clips too.
enum { kNone, kAway, kWaits, kDraws, kEases };
struct Switch {
    int phase;
    cItem* item;
    bool bare;
    const char* name;
    void* mot;
    float at, end, mark, w;
    bool shown;
    bool over;  // drawn: the carry of the weapon takes the arms from here (re4_swap_over)
};
Switch gSwitch;
const float kLongTail = 7.0f;
const float kAwayPace = 1.7f, kDrawPace = 1.6f;  // clip frames (30 a second) a game frame

bool isLong(int no)
{
    return (no >= 7 && no <= 0xE) || no == 0x21;
}

bool freeHands(cPlayer* pl)
{
    return pl && pl->r_no_0 == 0 && pl->r_no_1 <= 4 && field(pl) && !re4_move_crouched();
}

bool take(bool draw, int no)
{
    unsigned last = 0, hit = 0, start = 0;
    const char* name = isLong(no) ? (draw ? "sw_lg_on" : "sw_lg_off") : (draw ? "sw_hg_on" : "sw_hg_off");
    gSwitch.mot = re4_fists_clip(name, &last, &hit, &start);
    gSwitch.at = (float) start;
    gSwitch.end = (float) last;
    gSwitch.mark = (float) hit;
    return gSwitch.mot != 0 && last > hit;
}

void show(cPlayer* pl, bool on)
{
    if (pl && pl->Wep) {
        pl->Wep->setTrans(on ? 1 : 0, 1);  // (1: grenades too)
    }
    gSwitch.shown = on;
}

// (DevJunior, 23.12.2026, video 130316) the new weapon hidden from the change on until he draws it: for one picture it lay in the
// hand and on his back
void hideNew(cPlayer* pl)
{
    if (gSwitch.phase == kWaits && ItemMgr.weapon()) {
        show(pl, false);
    }
}

void request(cItem* p, bool bare, const char* name)
{
    if (gDry) {
        gLastRequest = bare ? 2 : 1;
        gLastItem = p;
        return;
    }
    cPlayer* pl = pPL;
    if (gSwitch.phase == kWaits) {
        return;  // the change runs
    }
    if (gSwitch.phase == kDraws && !gSwitch.shown) {
        show(pl, true);
    }
    const bool again = gSwitch.phase == kAway;
    gSwitch.item = p;
    gSwitch.bare = bare;
    gSwitch.name = name;
    if (again) {
        return;  // still putting it away: another one after it
    }
    if (re4_plays_as_leon() && freeHands(pl) && ItemMgr.weapon() && take(false, pG->weapon_no)) {
        gSwitch.phase = kAway;
        gSwitch.w = 0.0f;
        return;
    }
    const bool draws = re4_plays_as_leon() && !bare && freeHands(pl);
    gSwitch.mot = 0;
    gSwitch.phase = draws ? kWaits : kNone;
    change(p, bare, name);
}

}  // namespace

extern "C" {

// Patch 0900's hook (re4_player_input, cPlayer::keyConfig, before the routines read the keys).
void re4_quick_slots_input(cPlayer* pl)
{
    if (!pl || !pSys || !re4_quick_slots_on() || pG->pl_type == 1 || !field(pl)) {
        gDpadPrev = Joy[0].on & 0xF;
        gHoldSlot = -1;
        return;
    }
    const u32 dpad = Joy[0].on & 0xF;  // JOY_LEFT 1, JOY_RIGHT 2, JOY_DOWN 4, JOY_UP 8
    const u32 pressed = dpad & ~gDpadPrev;
    gDpadPrev = dpad;
    // the D-pad's share of Key's directions out (the stick's own bits through the same table, as PadRead)
    u64 stick = 0;
    for (int i = 0; i < 4; i++) {
        if (Joy[0].on & Key_type_tbl[pSys->pad_type][i] & ~0xFu) {
            stick |= (u64) 1 << i;
        }
    }
    if ((stick & 3) == 3) {
        stick &= ~(u64) 3;
    }
    if ((stick & 0xC) == 0xC) {
        stick &= ~(u64) 0xC;
    }
    Key.on = (Key.on & ~(u64) 0xF) | stick;
    Key.trg &= ~(u64) 0xF | stick;
    Joy[0].on &= ~0xFu;
    Joy[0].trg &= ~0xFu;
    static const u32 kBit[4] = {8, 2, 4, 1};  // up, right, down, left
    if (gHoldSlot < 0) {
        for (int i = 0; i < 4; i++) {
            if (pressed & kBit[i]) {
                gHoldSlot = i;
                gHoldFrames = 0;
                gHoldUsed = false;
                break;
            }
        }
        return;
    }
    if (dpad & kBit[gHoldSlot]) {
        // held: past kHolster frames the weapon goes away (once), when one is in hand
        if (++gHoldFrames == kHolster && ItemMgr.weapon()) {
            gHoldUsed = true;
            request(0, true, kSlots[gHoldSlot].name);
        }
        return;
    }
    // let go: a tap equips the slot's next weapon
    const int slot = gHoldSlot;
    const bool used = gHoldUsed;
    gHoldSlot = -1;
    if (!used) {
        cItem* p = pick(slot);
        if (p) {
            request(p, false, kSlots[slot].name);
        }
    }
}

// runtime/free_move.cpp re4_player_after_routine, each frame: the switch's motion on his upper body; 1 while one plays
int re4_swap_pose(cPlayer* pl)
{
    Switch& s = gSwitch;
    if (s.over) {  // the carry took the arms last frame
        s.over = false;
        s.phase = kNone;
    }
    if (s.phase == kNone) {
        return 0;
    }
    if (!freeHands(pl)) {  // he aims, is hit, crouches, an event: no more of it
        const int was = s.phase;
        s.phase = kNone;
        if (was == kAway) {
            change(s.item, s.bare, s.name);
        } else if (!s.shown) {
            show(pl, true);
        }
        return 0;
    }
    if (s.phase == kWaits) {
        if (TaskStatus(1) != 0 || gSwapItem || gSwapBare) {
            return s.mot && re4_legs_overlay(pl, s.mot, 0, 0, 1.0f, s.at, 1.0f, 0.0f, 0.0f, 1) ? 1 : 0;
        }
        if (s.bare || !ItemMgr.weapon()) {
            s.phase = s.mot ? kEases : kNone;
            s.shown = true;
        } else if (take(true, pG->weapon_no)) {
            s.phase = kDraws;
            show(pl, false);
        } else {
            s.phase = kNone;
            show(pl, true);
            return 0;
        }
    }
    if (s.phase == kAway) {
        s.at += kAwayPace;
        s.w = 1.0f;  // (out of the carry's hold: free_move.cpp overlay blends the two)
        if (s.at >= s.mark) {
            s.at = s.mark;
            show(pl, false);
            s.phase = kWaits;
            change(s.item, s.bare, s.name);
        }
    } else if (s.phase == kDraws) {
        s.at += kDrawPace;
        if (!s.shown && s.at >= s.mark) {
            show(pl, true);
        }
        s.w = 1.0f;
        // (DevJunior, 23.12.2026, video 130316: "hay que recortar ese jalón último de la escopeta") a long gun: once it is in his
        // hand the carry takes over; the clip's rest swung him to the left and pulled the gun across the hips. (23.12.2026, video
        // 130347: "para que te bases") port/tools/weapon_switch_body.py takes that swing out: played on until both hands hold it
        if (s.shown && s.at >= (isLong(pG->weapon_no) ? s.mark + kLongTail : s.end - 7.0f)) {
            s.over = true;  // the weapon's carry blends in over it; without one re4_swap_over lets the arms down
            return 0;
        }
    } else {
        s.w -= 0.15f;
    }
    if (s.phase != kWaits && s.phase != kAway && s.w <= 0.0f) {
        s.phase = kNone;
        if (!s.shown) {
            show(pl, true);
        }
        return 0;
    }
    const float e = s.w * s.w * (3.0f - 2.0f * s.w);
    return s.mot && re4_legs_overlay(pl, s.mot, 0, 0, 1.0f, s.at, e, 0.0f, 0.0f, 1) ? 1 : 0;
}

// Right after, when no carry took the arms (bare hands, a weapon without one): the switch's own way out, 1 while it plays
int re4_swap_over(cPlayer* pl)
{
    Switch& s = gSwitch;
    if (!s.over || s.phase != kDraws) {
        return 0;
    }
    s.over = false;
    s.phase = kEases;
    s.w = 1.0f;
    return s.mot && re4_legs_overlay(pl, s.mot, 0, 0, 1.0f, s.at, 1.0f, 0.0f, 0.0f, 1) ? 1 : 0;
}

// For the runtime test: requests only noted (on), and the last one (1 a weapon, 2 bare hands, 0 none; cleared).
void re4_quick_slots_dry(int on)
{
    gDry = on != 0;
    gLastRequest = 0;
    gLastItem = 0;
}

int re4_quick_slots_last(cItem** item)
{
    const int r = gLastRequest;
    if (item) {
        *item = gLastItem;
    }
    gLastRequest = 0;
    gLastItem = 0;
    return r;
}

// For the runtime test: the item a press of slot 0..3 would equip (NULL: nothing to change).
cItem* re4_quick_slot_pick(int slot)
{
    return slot >= 0 && slot < 4 ? pick(slot) : 0;
}

}  // extern "C"
