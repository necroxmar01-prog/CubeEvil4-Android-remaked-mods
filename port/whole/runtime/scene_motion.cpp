// Mods: scenery of a room pack that moves (DevJunior, 24.12.2026, the village: "te siguen faltando los efectos y la atmosfera"):
// low mist that drifts, torches that flicker, leaves that fall. The pack marks its objects in the room's object list (SMX):
// the flags' upper half kMagic, bits 8..11 the kind; no file of the disc has such flags. Moved each frame from where the pack put
// them: a few objects, no particles, so it costs next to nothing (port/tools/room_village_build.py makes them).
#include "types.h"
#include "global.h"
#include "main.h"
#include "obj.h"
#include "scroll.h"

#include <math.h>
#include <string.h>

extern GLOBAL_WK* pG;
extern cSmxData* pSmx;

extern "C" void re4_log(const char* fmt, ...);

namespace {

const u32 kMagic = 0x44560000;
enum { kDrift = 1, kFlame = 2, kFall = 3 };
const f32 kFallPeriod = 4000.0f;  // mm: the leaves repeat upwards at this distance (LEAF_PERIOD in the tool)

struct Mover {
    cObj* obj;
    Vec pos, ang, scale;
};
Mover gMovers[8];
f32 off(f32 v) { return v < 0.0f ? -v : v; }
int gRoom = -1;
cSmxData* gList;

}  // namespace

extern "C" {

// Where kind `kind` stands `seconds` in: `move` added to its place, `size` times its scale, its turn (radians)
void re4_scene_motion(int kind, float seconds, float phase, float move[3], float size[3], float* turn)
{
    move[0] = move[1] = move[2] = 0.0f;
    size[0] = size[1] = size[2] = 1.0f;
    *turn = 0.0f;
    const f32 t = seconds;
    if (kind == kDrift) {
        move[0] = 1300.0f * sinf(t * 0.13f + phase) + 350.0f * sinf(t * 0.31f + phase * 2.0f);
        move[1] = 70.0f * sinf(t * 0.23f + phase);
        move[2] = 1100.0f * sinf(t * 0.10f + phase * 1.7f + 1.0f);
    } else if (kind == kFlame) {
        const f32 a = sinf(t * 11.0f + phase) * 0.5f + sinf(t * 17.3f + phase * 3.0f) * 0.3f + sinf(t * 29.1f) * 0.2f;
        size[1] = 1.0f + 0.16f * a;
        size[0] = size[2] = 1.0f - 0.07f * a;
        *turn = 0.5f * sinf(t * 2.3f + phase);
    } else if (kind == kFall) {
        move[0] = 420.0f * sinf(t * 0.7f + phase);
        move[1] = -fmodf(t * 560.0f, kFallPeriod);
        move[2] = 300.0f * sinf(t * 0.5f + phase + 0.8f);
    }
}

// runtime/free_move.cpp re4_player_after_routine, each frame the player lives in
void re4_scene_motion_frame(void)
{
    if (!pG || pG->Rno0 != 3 || !pSmx) {
        gRoom = -1;
        return;
    }
    if (gRoom != (int) pG->room_id || gList != pSmx) {
        gRoom = pG->room_id;
        gList = pSmx;
        memset(gMovers, 0, sizeof gMovers);
    }
    int n = 0;
    cSmxWork* w = pSmx->at(0);
    for (int i = 0; i < pSmx->nData && n < 8; i++, w++) {
        if ((w->Flag & 0xFFFF0000u) != kMagic || w->ModelNo > 0xF9) {
            continue;
        }
        Mover& m = gMovers[n];
        cObj* obj = SmdGetObjPtr(w->ModelNo);
        n++;
        if (!obj || !obj->isAlive()) {
            m.obj = 0;
            continue;
        }
        if (m.obj != obj) {
            m.obj = obj;
            m.pos = obj->pos;
            m.ang = obj->ang;
            m.scale = obj->scale;
            re4_log("scenery: object %d of room %x moves (kind %d)", (int) w->ModelNo, gRoom, (int) ((w->Flag >> 8) & 15));
        }
        f32 move[3], size[3], turn;
        re4_scene_motion((w->Flag >> 8) & 15, (f32) (pG->Frame_cnt % 1080000u) / 30.0f, 1.7f * (f32) n, move, size, &turn);
        obj->pos.x = m.pos.x + move[0];
        obj->pos.y = m.pos.y + move[1];
        obj->pos.z = m.pos.z + move[2];
        obj->ang.y = m.ang.y + turn;
        obj->scale.x = m.scale.x * size[0];
        obj->scale.y = m.scale.y * size[1];
        obj->scale.z = m.scale.z * size[2];
        obj->matUpdate();
    }
}

// The runtime test: steady steps, the leaves' jump exactly their period. 0, else what is wrong
int re4_scene_motion_probe(void)
{
    int bad = 0;
    f32 a[3], b[3], s[3], turn;
    for (int kind = kDrift; kind <= kFall; kind++) {
        for (int f = 0; f < 3000; f++) {
            re4_scene_motion(kind, f / 30.0f, 1.7f, a, s, &turn);
            bad |= s[0] < 0.85f || s[0] > 1.15f || s[1] < 0.8f || s[1] > 1.2f ? 1 : 0;
            re4_scene_motion(kind, (f + 1) / 30.0f, 1.7f, b, s, &turn);
            f32 y = b[1] - a[1];
            y = kind == kFall && y > 0.0f ? y - kFallPeriod : y;
            bad |= off(b[0] - a[0]) > 12.0f || off(b[2] - a[2]) > 12.0f || off(y) > 20.0f ? 1 << kind : 0;
        }
    }
    return bad;
}

}  // extern "C"
