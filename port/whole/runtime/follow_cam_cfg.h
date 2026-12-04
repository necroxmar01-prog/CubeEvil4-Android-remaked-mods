// The 2023 remake's follow camera for Leon walking and standing (wish of DevJunior, 03.12.2026: "pon la cámara de
// Resident Evil 4 remake de movimiento, para que combine todos nuestro sistema"): the shoulder camera
// (CameraQuasiFPS, patch 0967) put further back and lower, over the right shoulder, Leon on the left of the picture,
// pulled back a little while he runs; looking up and down and the free camera's turn stay the player's. Values after
// the remake's player camera (the "Better Camera" mod's ch0a0z0 / ch3a8z0 settings: pivot 1.3-1.4 m high, 0.23-0.4 m
// to the right, 1.6-1.7 m behind).
//
// Header only and without the game's types: the game (runtime/follow_cam.cpp) and CubeEvil4 Studio (Combat tab,
// "Camera": Leon seen through it) take the same shape from here. A mod pack's melee/camera.cfg changes it:
//   [follow]
//   distance = 1700     mm behind the pivot
//   height = 1450       mm: the pivot over his feet
//   side = 400          mm to his right (negative: over the left shoulder)
//   pitch = -6          degrees the camera looks down (-) or up (+) with the stick at rest
//   fov = 50            degrees (vertical; 0: the game's)
//   run_back = 350      mm further back while he runs
//   run_fov = 3         degrees wider while he runs
//   ease = 15           % a frame towards the remake's shape and back (aiming: the game's own camera)
//   dodge_follow = 100  % of the way to Leon the camera closes each frame while he dodges (the game's: 20; DevJunior,
//                       03.12.2026: "las cámaras cuando Leon esquive ... tiene que seguirlo rápidamente"; 65 at first,
//                       100 since "debe seguirlo ... al mismo ritmo para que no haya desface": in step with him); also
//                       with the remake's camera off
//   dodge_blur = 12     game frames of the blur round Leon after a perfect dodge (an enemy's blow through him while
//                       the dodge keeps him unhurt: "si logra esquivar de una forma perfecta deben hacer un pequeño
//                       blur"); 0: none
// Leon's movement to taste, the same file's [move] (wish of DevJunior, 03.12.2026, a video of the remake: "aceleraste
// demasiado las animaciones, lo de la aceleración y la velocidad de movimiento si lo puedo editar en el estudio estaría
// bien"; runtime/locomotion.cpp, dodge.cpp, free_move.cpp):
//   [move]
//   walk = 100          % of his walk's speed (the game's walk matched by the remake's)
//   jog = 100           % of the jog's (runtime/locomotion.cpp kJogPace of the game's run)
//   sprint = 100        % of the sprint's
//   turn = 100          % of the turns' speed (turns about and in place, the stick's turn of free movement)
//   dodge = 100         % of the dodges' pace against their clips (1.3 before 03.12.2026: "too fast")
//   crouch = 100        % of the crouched walk (55 % of the walk at 100)
//   dodge_style = 0     0 the remake's light steps (forward, back, left, right; the stick's way), 1 the rolls
//   roll_running = 1    1: running or sprinting the dodge forward is the roll, whatever the style
//   bullet_time = 75    game frames of bullet time after a perfect dodge begun while aiming (0: none; runtime/dodge.cpp)
//   bullet_slow = 50    % of their pace the enemies keep in it (25..75: they move every 4th .. every 2nd frame)
#ifndef RE4_FOLLOW_CAM_CFG_H
#define RE4_FOLLOW_CAM_CFG_H

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace re4cam {

struct Tuning {
    float distance, height, side, pitch, fov, runBack, runFov, ease, dodgeFollow, dodgeBlur;
    // [move]: shares (1 = 100 %), the dodge's style and the roll running
    float walk, jog, sprint, turn, dodge, crouch;
    float bullet, bulletSlow;  // the bullet time's game frames (0 none), the enemies' pace in it (share)
    int dodgeStyle, rollRunning;
};

// The game's shoulder camera standing (cam_qfps.cpp g_transOfs[0][0][1]): its eye, close point, target, field of view
struct Ofs {
    float cam[3], close[3], target[3], fov;
};

inline void defaults(Tuning* t)
{
    t->distance = 1700.0f;
    t->height = 1450.0f;
    t->side = 400.0f;
    t->pitch = -6.0f;
    t->fov = 50.0f;
    t->runBack = 350.0f;
    t->runFov = 3.0f;
    t->ease = 0.15f;
    t->dodgeFollow = 1.0f;
    t->dodgeBlur = 12.0f;
    t->walk = t->jog = t->sprint = t->turn = t->dodge = t->crouch = 1.0f;
    t->dodgeStyle = 0;
    t->bullet = 75.0f;
    t->bulletSlow = 0.5f;
    t->rollRunning = 1;
}

inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

// `out` from the text (`n` bytes); true: the section read
inline bool parse(const char* text, unsigned long n, Tuning* out)
{
    defaults(out);
    bool in = false, any = false, mv = false;
    unsigned long i = 0;
    while (i < n) {
        unsigned long e = i;
        while (e < n && text[e] != '\n') {
            e++;
        }
        char line[200];
        unsigned long len = e - i < sizeof(line) - 1 ? e - i : sizeof(line) - 1;
        memcpy(line, text + i, len);
        line[len] = 0;
        i = e + 1;
        char* hash = strchr(line, '#');
        if (hash) {
            *hash = 0;
        }
        char* s = line;
        while (*s == ' ' || *s == '\t') {
            s++;
        }
        char* end = s + strlen(s);
        while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) {
            *--end = 0;
        }
        if (!*s) {
            continue;
        }
        if (*s == '[') {
            in = strncmp(s, "[follow]", 8) == 0;
            mv = strncmp(s, "[move]", 6) == 0;
            any |= in;
            continue;
        }
        char* eq = strchr(s, '=');
        if (!eq || (!in && !mv)) {
            continue;
        }
        *eq = 0;
        char* ke = eq;
        while (ke > s && (ke[-1] == ' ' || ke[-1] == '\t')) {
            *--ke = 0;
        }
        char* stop = 0;
        const float v = (float) strtod(eq + 1, &stop);
        if (stop == eq + 1 || !(v == v)) {
            continue;
        }
        if (mv) {
            if (!strcmp(s, "walk")) out->walk = clampf(v, 50.0f, 200.0f) / 100.0f;
            else if (!strcmp(s, "jog")) out->jog = clampf(v, 50.0f, 200.0f) / 100.0f;
            else if (!strcmp(s, "sprint")) out->sprint = clampf(v, 50.0f, 200.0f) / 100.0f;
            else if (!strcmp(s, "turn")) out->turn = clampf(v, 40.0f, 250.0f) / 100.0f;
            else if (!strcmp(s, "dodge")) out->dodge = clampf(v, 50.0f, 200.0f) / 100.0f;
            else if (!strcmp(s, "crouch")) out->crouch = clampf(v, 50.0f, 200.0f) / 100.0f;
            else if (!strcmp(s, "dodge_style")) out->dodgeStyle = v >= 0.5f ? 1 : 0;
            else if (!strcmp(s, "roll_running")) out->rollRunning = v >= 0.5f ? 1 : 0;
            else if (!strcmp(s, "bullet_time")) out->bullet = (float) (int) clampf(v, 0.0f, 300.0f);
            else if (!strcmp(s, "bullet_slow")) out->bulletSlow = clampf(v, 25.0f, 75.0f) / 100.0f;
            continue;
        }
        if (!strcmp(s, "distance")) out->distance = clampf(v, 300.0f, 5000.0f);
        else if (!strcmp(s, "height")) out->height = clampf(v, 300.0f, 3000.0f);
        else if (!strcmp(s, "side")) out->side = clampf(v, -1500.0f, 1500.0f);
        else if (!strcmp(s, "pitch")) out->pitch = clampf(v, -45.0f, 45.0f);
        else if (!strcmp(s, "fov")) out->fov = v <= 0.0f ? 0.0f : clampf(v, 20.0f, 100.0f);
        else if (!strcmp(s, "run_back")) out->runBack = clampf(v, 0.0f, 2000.0f);
        else if (!strcmp(s, "run_fov")) out->runFov = clampf(v, 0.0f, 20.0f);
        else if (!strcmp(s, "ease")) out->ease = clampf(v, 1.0f, 100.0f) / 100.0f;
        else if (!strcmp(s, "dodge_follow")) out->dodgeFollow = clampf(v, 20.0f, 100.0f) / 100.0f;
        else if (!strcmp(s, "dodge_blur")) out->dodgeBlur = clampf(v, 0.0f, 30.0f);
    }
    return any;
}

