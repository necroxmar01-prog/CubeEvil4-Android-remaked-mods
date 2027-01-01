// The mods' things read once, at the title, and kept for the whole game (DevJunior, 31.12.2026: "sigue perdiendo los mods
// instalados ... que se carguen desde el inicio y ya queden preinstalados para toda la campana"). Until now each was read the
// first time the game asked for it, in the middle of a room, and one that failed just then was missing for the rest of the
// room or of the game. One of them a frame from the first frames on; then every room begins with a look at all of them: what is
// missing is read again, and the log has one line with the state. (Skins and weapons stay the game's own reads: it frees and
// reads those with every room and every weapon change, from the mod's file each time.)
#include "types.h"
#include "global.h"
#include "main.h"

#include "re4_runtime.h"

#include <stdio.h>
#include <string.h>

extern "C" {
int re4_move_preload(void);
int re4_fists_preload(void);
int re4_melee_preload(void);
int re4_react_preload(void);
int re4_finish_preload(void);
int re4_items_preload(void);
int re4_salvador_preload(void);
int re4_weapon_sound_preload(void);
int re4_mod_sound_preload(void);
void re4_knife_guard(void);                                                  // parry.cpp
int re4_room_gone(void);                                                     // core_bridge.cpp
void re4_mod_place_state(unsigned long* used, unsigned long* largest, int* blocks);  // mod_place.cpp
}

namespace {

struct Thing {
    const char* name;
    int (*read)(void);
};
const Thing kThings[] = {
    {"moves", re4_move_preload},       {"fists", re4_fists_preload},       {"melee", re4_melee_preload},
    {"reactions", re4_react_preload},  {"finishers", re4_finish_preload},  {"items", re4_items_preload},
    {"salvador", re4_salvador_preload}, {"weapon sounds", re4_weapon_sound_preload}, {"switch sound", re4_mod_sound_preload},
};
const int kCount = sizeof(kThings) / sizeof(kThings[0]);
const unsigned kFrom = 30;  // frames after the start: the first picture first

int gNext;           // the next one at the start, kCount: all done
unsigned gRoom = ~0u;

}  // namespace

// All of them at once, with the log's line; how many could not be read
extern "C" int re4_mod_preload_all(const char* when)
{
    char line[400];
    int n = 0, missed = 0;
    line[0] = 0;
    for (const Thing& t : kThings) {
        const int is = t.read();
        missed += is < 0 ? 1 : 0;
        n += snprintf(line + n, sizeof(line) - (size_t) n, "%s%s %s", n ? ", " : "", t.name, is > 0 ? "in" : is < 0 ? "MISSING" : "none");
    }
    unsigned long used = 0, largest = 0;
    int blocks = 0;
    re4_mod_place_state(&used, &largest, &blocks);
    re4_log("mods kept, %s: %s; the place: %lu KB in %d blocks, the largest free piece %lu KB", when, line, used >> 10, blocks, largest >> 10);
    return missed;
}

// core_api.cpp, every game frame
extern "C" void re4_mod_preload_tick(unsigned frame)
{
    if (gNext < kCount) {
        if (frame >= kFrom) {
            kThings[gNext++].read();
            if (gNext == kCount) {
                re4_mod_preload_all("the start");
            }
        }
        return;
    }
    if (!pG || pG->Rno0 != 3) {
        gRoom = ~0u;
        return;
    }
    if (!re4_room_gone()) {
        re4_knife_guard();
    }
    if (pG->room_id != gRoom) {
        gRoom = pG->room_id;
        char when[16];
        snprintf(when, sizeof(when), "r%03x", gRoom);
        re4_mod_preload_all(when);
    }
}
