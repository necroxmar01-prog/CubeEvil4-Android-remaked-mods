// The 2023 remake's follow camera (wish of DevJunior, 03.12.2026: "pon la cámara de Resident Evil 4 remake de
// movimiento, para que combine todos nuestro sistema"). Patch 0967 (cam_qfps.cpp CameraQuasiFPS::move, after
// calcOffset) hands the shoulder camera's offset of this frame here: while Leon walks or stands (the transit tables,
// m_site 2 / 3) it eases into the remake's shape (runtime/follow_cam_cfg.h: further back, lower, over the right
// shoulder, back a little more while he runs), aiming (the ready tables) back into the game's own; the look up / down,
// the free camera's turn (patch 0900), the wall check, the far camera (patch 0171) and the smoothing stay the game's.
// The app's "Remake camera" (bit 10 of the third aim word, runtime/aim_options.cpp) switches it; a mod pack's
// melee/camera.cfg (CubeEvil4 Studio writes it, Combat tab "Camera") shapes it, read again when it changes.
#include "shop_file.h"
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "cam_qfps.h"
#include "cam_ctrl.h"
#include "follow_cam_cfg.h"

#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" const char* re4_mod_camera_path(void);  // runtime/dvd.cpp
extern "C" int re4_dodge_active(void);              // runtime/dodge.cpp
extern "C" int re4_lie_active(void);                // runtime/lying.cpp
extern "C" int re4_lie_camera(Vec* cam, Vec* close, Vec* target, float* fov, int init);
extern cPlayer* pPL;
extern GLOBAL_WK* pG;

extern "C" int re4_plays_as_leon(void);  // runtime/cheats.cpp: Leon, or HUNK in the story (his skeleton and motions)
namespace {

std::atomic<int> gOn(-1);  // the app's switch; -1 none sent yet (the PC: RE4_REMAKE_CAMERA, else off)
re4cam::Tuning gTune;
bool gTuned;
char gPath[1600];
long long gStamp = -2;
unsigned gCalls;
f32 gWeight, gRun;
unsigned gSaid;
// a dodge: the game's smoothing (CamSmth, 0.8 of the last place kept a frame) eased to the pack's dodge_follow
const f32 kGameSmooth = 0.8f;     // cam_qfps.cpp: CamSmth's ratio of the shoulder camera
// (03.12.2026, DevJunior: "debe seguirlo cuando haga los esquives al mismo ritmo para que no haya desface, el movimiento
// tiene que ser fluido") in over kDodgeEaseIn frames (the lag the camera had when he set off taken up, not jumped), back
// to the game's over kDodgeEaseBack after it (he runs on out of a dodge: the game's lag comes back slowly)
// (11.12.2026, DevJunior: "que la cámara lo siga al instante y no tenga diley para seguirse moviendo fluido") in over 2
// frames (all at once the lag he had running would jump), and after the dodge the quick follow kept while he walks or
// runs on out of it; the game's lag comes back only once he stops
const f32 kDodgeEaseIn = 0.5f;    // 2 frames (0.34, about 3, before)
const f32 kDodgeEaseBack = 0.05f; // about 20 frames (0.12 before)
f32 gDodge;                       // 1 dodging, down to 0 after it
f32 gDodgeRatio;                  // the smoothing set for the dodge this frame (re4_follow_cam_after puts it back)
unsigned gDodgeSaid;
// (DevJunior, 22.12.2026: "la cámara cuando hace la voltereta tiene delay"; his video 129647, pictures 7.2 s on) the
// camera kept its height while the dive roll took his hips from 1.5 m down to 0.12 m: he left the picture at the bottom
// and came back only as he stood up. It goes down with him now, as the remake's does: kDropShare of his hips' way
// below kHipsStand, at most kDropMost, close behind him down, a little slower up again
const f32 kHipsStand = 880.0f;    // mm of the hips over the floor below which the camera begins to go down
const f32 kDropShare = 0.85f;
const f32 kDropMost = 620.0f;
const f32 kDropDown = 0.6f;       // of the way a frame
const f32 kDropUp = 0.3f;
f32 gDrop;
bool gLying;                      // the lying aim's camera has a share (runtime/lying.cpp)

bool switchedOn()
{
    int v = gOn.load();
    if (v < 0) {
        const char* env = getenv("RE4_REMAKE_CAMERA");
        v = env ? atoi(env) != 0 : 0;
    }
    return v != 0;
}

int gTuneVersion;

void tuning()
{
    const char* path = re4_mod_camera_path();
    const bool again = !gTuned || strcmp(path, gPath) != 0;
    if (again) {
        snprintf(gPath, sizeof(gPath), "%s", path);
        gStamp = -2;
    }
    if (!again && ++gCalls < 30) {
        return;
    }
    gCalls = 0;
    struct stat st;
    const long long stamp = *gPath && stat(gPath, &st) == 0
                                ? ((long long) st.st_mtime * 1000000000LL + st.st_mtim.tv_nsec) ^ (long long) st.st_size
                                : -1;
    if (gTuned && stamp == gStamp) {
        return;
    }
    gTuned = true;
    gStamp = stamp;
    gTuneVersion++;
    re4cam::defaults(&gTune);
    FILE* f = stamp != -1 ? re4_mod_fopen(gPath) : 0;
    if (f) {
        static char text[8 * 1024];
        const size_t n = fread(text, 1, sizeof(text) - 1, f);
        fclose(f);
        text[n] = 0;
        re4cam::parse(text, (unsigned long) n, &gTune);
    }
    re4_log("camera: the remake's follow camera %s: distance %.0f, pivot %.0f high, %.0f to the right, pitch %.0f, "
            "fov %.0f, running +%.0f mm +%.0f deg",
            f ? gPath : "(the defaults)", (double) gTune.distance, (double) gTune.height, (double) gTune.side,
            (double) gTune.pitch, (double) gTune.fov, (double) gTune.runBack, (double) gTune.runFov);
}

}  // namespace