// The game's standing camera (g_transOfs[0][0][1]): where it looks from the eye, the turn and the pitch its look up /
// down and the free camera's turn are measured from
const float kGameEye[3] = {-500.0f, 1765.0f, -1190.0f};
const float kGameTarget[3] = {0.0f, 1340.0f, 1480.0f};

inline void lookOf(const float* eye, const float* target, float* yaw, float* pitch)
{
    const float dx = target[0] - eye[0], dy = target[1] - eye[1], dz = target[2] - eye[2];
    *yaw = atan2f(dx, dz);
    *pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
}

// The remake's shape for the game's camera `gc` of this frame (Leon's frame: x his left, y up, z ahead; mm), `run`
// 0..1 how much he runs. The game's look up / down and turn (its pitch and yaw against its standing camera's) carry
// over; the eye sits `distance` (+ run_back) behind the pivot over his right shoulder, the close point (the nearest
// the wall check brings the camera) between his head and the pivot.
inline void shape(const Tuning& t, const Ofs& gc, float run, Ofs* out)
{
    float gy, gp, ny, np;
    lookOf(gc.cam, gc.target, &gy, &gp);
    lookOf(kGameEye, kGameTarget, &ny, &np);
    const float yaw = gy - ny;
    const float pitch = clampf(gp - np + t.pitch * 0.017453292f, -1.3f, 1.3f);
    const float dist = t.distance + run * t.runBack;
    const float f[3] = {0.0f, sinf(pitch), cosf(pitch)};
    const float pivot[3] = {-t.side, t.height, 0.0f};
    float cam[3], target[3], close[3];
    for (int k = 0; k < 3; k++) {
        cam[k] = pivot[k] - f[k] * dist;
        target[k] = pivot[k] + f[k] * 3000.0f;
    }
    close[0] = -t.side * 0.4f;
    close[1] = t.height;
    close[2] = 0.0f;
    const float c = cosf(yaw), s = sinf(yaw);
    const float* in[3] = {cam, close, target};
    float* to[3] = {out->cam, out->close, out->target};
    for (int k = 0; k < 3; k++) {
        to[k][0] = c * in[k][0] + s * in[k][2];
        to[k][1] = in[k][1];
        to[k][2] = -s * in[k][0] + c * in[k][2];
    }
    out->fov = t.fov > 0.0f ? t.fov + run * t.runFov : gc.fov;
}

// The game's standing camera turned to look up (+) or down (-) by `pitchDeg` (CubeEvil4 Studio's preview of the
// stick's look)
inline void gameStanding(float pitchDeg, Ofs* out)
{
    const float a = pitchDeg * 0.017453292f, c = cosf(a), s = sinf(a);
    for (int k = 0; k < 3; k++) {
        out->cam[k] = kGameEye[k];
        out->close[k] = 0.0f;
    }
    // the target turned about the eye's horizontal axis (the look's own pitch changes by `a`)
    const float d[3] = {kGameTarget[0] - kGameEye[0], kGameTarget[1] - kGameEye[1], kGameTarget[2] - kGameEye[2]};
    const float h = sqrtf(d[0] * d[0] + d[2] * d[2]);
    const float nh = h * c - d[1] * s, ny = h * s + d[1] * c;
    out->target[0] = kGameEye[0] + d[0] / h * nh;
    out->target[1] = kGameEye[1] + ny;
    out->target[2] = kGameEye[2] + d[2] / h * nh;
    out->fov = 50.0f;
}

}  // namespace re4cam

#endif
