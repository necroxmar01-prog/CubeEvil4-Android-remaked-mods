// The fog's way from one area of a room to the next (DevJunior, 28.12.2026: "quisiera esas transiciones más suaves"): the
// game leads its fog to the new area's in the frames the area's lights name (cLightEnv.Hokan, 50 in the forest: 1.7 s); with
// the mods' movement it takes 2.4 times that, 4 s at most. A new room begins with its own fog instead of the last
// room's. What the disc switches at once (Hokan 0) and cutscenes, also the way out of one, stay as they are. Patch 1060 (light.cpp
// cLightMgr::setEnv). Compiled with the game's flags into libre4_main.
#include "types.h"
#include "global.h"

extern GLOBAL_WK* pG;

extern "C" void re4_add_frame_hook(void (*hook)(unsigned));
extern "C" int re4_free_move_on(void);  // runtime/aim_options.cpp
extern "C" int re4probe_fog_ease(void);
extern "C" int re4_fog_length(int frames, int on, int sameRoom, int sinceEvent);

namespace {

int gRoom = -1;
int gSinceEvent = 1000;  // frames since a cutscene played
bool gHooked;

void nextFrame(unsigned)
{
    if (pG && StaFlagChk(pG, STA_EVENT)) {
        gSinceEvent = 0;
    } else if (gSinceEvent < 1000) {
        gSinceEvent++;
    }
}

}  // namespace

extern "C" int re4_fog_length(int frames, int on, int sameRoom, int sinceEvent)
{
    if (!on) {
        return frames;
    }
    if (!sameRoom) {
        return 0;
    }
    if (frames < 20 || sinceEvent < 90) {
        return frames;
    }
    const int longer = frames * 12 / 5;
    return longer < 120 ? longer : frames < 120 ? 120 : frames;
}

extern "C" int re4_fog_frames(int frames)
{
    if (!gHooked) {
        gHooked = true;
        re4_add_frame_hook(nextFrame);
    }
    const int room = pG->room_id;
    const int same = room == gRoom;
    gRoom = room;
    return re4_fog_length(frames, re4_free_move_on(), same, StaFlagChk(pG, STA_EVENT) ? 0 : gSinceEvent);
}

// (the runtime test) bits: what was answered wrong
extern "C" int re4probe_fog_ease(void)
{
    int bad = 0;
    bad |= re4_fog_length(50, 0, 0, 1000) != 50 ? 1 : 0;   // without the mods' movement: the disc's
    bad |= re4_fog_length(50, 1, 1, 1000) != 120 ? 2 : 0;
    bad |= re4_fog_length(20, 1, 1, 1000) != 48 ? 4 : 0;
    bad |= re4_fog_length(0, 1, 1, 1000) != 0 || re4_fog_length(200, 1, 1, 1000) != 200 ? 8 : 0;
    bad |= re4_fog_length(50, 1, 0, 1000) != 0 ? 16 : 0;   // a new room
    bad |= re4_fog_length(50, 1, 1, 3) != 50 ? 32 : 0;     // out of a cutscene
    return bad;
}
