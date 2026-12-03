// The combat's tuning file of a mods pack, melee/combat.cfg (next to finish.dat and fincam.dat): wish of DevJunior,
// 01.12.2026: "Esto debería poder modificarse en la app studio y también las cámaras para ver cómo queda y aparte
// guardarse". CubeEvil4 Studio writes it (its Combat tab, with the pair and the camera in its preview); the game reads
// it (runtime/finisher.cpp: the pairs' spacing; runtime/finisher_cam.cpp: the finishers' cameras and the action shot
// of kicks, the parry's answer and the knife escapes) and reads it again when it changes.
//
// Header only and without the game's types: the Studio (port/android-decomp/app/src/main/cpp/studio_jni.cpp) and the
// game compute with the same functions, so the preview shows what the game does.
//
// The file is text, one section per pair, camera or shot; unknown lines and keys are skipped:
//   [pair escape-front]      the Ganado's place against Leon at the pair's start (finish.dat's x, z in Leon's frame)
//   apart = 0                mm further away (-: nearer), along the line between them
//   side = 0                 mm to Leon's left (+x of his frame)
//   turn = 0                 degrees the Ganado turned (his heading)
//   [camera standing-c2]     a finisher's camera track (fincam.dat)
//   distance = 100           % of its distance from the pivot (Leon's chest, half a metre in front)
//   height = 0               mm up
//   side = 0                 mm to Leon's left
//   fov = 0                  degrees wider (-: narrower)
//   [shot kick]              the action shot (also [shot parry], [shot escape]): round the middle of the two
//   start = 106              degrees from Leon's forward line where it begins
//   sweep = 34               degrees it goes round towards his back over the move
//   far = 2400 / near = 1750 mm from the middle at the start / the end
//   low = 480 / rise = 180   mm under the middle at the start, rising by
//   zoom = 86 / punch = 78   % of the game's field of view, on the blow (eased back over 4 frames)
//   shake = 45               mm, over shake_frames = 5 frames from the blow
//   hit = 42                 % of the move where the blow lands
#ifndef RE4_COMBAT_CFG_H
#define RE4_COMBAT_CFG_H

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace re4combat {

enum { kMaxPairs = 32, kMaxCams = 32, kShotKick = 0, kShotParry = 1, kShotEscape = 2, kShots = 3 };

struct Pair {
    char name[17];
    float apart, side, turn;  // mm, mm, radians
};

struct CamAdj {
    char name[17];
    float distance, height, side, fov;  // share (1 as made), mm, mm, degrees
};

struct Shot {
    float start, sweep;   // radians
    float far_, near_;    // mm
    float low, rise;      // mm
    float zoom, punch;    // shares of the game's field of view
    float shake;          // mm
    int shakeFrames;
    float hit;            // share of the move
};

struct Tuning {
    Pair pairs[kMaxPairs];
    int pairCount;
    CamAdj cams[kMaxCams];
    int camCount;
    Shot shots[kShots];
};

inline const char* shotName(int i)
{
    return i == kShotKick ? "kick" : i == kShotParry ? "parry" : "escape";
}

inline Shot defaultShot(int i)
{
    Shot s;
    s.start = 1.85f;
    s.sweep = 0.60f;
    s.far_ = 2400.0f;
    s.near_ = 1750.0f;
    s.low = 480.0f;
    s.rise = 180.0f;
    s.zoom = 0.86f;
    s.punch = 0.78f;
    s.shake = 45.0f;
    s.shakeFrames = 5;
    s.hit = i == kShotEscape ? 0.25f : 0.42f;
    return s;
}

inline void defaults(Tuning* t)
{
    memset(t, 0, sizeof(*t));
    for (int i = 0; i < kShots; i++) {
        t->shots[i] = defaultShot(i);
    }
}

inline float absf(float v)
{
    return v < 0.0f ? -v : v;  // (the game's math.h has no fabsf)
}

inline float degToRad(float d)
{
    return d * 0.017453293f;
}

inline const Pair* pairOf(const Tuning* t, const char* name)
{
    for (int i = 0; t && i < t->pairCount; i++) {
        if (strcmp(t->pairs[i].name, name) == 0) {
            return &t->pairs[i];
        }
    }
    return 0;
}

inline const CamAdj* camOf(const Tuning* t, const char* name)
{
    for (int i = 0; t && i < t->camCount; i++) {
        if (strcmp(t->cams[i].name, name) == 0) {
            return &t->cams[i];
        }
    }
    return 0;
}

// The text read into `out` (defaults where it says nothing); false if it holds no section at all
inline bool parse(const char* text, unsigned long n, Tuning* out)
{
    defaults(out);
    int kind = 0;  // 1 pair, 2 camera, 3 shot
    void* cur = 0;
    bool any = false;
    unsigned long i = 0;
    while (i < n) {
        unsigned long e = i;
        while (e < n && text[e] != '\n') {
            e++;
        }
        char line[160];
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
            kind = 0;
            cur = 0;
            char* close = strchr(s, ']');
            if (!close) {
                continue;
            }
            *close = 0;
            char* word = s + 1;
            char* name = strchr(word, ' ');
            if (!name) {
                continue;
            }
            *name++ = 0;
            while (*name == ' ') {
                name++;
            }
            if (!*name || strlen(name) > 16) {
                continue;
            }
            if (strcmp(word, "pair") == 0 && out->pairCount < kMaxPairs) {
                Pair* p = &out->pairs[out->pairCount++];
                memset(p, 0, sizeof(*p));
                strcpy(p->name, name);
                kind = 1, cur = p, any = true;
            } else if (strcmp(word, "camera") == 0 && out->camCount < kMaxCams) {
                CamAdj* c = &out->cams[out->camCount++];
                memset(c, 0, sizeof(*c));
                strcpy(c->name, name);
                c->distance = 1.0f;
                kind = 2, cur = c, any = true;
            } else if (strcmp(word, "shot") == 0) {
                for (int k = 0; k < kShots; k++) {
                    if (strcmp(name, shotName(k)) == 0) {
                        kind = 3, cur = &out->shots[k], any = true;
                    }
                }
            }
            continue;
        }
        char* eq = strchr(s, '=');
        if (!eq || !cur) {
            continue;
        }
        *eq = 0;
        char* key = s;
        char* ke = eq;
        while (ke > key && (ke[-1] == ' ' || ke[-1] == '\t')) {
            *--ke = 0;
        }
        char* stop = 0;
        const float v = (float) strtod(eq + 1, &stop);
        if (stop == eq + 1 || !(v == v) || absf(v) > 100000.0f) {
            continue;
        }
        if (kind == 1) {
            Pair* p = (Pair*) cur;
            if (!strcmp(key, "apart")) p->apart = v;
            else if (!strcmp(key, "side")) p->side = v;
            else if (!strcmp(key, "turn")) p->turn = degToRad(v);
        } else if (kind == 2) {
            CamAdj* c = (CamAdj*) cur;
            if (!strcmp(key, "distance")) c->distance = v < 10.0f ? 0.1f : v / 100.0f;
            else if (!strcmp(key, "height")) c->height = v;
            else if (!strcmp(key, "side")) c->side = v;
            else if (!strcmp(key, "fov")) c->fov = v;
        } else if (kind == 3) {
            Shot* h = (Shot*) cur;
            if (!strcmp(key, "start")) h->start = degToRad(v);
            else if (!strcmp(key, "sweep")) h->sweep = degToRad(v);
            else if (!strcmp(key, "far")) h->far_ = v < 300.0f ? 300.0f : v;
            else if (!strcmp(key, "near")) h->near_ = v < 300.0f ? 300.0f : v;
            else if (!strcmp(key, "low")) h->low = v;
            else if (!strcmp(key, "rise")) h->rise = v;
            else if (!strcmp(key, "zoom")) h->zoom = v < 30.0f ? 0.3f : v / 100.0f;
            else if (!strcmp(key, "punch")) h->punch = v < 30.0f ? 0.3f : v / 100.0f;
            else if (!strcmp(key, "shake")) h->shake = v < 0.0f ? 0.0f : v;
            else if (!strcmp(key, "shake_frames")) h->shakeFrames = v < 0.0f ? 0 : v > 30.0f ? 30 : (int) v;
            else if (!strcmp(key, "hit")) h->hit = v < 0.0f ? 0.0f : v > 100.0f ? 1.0f : v / 100.0f;
        }
    }
    return any;
}

