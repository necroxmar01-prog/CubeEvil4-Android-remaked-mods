// "Krauser without a timer" (DevJunior, 02.01.2027: "Hay alguna forma tambien de quitar el temporizador de la lucha con Krauser?"), the
// app's cheat page; off from the start. Room r31c's three minutes until the bomb goes off in the tower: with the switch the time stands
// still and the clock is not shown, so the tower does not go up. Nothing in the room waits for it: Krauser's death, the last piece of the
// crest and the door behind it go their own way, and leaving the room ends the clock as ever (game.cpp). Switched off in the fight, the
// clock comes back and goes on from where it stood. The other clocks (the lift of r31b, the escape from the island, The Mercenaries)
// are not touched. Compiled with the game's flags into libre4_main; patch 1071 asks here.
#include "types.h"
#include "global.h"
#include "main.h"
#include "cockpit.h"
#include "id_sys.h"

#include <atomic>
#include <stdlib.h>

extern "C" void re4_log(const char* fmt, ...);
extern GLOBAL_WK* pG;

namespace {

const int kRoom = 0x31C;

std::atomic<int> gOff(-1);  // 1: no timer; -1 nothing from the app yet (the PC: RE4_KRAUSER_NO_TIMER)
bool gHidden;               // the clock is kept away though the room wants it shown

bool off()
{
    int v = gOff.load(std::memory_order_relaxed);
    if (v < 0) {
        const char* e = getenv("RE4_KRAUSER_NO_TIMER");
        v = e && atoi(e) ? 1 : 0;
        gOff.store(v, std::memory_order_relaxed);
    }
    return v == 1;
}

}  // namespace

extern "C" {

// core_api.cpp, 54 and 55; any thread
int re4_krauser_timer_set(int none)
{
    if (gOff.exchange(none ? 1 : 0) != (none ? 1 : 0)) {
        re4_log("cheat: Krauser's timer %s", none ? "off (the clock of r31c stands still)" : "on");
    }
    return 1;
}

// Patch 1071, cockpit.cpp CountDown::move: 1 the clock stands still
int re4_krauser_timer_still(void)
{
    return pG && pG->room_id == kRoom && off() ? 1 : 0;
}

// r31c.cpp setDisp: what to do with the clock the room wants shown (1) or away (0): that, or -1 nothing
int re4_krauser_timer_show(int want)
{
    if (!re4_krauser_timer_still()) {
        gHidden = false;
        return want;
    }
    if (want) {
        gHidden = true;
        return -1;
    }
    const bool was = gHidden;
    gHidden = false;
    return was ? -1 : 0;  // (never came in: nothing to send out)
}

// r31c.cpp isTimeOut, every frame the clock runs: the switch pressed in the fight; 1 in, 0 out, -1 as it is. `shown`: the room shows it
int re4_krauser_timer_turn(int shown)
{
    const bool still = re4_krauser_timer_still() != 0;
    if (gHidden && !still) {
        gHidden = false;
        return 1;
    }
    if (!gHidden && still && shown) {
        gHidden = true;
        return 0;
    }
    return -1;
}

// runtime-test "turns": the clock in the room and out of it, the switch off, on and turned in the fight. 0, else the failed check
int re4_krauser_timer_test(void)
{
    const int was = gOff.load();
    const u16 room = pG->room_id;
    int bad = 0;
    gHidden = false;
    pG->room_id = kRoom;
    gOff.store(0);
    bad |= re4_krauser_timer_still() || re4_krauser_timer_show(1) != 1 || re4_krauser_timer_turn(1) != -1 ? 1 : 0;
    gOff.store(1);
    bad |= !re4_krauser_timer_still() || re4_krauser_timer_turn(1) != 0 || re4_krauser_timer_turn(1) != -1 ? 2 : 0;
    gOff.store(0);
    bad |= re4_krauser_timer_turn(1) != 1 || re4_krauser_timer_turn(1) != -1 || re4_krauser_timer_show(0) != 0 ? 4 : 0;
    gOff.store(1);
    bad |= re4_krauser_timer_show(1) != -1 || re4_krauser_timer_show(0) != -1 || re4_krauser_timer_turn(0) != -1 ? 8 : 0;
    pG->room_id = 0x31B;
    bad |= re4_krauser_timer_still() || re4_krauser_timer_show(1) != 1 ? 16 : 0;
    // the game's own clock (CountDown::move): 90 frames with the switch in the room, 90 in another, 90 in the room without it
    ID_UNIT* unit = IdSys.unitPtr(0x10, IDC_COUNT_DOWN);
    if (unit) {
        static CountDown clock;  // (one of its own)
        const u32 flags[4] = {pG->Status_flg[0], pG->Status_flg[1], pG->Status_flg[2], pG->Status_flg[3]};
        const u32 bonus = pG->time_bonus;
        pG->Status_flg[2] |= 0x00080000;  // (no pause)
        StaFlagOff(pG, STA_SUB_SCRN);
        pG->time_bonus = 0;
        const int rooms[3] = {kRoom, 0x31B, kRoom}, want[3] = {5400, 5310, 5220};
        clock.initTimeFrame(5400);
        clock.setState(TIMER_STA_ALIVE);
        for (int k = 0; k < 3; k++) {
            pG->room_id = (u16) rooms[k];
            gOff.store(k < 2 ? 1 : 0);
            for (int f = 0; f < 90; f++) {
                clock.move();
            }
            re4_log("krauser: the clock after 90 frames in %x with the switch %s: %u", rooms[k], k < 2 ? "on" : "off", clock.getFrame());
            bad |= (int) clock.getFrame() != want[k] ? 32 : 0;
        }
        for (int i = 0; i < 4; i++) {
            pG->Status_flg[i] = flags[i];
        }
        pG->time_bonus = bonus;
    } else {
        re4_log("krauser: no clock's pictures here, the clock itself not run");
    }
    gHidden = false;
    pG->room_id = room;
    gOff.store(was);
    return bad;
}

}  // extern "C"
