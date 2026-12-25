// The bullet along the laser sight (patch 0976, mods; DevJunior, 06.12.2026: "no le puedo dar a los medallones
// azules"; "como ves el medallón azul no acepta el tiro bien apuntado"). Compiled with the game's flags into
// libre4_main.
//
// The game takes the laser from the gun's marker (cObjWep::drawLaserSight, getMarkerPos: its end m_ShotPos, each frame
// while Leon aims) but a handgun's or the TMP's bullet from the right hand (part 10: an offset for the muzzle, along the
// hand's -X for 50 m, +-200 mm of spread there). On the GameCube the two agree; with the mods' remake aim and fire poses
// (patch 0956: the remake's torso with the game's arms) and the skins' own hands the hand turns a few degrees away from
// the barrel. The line is turned so that its middle runs to the laser's end; its spread stays. Only Leon, only when the
// aim point lies ahead within kMostTurn of the hand's line and the laser aimed within kFresh pad frames (else the
// game's line).
//
// (DevJunior, 09.12.2026, two videos and a report: the crosshair on a blue medallion, 15 shots, none hit; the log: the
// laser's end 50 m away, no target) A crosshair (aim sight 2, 4, 5: laser_colour.cpp) is drawn at the laser's end. When
// the laser hits nothing that end lies 50 m away, and seen from the camera behind Leon's shoulder it covers what is
// much nearer (the medallion 8 m away), while the laser itself, from the gun, passes beside it (parallax). With a
// crosshair the shot goes where the crosshair shows, as in the remake: the camera's ray through the laser's end
// (from Leon's depth on, so nothing between the camera and Leon counts) finds the scenery or the enemy it meets first
// (GetWepTargetPos), and the bullet runs from the gun to that point. On a blue medallion (em 0x4C type 1) without the
// spread: the crosshair on it hits. Without a crosshair (the laser beam or dot) as before: onto the laser's end.
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "pl_wep.h"
#include "em.h"
#include "em_sub.h"

#include <math.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" unsigned re4_laser_aim_frame(void);  // runtime/laser_colour.cpp
extern "C" int re4_aim_sight_mode(void);        // runtime/laser_colour.cpp
extern "C" unsigned re4_pad_frame(void);        // runtime/pad.cpp

extern "C" int re4_plays_as_leon(void);  // runtime/cheats.cpp: Leon, or HUNK in the story (his skeleton and motions)
namespace {
const f32 kMostTurn = 0.52f;  // radians (30 degrees; until 09.12.2026 8)
const unsigned kFresh = 20;   // pad frames
const f32 kReach = 50000.0f;  // the game's line: 50 m
unsigned gTold;

bool medallion(const cEm* em)
{
    return em && em->id == 0x4C && em->type == 1 && em->hp > 0;
}

// the crosshair's aim sights (laser_colour.cpp: 2 the crosshair, 4 the remake's, 5 the remake's with the beam)
bool crosshair()
{
    const int m = re4_aim_sight_mode();
    return m == 2 || m == 4 || m == 5;
}
}  // namespace

extern "C" void re4_shot_onto_laser(cPlayer* pl, Vec* p0, Vec* p1, Mtx mat)
{
    if (!pl || !pG || !re4_plays_as_leon() || !pl->Wep || !WEP_OBJ(pl) || !p0 || !p1) {
        return;
    }
    const unsigned age = re4_pad_frame() - re4_laser_aim_frame();
    Vec target = WEP_OBJ(pl)->m_ShotPos;
    cEm* hitEm = WEP_OBJ(pl)->m_SightEm;
    bool viaCamera = false;
    if (crosshair() && age <= kFresh) {
        // the camera's ray through the crosshair (the laser's end), from Leon's depth on to 60 m
        const Vec eye = pG->Camera.param.Campos;
        Vec ray;
        PSVECSubtract(&target, &eye, &ray);
        const f32 rl = PSVECMag(&ray);
        Vec lead;
        PSVECSubtract(p0, &eye, &lead);
        const f32 depth = PSVECMag(&lead);
        if (rl > 1.0f && depth < 5000.0f) {
            PSVECScale(&ray, &ray, 1.0f / rl);
            Vec from, to;
            PSVECScale(&ray, &from, depth);
            PSVECAdd(&eye, &from, &from);
            PSVECScale(&ray, &to, 60000.0f);
            PSVECAdd(&eye, &to, &to);
            cEm* em = 0;
            u32 attr = 0;
            GetWepTargetPos(&from, &to, 0, pG->weapon_no, &em, &attr);
            target = to;
            hitEm = em;
            viaCamera = true;
        }
    }
    const bool item = medallion(hitEm);
    Vec aim;
    PSVECSubtract(&target, p0, &aim);
    const f32 d = PSVECMag(&aim);
    Vec mid = {-kReach, 0.0f, 0.0f};  // the line's middle (no spread)
    PSMTXMultVecSR(mat, &mid, &mid);
    const f32 c = d > 0.0f ? PSVECDotProduct(&aim, &mid) / (d * kReach) : -1.0f;
    const bool turn = d >= 500.0f && age <= kFresh && c >= cosf(kMostTurn);
    if (gTold < 24) {
        gTold++;
        re4_log("shot: %s; the aim %.0f mm ahead (%s), %.2f degrees from the hand's line, aimed %u frames ago, "
                "target %s",
                turn ? (item ? "onto the aim, no spread (a medallion)" : "onto the aim") : "the game's line", (double) d,
                viaCamera ? "under the crosshair" : "the laser's end",
                (double) (acosf(c > 1.0f ? 1.0f : c < -1.0f ? -1.0f : c) * 57.29578f), age,
                hitEm ? (item ? "a medallion" : "an enemy") : "none");
    }
    if (!turn) {
        return;
    }
    PSVECScale(&aim, &aim, kReach / d);
    if (item) {
        PSVECAdd(p0, &aim, p1);  // a medallion under the aim is hit: no spread
        return;
    }
    Vec delta;
    PSVECSubtract(&aim, &mid, &delta);
    PSVECAdd(p1, &delta, p1);
}