// A pair's start (x, z: the enemy in Leon's frame; ang: Leon's turn to face him; heading: the enemy's against
// Leon's) moved by its tuning: `apart` along the line between them, `side` across it, `turn` added to the heading;
// Leon's turn follows the new place (the finishers' packer writes it as -atan2(x, z))
inline void tunePair(const Pair* p, float* x, float* z, float* ang, float* heading)
{
    if (!p) {
        return;
    }
    const float d = sqrtf(*x * *x + *z * *z);
    float ux = 0.0f, uz = 1.0f;
    if (d > 1.0f) {
        ux = *x / d, uz = *z / d;
    }
    const bool own = absf(*ang + atan2f(*x, *z)) < 0.02f || d <= 1.0f;
    *x += ux * p->apart + uz * p->side;
    *z += uz * p->apart - ux * p->side;
    if (own && (*x != 0.0f || *z != 0.0f)) {
        *ang = -atan2f(*x, *z);
    }
    *heading += p->turn;
}

// A finisher camera's sample (Leon's frame: place, look; field of view in degrees) moved by its tuning: the place
// nearer / further from the pivot, up, to the side; the look turned to keep what it looked at (the point as far
// along its old line as the old place was from the pivot)
inline void tuneCam(const CamAdj* c, const float pivot[3], float pos[3], float look[3], float* fov)
{
    if (!c) {
        return;
    }
    const float dx = pos[0] - pivot[0], dy = pos[1] - pivot[1], dz = pos[2] - pivot[2];
    const float reach = sqrtf(dx * dx + dy * dy + dz * dz);
    const float aim[3] = {pos[0] + look[0] * reach, pos[1] + look[1] * reach, pos[2] + look[2] * reach};
    pos[0] = pivot[0] + dx * c->distance + c->side;
    pos[1] = pivot[1] + dy * c->distance + c->height;
    pos[2] = pivot[2] + dz * c->distance;
    float l[3] = {aim[0] - pos[0], aim[1] - pos[1], aim[2] - pos[2]};
    const float ll = sqrtf(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
    if (ll > 1.0f) {
        look[0] = l[0] / ll, look[1] = l[1] / ll, look[2] = l[2] / ll;
    }
    *fov += c->fov;
    *fov = *fov < 5.0f ? 5.0f : *fov > 150.0f ? 150.0f : *fov;
}

// The action shot's place at the share t of the move (frame of last): round `mid` from `fwd` (Leon towards the
// Ganado, flat) to `side` (flat, the side it is shot from), shaken after the blow
inline void shotPlace(const Shot& s, const float mid[3], const float fwd[3], const float side[3], float t, float frame,
                      float last, float out[3])
{
    const float e = t * t * (3.0f - 2.0f * t);
    const float th = s.start - s.sweep * e;
    const float d = s.far_ + (s.near_ - s.far_) * e;
    const float c = cosf(th), sn = sinf(th);
    out[0] = mid[0] + (fwd[0] * c + side[0] * sn) * d;
    out[1] = mid[1] - s.low + s.rise * e;
    out[2] = mid[2] + (fwd[2] * c + side[2] * sn) * d;
    const float since = frame - s.hit * last;
    if (s.shakeFrames > 0 && since >= 0.0f && since < (float) s.shakeFrames) {
        const float a = s.shake * (1.0f - since / (float) s.shakeFrames);
        out[0] += side[0] * a * sinf(since * 2.6f);
        out[2] += side[2] * a * sinf(since * 2.6f);
        out[1] += a * 0.6f * cosf(since * 3.1f);
    }
}

// The action shot's field of view as a share of the game's at `frame`
inline float shotZoom(const Shot& s, float frame, float last)
{
    const float since = frame - s.hit * last;
    return since >= 0.0f && since < 4.0f ? s.punch + (s.zoom - s.punch) * since / 4.0f : s.zoom;
}

}  // namespace re4combat

#endif
