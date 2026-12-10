// The bullet along the laser sight (patch 0976, mods; DevJunior, 06.12.2026: "no le puedo dar a los medallones
// azules"; "como ves el medallón azul no acepta el tiro bien apuntado"). Compiled with the game's flags into
// libre4_main.
//
// The game takes the laser from the gun's marker (cObjWep::drawLaserSight, getMarkerPos: its end m_ShotPos, each frame
// while Leon aims) but a handgun's or the TMP's bullet from the right hand (part 10: an offset for the muzzle, along the
// hand's -X for 50 m, +-200 mm of spread there). On the GameCube the two agree; with the mods' remake aim and fire poses
// (patch 0956: the remake's torso with the game's arms) and the skins' own hands the hand turns a few degrees away from
// the barrel, and a small target the dot sits on (a blue medallion: 6 shots, 1 broke) is missed. The line is turned so
// that its middle runs to the laser's end; its spread stays. Only Leon, only when the laser's end lies ahead within
// kMostTurn of the hand's line (else the game's line: the laser not drawn this aim, or another target).
//
// (DevJunior, 09.12.2026, a video: the remake's crosshair on a blue medallion, shots still missing) The 8 degrees were
// too narrow for the fire pose (the bullet's line is the hand's in the fire motion's first frame, not the aim pose's);
// now 30 degrees, and the laser must have aimed within the last kFresh pad frames (re4_laser_aim_frame: no stale end
// from an earlier aim). With the laser on a shootable item (a medallion, em 0x4C type 1: cObjWep::m_SightEm) the
// line runs onto the laser's end without the spread: the dot on it hits, as in the remake.
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "pl_wep.h"
#include "em.h"

#include <math.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" unsigned re4_laser_aim_frame(void);  // runtime/laser_colour.cpp
extern "C" unsigned re4_pad_frame(void);        // runtime/pad.cpp

namespace {
const f32 kMostTurn = 0.52f;  // radians (30 degrees; until 09.12.2026 8)
const unsigned kFresh = 20;   // pad frames
unsigned gTold;
}  // namespace

extern "C" void re4_shot_onto_laser(cPlayer* pl, Vec* p0, Vec* p1, Mtx mat)
{
    if (!pl || !pG || pG->pl_type != 0 || !pl->Wep || !WEP_OBJ(pl) || !p0 || !p1) {
        return;
    }
    const Vec end = WEP_OBJ(pl)->m_ShotPos;
    const cEm* sight = WEP_OBJ(pl)->m_SightEm;
    const bool item = sight && sight->id == 0x4C && sight->type == 1 && sight->hp > 0;  // a blue medallion
    const unsigned age = re4_pad_frame() - re4_laser_aim_frame();
    Vec aim;
    PSVECSubtract(&end, p0, &aim);
    const f32 d = PSVECMag(&aim);
    Vec mid = {-50000.0f, 0.0f, 0.0f};  // the line's middle (no spread)
    PSMTXMultVecSR(mat, &mid, &mid);
    const f32 c = d > 0.0f ? PSVECDotProduct(&aim, &mid) / (d * 50000.0f) : -1.0f;
    const bool turn = d >= 500.0f && age <= kFresh && c >= cosf(kMostTurn);
    if (gTold < 12) {
        gTold++;
        re4_log("shot: %s; the laser's end %.0f mm ahead, %.2f degrees from the hand's line, aimed %u frames ago, "
                "target %s",
                turn ? (item ? "onto the laser's end, no spread (a medallion)" : "onto the laser's end")
                     : "the game's line",
                (double) d, (double) (acosf(c > 1.0f ? 1.0f : c < -1.0f ? -1.0f : c) * 57.29578f), age,
                sight ? (item ? "a medallion" : "an enemy") : "none");
    }
    if (!turn) {
        return;
    }
    PSVECScale(&aim, &aim, 50000.0f / d);
    if (item) {
        PSVECAdd(p0, &aim, p1);  // the dot on a medallion hits: no spread
        return;
    }
    Vec delta;
    PSVECSubtract(&aim, &mid, &delta);
    PSVECAdd(p1, &delta, p1);
}