extern "C" {

// runtime/dodge.cpp: the perfect dodge's blur in game frames (the pack's camera.cfg dodge_blur)
float re4_follow_cam_dodge_blur(void)
{
    tuning();
    return gTune.dodgeBlur;
}

// Leon's movement to taste (camera.cfg [move]; runtime/locomotion.cpp, dodge.cpp, free_move.cpp): 0 walk, 1 jog,
// 2 sprint, 3 turn, 4 dodge, 5 crouch (shares), 6 the dodge's style (0 steps, 1 rolls), 7 the roll running (0 / 1),
// 8 the bullet time's game frames (0 none), 9 the enemies' pace in it (share)
float re4_move_tune(int i)
{
    tuning();
    const re4cam::Tuning& t = gTune;
    switch (i) {
    case 0: return t.walk;
    case 1: return t.jog;
    case 2: return t.sprint;
    case 3: return t.turn;
    case 4: return t.dodge;
    case 5: return t.crouch;
    case 6: return (float) t.dodgeStyle;
    case 7: return (float) t.rollRunning;
    case 8: return t.bullet;
    case 9: return t.bulletSlow;
    default: return 1.0f;
    }
}

// a number that changes whenever camera.cfg was read anew (runtime/locomotion.cpp fits the movements again)
int re4_move_tune_version(void)
{
    tuning();
    return gTuneVersion;
}

void re4_follow_cam_set(int v)
{
    v = v ? 1 : 0;
    if (gOn.exchange(v) != v) {
        re4_log("camera: the remake's follow camera %s", v ? "on" : "off");
    }
}

static void followCam(QFPS_OFFSET* ofs, int site, int init);

// Patch 0967 (CameraQuasiFPS::move, after calcOffset): the offset of this frame (Leon's frame), its site (2 / 3 the
// walk's), the camera's first frame
void re4_follow_cam(void* p, int site, int init)
{
    QFPS_OFFSET* ofs = (QFPS_OFFSET*) p;
    followCam(ofs, site, init);
    f32 want = 0.0f;
    if (!init && (re4_dodge_active() || re4_lie_active())) {
        const cParts* hips = pPL->getPartsPtr(0);
        if (hips) {
            want = (kHipsStand - (hips->world.y - pPL->pos.y)) * kDropShare;
            want = want < 0.0f ? 0.0f : want > kDropMost ? kDropMost : want;
        }
    }
    gDrop = init ? 0.0f : gDrop + (want - gDrop) * (want > gDrop ? kDropDown : kDropUp);
    if (gDrop < 1.0f && want == 0.0f) {
        gDrop = 0.0f;
    }
    ofs->m_campos[0].y -= gDrop;
    ofs->m_campos[1].y -= gDrop;
    ofs->m_target.y -= gDrop;
    gLying = re4_lie_camera(&ofs->m_campos[0], &ofs->m_campos[1], &ofs->m_target, &ofs->m_fovy, init) != 0;
}

static void followCam(QFPS_OFFSET* ofs, int site, int init)
{
    // (DevJunior, 03.12.2026: "las cámaras cuando Leon esquive o haga la voltereta o se lance hacia un lado ... tiene
    // que seguirlo rápidamente") with any camera: the game's smoothing loosened while he dodges
    const bool dodging = !init && re4_dodge_active();
    if (dodging || gDodge > 0.0f) {
        tuning();
        const bool movingOn = pPL && pPL->r_no_0 == 0 && (pPL->r_no_1 == 1 || pPL->r_no_1 == 3);  // walk / run
        gDodge = dodging ? (gDodge + kDodgeEaseIn < 1.0f ? gDodge + kDodgeEaseIn : 1.0f)
                 : movingOn && gDodge >= 1.0f ? 1.0f
                 : (gDodge > kDodgeEaseBack ? gDodge - kDodgeEaseBack : 0.0f);
        // (22.12.2026) always all of the way: a camera.cfg saved in the Studio before 11.12.2026 still held 65 %
        const f32 keep = 0.0f;
        gDodgeRatio = kGameSmooth + (keep - kGameSmooth) * gDodge;
        CamSmth.setRatio(gDodgeRatio);
        if (dodging && gDodgeSaid < 3) {
            gDodgeSaid++;
            re4_log("camera: following the dodge, %.0f %% a frame (the game's 20 %%)", (double) ((1.0f - keep) * 100.0f));
        }
    }
    const bool on = switchedOn() && pG && re4_plays_as_leon();
    const f32 want = on && site >= 2 ? 1.0f : 0.0f;
    if (on || gWeight > 0.0f) {
        tuning();
    }
    const bool running = pPL && pPL->r_no_0 == 0 && pPL->r_no_1 == 4;
    if (init) {
        gWeight = want;
        gRun = running ? 1.0f : 0.0f;
    } else {
        gWeight += (want - gWeight) * gTune.ease;
        gRun += ((running ? 1.0f : 0.0f) - gRun) * 0.1f;
        if (gWeight < 0.002f && want == 0.0f) {
            gWeight = 0.0f;
        }
    }
    if (gWeight <= 0.0f) {
        return;
    }
    re4cam::Ofs gc, rm;
    for (int k = 0; k < 3; k++) {
        gc.cam[k] = (&ofs->m_campos[0].x)[k];
        gc.close[k] = (&ofs->m_campos[1].x)[k];
        gc.target[k] = (&ofs->m_target.x)[k];
    }
    gc.fov = ofs->m_fovy;
    re4cam::shape(gTune, gc, gRun, &rm);
    const f32 w = gWeight, u = 1.0f - w;
    for (int k = 0; k < 3; k++) {
        (&ofs->m_campos[0].x)[k] = u * gc.cam[k] + w * rm.cam[k];
        (&ofs->m_campos[1].x)[k] = u * gc.close[k] + w * rm.close[k];
        (&ofs->m_target.x)[k] = u * gc.target[k] + w * rm.target[k];
    }
    ofs->m_fovy = u * gc.fov + w * rm.fov;
    if (gSaid < 3 && w > 0.99f) {
        gSaid++;
        re4_log("camera: the remake's follow camera at (%.0f, %.0f, %.0f) looking at (%.0f, %.0f, %.0f), fov %.1f",
                (double) ofs->m_campos[0].x, (double) ofs->m_campos[0].y, (double) ofs->m_campos[0].z,
                (double) ofs->m_target.x, (double) ofs->m_target.y, (double) ofs->m_target.z, (double) ofs->m_fovy);
    }
}

}  // extern "C"

// Patch 0995 (cam_qfps.cpp CameraQuasiFPS::move, after its own CamSmth.setRatio(m_walk_ratio) for the player statuses 2 /
// 4 / 8): the dodge's smoothing put back (video 129647 of DevJunior, 20.12.2026: "cuando da la voltereta la cámara no lo
// sigue en tiempo real, se queda atrás un momento": the game set its 0.8 again after re4_follow_cam, so the camera kept 80
// % of its last place a frame and the dive roll left the picture)
void re4_follow_cam_after(void)
{
    if (gDodge > 0.0f) {
        CamSmth.setRatio(gDodgeRatio);
    }
    if (gLying) {
        CamSmth.setRatio(0.3f);  // close on the aim, a little of the game's softness
    }
}
