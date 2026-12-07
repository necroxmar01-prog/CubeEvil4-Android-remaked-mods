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
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "pl_wep.h"

#include <math.h>

extern "C" void re4_log(const char* fmt, ...);

namespace {
const f32 kMostTurn = 0.14f;  // radians (8 degrees)
unsigned gTold;
}  // namespace

extern "C" void re4_shot_onto_laser(cPlayer* pl, Vec* p0, Vec* p1, Mtx mat)
{
    if (!pl || !pG || pG->pl_type != 0 || !pl->Wep || !WEP_OBJ(pl) || !p0 || !p1) {
        return;
    }
    const Vec end = WEP_OBJ(pl)->m_ShotPos;
    Vec aim;
    PSVECSubtract(&end, p0, &aim);
    const f32 d = PSVECMag(&aim);
    if (d < 500.0f) {
        return;
    }
    Vec mid = {-50000.0f, 0.0f, 0.0f};  // the line's middle (no spread)
    PSMTXMultVecSR(mat, &mid, &mid);
    const f32 c = PSVECDotProduct(&aim, &mid) / (d * 50000.0f);
    if (c < cosf(kMostTurn)) {
        return;
    }
    PSVECScale(&aim, &aim, 50000.0f / d);
    Vec delta;
    PSVECSubtract(&aim, &mid, &delta);
    PSVECAdd(p1, &delta, p1);
    if (gTold < 6) {
        gTold++;
        re4_log("shot: onto the laser's end %.0f mm ahead, %.2f degrees from the hand's line", (double) d,
                (double) (acosf(c > 1.0f ? 1.0f : c) * 57.29578f));
    }
}
