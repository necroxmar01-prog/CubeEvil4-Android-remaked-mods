// Two players over the same Wi-Fi (DevJunior, 24.12.2026: "un modo multijugador de 2 jugadores simple"; "Wi-Fi, misma
// partida"; player 2 "puede ser otro Leon"). Compiled with the game's flags into libre4_main; the connection itself is
// net_link.cpp. Plan and limits: port/docs/multiplayer-plan.md.
//
// Both devices run their own whole game: own Leon, camera, case, menus and mods. What they share goes over the net:
//
//  - The other Leon: an event body (SetObj18) made of the models this device's Leon wears, put into the pose the other
//    device sends each frame: every part's turn against its parent, so any motion of any mod shows without its number.
//    His weapon is read from its own file into the mods' place and lies in his hand. No walls and no hits for him here.
//  - The villagers (ids 0x10..0x20 with a number in the room's list): one device plays each of them (its routine, whom
//    he goes for, his life), the other shows his pose and sends the hits he takes there (patch 1029 leaves his routine
//    out). The one whose Leon is nearer plays him; a number that grows with every change settles who does when both
//    think they do. One that only one device has is made on the other from the list as well.
//    The plaga dogs (id 0x22) go the same way (DevJunior, 25.12.2026: "¿no se pueden sincronizar?"); r100's have numbers of empty
//    entries of the list (dogs.cpp), and the host alone brings them.
//  - Everything else that can be hit (crates, barrels, doors, windows, animals, bosses): each device plays its own, and a
//    hit counts on both.
//  - The looks (DevJunior, 24.12.2026: "que cada quien seleccione su personaje"): each device tells which models its player
//    is made of (the character's file and the entries of it); the other one makes his body from the same file, or from its
//    own file of that character. In Ashley's part both play Ashley, each with the look he chose for it (gDouble).
//  - The lake (his pictures of the PC's co-op: "uno maneja y los otros disparan"): re4_net_boat.h.
//  - The way: whoever changes the room takes the other one along, with the story's flags, the opened locks and the dead.
//
// While one of them is in a menu, a cutscene or another room, nothing is shared: each device plays its own villagers.
#include "types.h"
#include "global.h"
#include "item.h"
#include "main.h"
#include "dvd.h"
#include "player.h"
#include "pl_mod.h"
#include "sce_at.h"
#include "sce_sys.h"
#include "em.h"
#include "em10.h"
#include "em22.h"
#include "em_set.h"
#include "em_sub.h"
#include "obj.h"
#include "obj18.h"
#include "model.h"
#include "motion.h"
#include <dolphin/dvd.h>

#include <atomic>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "joy.h"
#include "net_link.h"
#include "re4_core.h"
#include "re4_net_boat.h"

extern "C" void re4_log(const char* fmt, ...);
extern "C" void* re4_mod_place_alloc(unsigned long size, const char* what);  // runtime/mod_place.cpp
extern "C" void re4_formats_part_loaded(const char* name, int nest, int index, const void* part, unsigned addr);
extern "C" int re4_room_gone(void);  // core_bridge.cpp
extern "C" void re4_add_frame_hook(void (*hook)(unsigned));  // runtime/pad.cpp
extern "C" void re4_partner_shot_sound(int weapon);  // runtime/ashley_gun.cpp
extern "C" int re4_mod_em_release(const void* p);    // runtime/mod_place.cpp
extern "C" int re4_look_own(char stem[8], unsigned* size, unsigned* print);  // runtime/dvd.cpp
extern "C" void* re4_look_read(const char* stem, unsigned size, unsigned print, int* exact);
extern "C" void re4_look_last(unsigned* size, unsigned* print);
extern "C" int re4_look_selftest(void);
extern "C" cObj* re4_ashley_pistol(int* hand);        // runtime/ashley_gun.cpp
extern "C" int re4_leon_outfit(int costume);         // runtime/wardrobe.cpp
extern "C" int re4_dog_made(int no, const float* pos);  // runtime/dogs.cpp
extern "C" void re4_title_go(int how);                 // runtime/title_menu.cpp
extern "C" int re4_title_going(void);
extern "C" int re4_card_side(int online);              // runtime/core_api.cpp: the memory card for two players
extern "C" int re4_instant_game_at_title(void);        // runtime/instant_game.cpp
extern "C" int re4_touch_scene(void);                  // runtime/touch_scene.cpp
extern "C" int re4_movie_playing(void);                // runtime/movie_status.cpp
extern "C" int re4_breath_stagger(const Vec* at, f32 radius);  // runtime/breath.cpp
void re4_net_mods_link(Re4NetLink* l);               // net_mods.cpp
unsigned re4_net_mods_arrived(void);
void PlSelect(int type);                             // pl_sub.cpp

namespace {

const int kParts = 160;            // of one figure
const int kNumbers = 255;          // the room's list (0xFF: not in it)
const int kCommon = 26;            // the parts every character has under the same numbers
const u32 kWepMax = 0x200000u;     // as RE4_MOD_WEP_MAX

// ---- a figure's pose ---------------------------------------------------------------------------------------------

struct Pose {
    float pos[3];
    float ang[3];
    int parts;
    float rise;           // how high the hips are at rest (another character's legs: riseOf)
    bool aboard;          // pos: in the boat
    float q[kParts][4];   // each part against its parent
    float t[kParts][3];   // where it hangs, when not at its place of rest
    bool moved[kParts];
};

struct Out {
    u8* b;
    int n, max;
    bool ok;
    Out(u8* p, int m) : b(p), n(0), max(m), ok(true) {}
    void raw(const void* p, int size)
    {
        if (n + size > max) {
            ok = false;
            return;
        }
        memcpy(b + n, p, (size_t) size);
        n += size;
    }
    void u8_(int v) { const u8 x = (u8) v; raw(&x, 1); }
    void s16_(int v)
    {
        const int16_t x = (int16_t) (v < -32767 ? -32767 : v > 32767 ? 32767 : v);
        raw(&x, 2);
    }
    void u16_(unsigned v) { const uint16_t x = (uint16_t) v; raw(&x, 2); }
    void u32_(unsigned v) { const uint32_t x = (uint32_t) v; raw(&x, 4); }
    void f(float v) { raw(&v, 4); }
};

struct In {
    const u8* b;
    int n, max;
    bool ok;
    In(const u8* p, int m) : b(p), n(0), max(m), ok(true) {}
    void raw(void* p, int size)
    {
        if (n + size > max) {
            ok = false;
            memset(p, 0, (size_t) size);
            return;
        }
        memcpy(p, b + n, (size_t) size);
        n += size;
    }
    int u8_() { u8 x; raw(&x, 1); return x; }
    int s16_() { int16_t x; raw(&x, 2); return x; }
    unsigned u16_() { uint16_t x; raw(&x, 2); return x; }
    unsigned u32_() { uint32_t x; raw(&x, 4); return x; }
    float f()  // a place in a room, or nothing
    {
        float x;
        raw(&x, 4);
        if (!(x > -1e6f && x < 1e6f)) {
            ok = false;
            return 0.0f;
        }
        return x;
    }
};

const float kTurn = 32767.0f, kPlace = 8.0f, kAngle = 32767.0f / 3.14159274f;

float wrap(float a)
{
    if (!(a > -1000.0f && a < 1000.0f)) {
        return 0.0f;
    }
    while (a > 3.14159274f) a -= 6.28318548f;
    while (a < -3.14159274f) a += 6.28318548f;
    return a;
}

void writePose(Out& o, const Pose& p)
{
    for (int k = 0; k < 3; k++) o.f(p.pos[k]);
    for (int k = 0; k < 3; k++) o.s16_((int) (wrap(p.ang[k]) * kAngle));
    o.u8_(p.parts);
    o.s16_((int) p.rise);
    bool wide = false;  // (Del Lago's own motions carry him a hundred metres)
    for (int i = 0; i < p.parts; i++) {
        for (int k = 0; p.moved[i] && k < 3; k++) wide |= fabsf(p.t[i][k]) > 4000.0f;
    }
    o.u8_((p.aboard ? 1 : 0) | (wide ? 2 : 0));
    for (int i = 0; i < p.parts; i += 8) {
        int bits = 0;
        for (int k = 0; k < 8 && i + k < p.parts; k++) bits |= p.moved[i + k] ? 1 << k : 0;
        o.u8_(bits);
    }
    for (int i = 0; i < p.parts; i++) {
        const float s = p.q[i][3] < 0.0f ? -kTurn : kTurn;
        for (int k = 0; k < 3; k++) o.s16_((int) lroundf(p.q[i][k] * s));
        for (int k = 0; p.moved[i] && k < 3; k++) {
            if (wide) o.f(p.t[i][k]); else o.s16_((int) lroundf(p.t[i][k] * kPlace));
        }
    }
}

bool readPose(In& in, Pose& p)
{
    for (int k = 0; k < 3; k++) p.pos[k] = in.f();
    for (int k = 0; k < 3; k++) p.ang[k] = (float) in.s16_() / kAngle;
    p.parts = in.u8_();
    p.rise = (float) in.s16_();
    const int kind = in.u8_();
    p.aboard = (kind & 1) != 0;
    if (!in.ok || p.parts < 1 || p.parts > kParts) {
        return false;
    }
    for (int i = 0; i < p.parts; i += 8) {
        const int bits = in.u8_();
        for (int k = 0; k < 8 && i + k < p.parts; k++) p.moved[i + k] = (bits >> k & 1) != 0;
    }
    for (int i = 0; i < p.parts; i++) {
        float w = 1.0f;
        for (int k = 0; k < 3; k++) {
            p.q[i][k] = (float) in.s16_() / kTurn;
            w -= p.q[i][k] * p.q[i][k];
        }
        p.q[i][3] = w > 0.0f ? sqrtf(w) : 0.0f;
        for (int k = 0; k < 3; k++) {
            p.t[i][k] = !p.moved[i] ? 0.0f : kind & 2 ? in.f() : (float) in.s16_() / kPlace;
        }
    }
    return in.ok;
}

void turnOf(const float r[3][3], float q[4])
{
    const float trace = r[0][0] + r[1][1] + r[2][2];
    if (trace > 0.0f) {
        const float s = sqrtf(trace + 1.0f) * 2.0f;
        q[3] = 0.25f * s;
        q[0] = (r[2][1] - r[1][2]) / s;
        q[1] = (r[0][2] - r[2][0]) / s;
        q[2] = (r[1][0] - r[0][1]) / s;
    } else {
        const int i = r[0][0] > r[1][1] ? (r[0][0] > r[2][2] ? 0 : 2) : (r[1][1] > r[2][2] ? 1 : 2);
        const int j = (i + 1) % 3, k = (i + 2) % 3;
        const float a = r[i][i] - r[j][j] - r[k][k] + 1.0f;
        const float s = sqrtf(a > 1e-9f ? a : 1e-9f) * 2.0f;
        q[i] = 0.25f * s;
        q[3] = (r[k][j] - r[j][k]) / s;
        q[j] = (r[j][i] + r[i][j]) / s;
        q[k] = (r[k][i] + r[i][k]) / s;
    }
    const float n = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(n > 1e-6f)) {
        q[0] = q[1] = q[2] = 0.0f;
        q[3] = 1.0f;
        return;
    }
    for (int i = 0; i < 4; i++) q[i] /= n;
}

void matrixOf(const float q[4], Mtx m)
{
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0][0] = 1.0f - 2.0f * (y * y + z * z);
    m[0][1] = 2.0f * (x * y - z * w);
    m[0][2] = 2.0f * (x * z + y * w);
    m[1][0] = 2.0f * (x * y + z * w);
    m[1][1] = 1.0f - 2.0f * (x * x + z * z);
    m[1][2] = 2.0f * (y * z - x * w);
    m[2][0] = 2.0f * (x * z - y * w);
    m[2][1] = 2.0f * (y * z + x * w);
    m[2][2] = 1.0f - 2.0f * (x * x + y * y);
}

// the turn of a matrix without its scale; false: it has none (a part folded away)
bool pureTurn(const f32 m[3][4], float r[3][3])
{
    for (int c = 0; c < 3; c++) {
        const float n = sqrtf(m[0][c] * m[0][c] + m[1][c] * m[1][c] + m[2][c] * m[2][c]);
        if (!(n > 1e-5f && n < 1e5f)) {
            return false;
        }
        for (int k = 0; k < 3; k++) r[k][c] = m[k][c] / n;
    }
    return true;
}

// where a part hangs on its parent at rest (its bind pose: lt_inv_mat holds minus its place in the model)
void restOf(cModel* m, cParts* p, float t[3])
{
    const bool root = p->pParent == (cCoord*) m || p->pParent == 0;
    for (int k = 0; k < 3; k++) {
        t[k] = -p->lt_inv_mat[k][3] + (root ? 0.0f : ((cParts*) p->pParent)->lt_inv_mat[k][3]);
    }
}

// the first part that stands off the ground at rest (the hips) and its height; -1 none
int riseOf(cModel* m, float* high)
{
    int n = 0;
    for (cParts* p = m->pList; p && n < 4; p = p->pList, n++) {
        const float y = -p->lt_inv_mat[1][3];
        if (y > 300.0f && y < 3000.0f) {
            *high = y;
            return n;
        }
    }
    *high = 0.0f;
    return -1;
}

bool poseOf(cModel* m, Pose& out)
{
    out.aboard = false;
    riseOf(m, &out.rise);
    out.pos[0] = m->pos.x, out.pos[1] = m->pos.y, out.pos[2] = m->pos.z;
    out.ang[0] = m->ang.x, out.ang[1] = m->ang.y, out.ang[2] = m->ang.z;
    int n = 0;
    for (cParts* p = m->pList; p && n < kParts; p = p->pList, n++) {
        const cCoord* up = p->pParent ? p->pParent : (cCoord*) m;
        float a[3][3], b[3][3], r[3][3];
        out.q[n][0] = out.q[n][1] = out.q[n][2] = 0.0f;
        out.q[n][3] = 1.0f;
        if (pureTurn(up->mat, a) && pureTurn(p->mat, b)) {
            for (int i = 0; i < 3; i++) {
                for (int k = 0; k < 3; k++) r[i][k] = a[0][i] * b[0][k] + a[1][i] * b[1][k] + a[2][i] * b[2][k];
            }
            turnOf(r, out.q[n]);
        }
        Mtx inv;
        Vec w, l;
        float rest[3];
        restOf(m, p, rest);
        w.x = p->mat[0][3], w.y = p->mat[1][3], w.z = p->mat[2][3];
        out.moved[n] = false;
        if (PSMTXInverse(const_cast<cCoord*>(up)->mat, inv)) {
            PSMTXMultVec(inv, &w, &l);
            const float t[3] = {l.x, l.y, l.z};
            for (int k = 0; k < 3; k++) {
                out.t[n][k] = t[k];
                if (fabsf(t[k] - rest[k]) > 1.5f) out.moved[n] = true;
            }
        }
    }
    out.parts = n;
    return n > 0;
}

// `most`: only so many parts follow (another character's have other meanings behind kCommon); `on`: the boat p.pos is in
void wearPose(cModel* m, const Pose& p, int most = kParts, const cModel* on = 0)
{
    m->ang.x = p.ang[0], m->ang.y = p.ang[1], m->ang.z = p.ang[2];
    if (on) {
        Vec at = {p.pos[0], p.pos[1], p.pos[2]};
        PSMTXMultVec(const_cast<cModel*>(on)->mat, &at, &m->pos);
        m->ang = on->ang;
        m->matCalc();
        PSMTXCopy(const_cast<cModel*>(on)->mat, m->mat);
        TransMatrix(m->mat, &m->pos);
    } else {
        m->pos.x = p.pos[0], m->pos.y = p.pos[1], m->pos.z = p.pos[2];
        m->matCalc();
    }
    float high;
    const int hips = riseOf(m, &high);
    float legs = hips >= 0 && p.rise > 0.0f ? high / p.rise : 1.0f;
    if (!(legs > 0.6f && legs < 1.6f) || fabsf(legs - 1.0f) < 0.005f) legs = 1.0f;
    int n = 0;
    for (cParts* k = m->pList; k; k = k->pList, n++) {
        const bool follows = n < p.parts && n < most;
        if (!follows && most == kParts) {
            break;
        }
        const float still[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        const float scale = n <= hips ? legs : 1.0f;
        float rest[3];
        matrixOf(follows ? p.q[n] : still, k->l_mat);
        restOf(m, k, rest);
        for (int i = 0; i < 3; i++) {
            // (above the hips the other character keeps his own measures)
            k->l_mat[i][3] = follows && p.moved[n] && (most == kParts || n <= hips) ? p.t[n][i] * scale : rest[i];
        }
        ScaleMatrix(k->l_mat, &k->scale);
        k->motParts.flags &= ~0x40000000u;  // (the game's own waist and neck turn: in the pose already)
    }
    m->partsWorldCalc();
    m->Motion.Pos_world = m->pos;
}

// How the other device's words come in: each with the time it was sent at (his clock, ms). The Wi-Fi hands them over in bursts, so a
// figure shown as they come stands still and jumps (DevJunior, 25.12.2026: "nos vemos trabados"). All of them are shown a little
// later instead, as much later as the latest of them come late (gLate), on his clock.
s64 gNow;                 // this frame's time here (ms)
bool gClockKnown;
u16 gStampLast;
s64 gHisLast;             // the last stamp, not wrapped
double gClock;            // this clock less his, at the quickest word
float gLate;              // ms the late ones come after it
u32 gDry, gShownSteps;    // frames without anything newer to show, all (the log)

s64 heardAt(u16 stamp)
{
    gHisLast = gClockKnown ? gHisLast + (s16) (u16) (stamp - gStampLast) : stamp;
    gStampLast = stamp;
    const double d = (double) (gNow - gHisLast);
    if (!gClockKnown || fabs(d - gClock) > 2000.0) {
        gClock = d;
        gLate = 40.0f;
    }
    gClockKnown = true;
    gClock = d < gClock ? d : gClock + 0.02;  // (the two clocks run apart a little)
    const float late = (float) (d - gClock);
    gLate = late > gLate ? late : gLate + (late - gLate) * 0.004f;
    if (gLate > 250.0f) gLate = 250.0f;
    return gHisLast;
}

template <int kKeep>
struct Shown {
    Pose now;
    Pose came[kKeep];     // oldest first, from `first` on
    s64 at[kKeep];
    int first, count;
    float apart;          // ms between two of them
    double play;          // the time of his shown now
    s64 stepped;
    bool any;

    void start() { any = false; first = count = 0; }

    void come(const Pose& p, s64 t)
    {
        if (count) {
            const s64 last = at[(first + count - 1) % kKeep];
            if (t <= last) return;
            const float d = (float) (t - last);
            apart += ((d > 400.0f ? 400.0f : d) - apart) * (d > apart ? 0.5f : 0.05f);
        } else {
            apart = 40.0f;
        }
        if (count == kKeep) {
            first = (first + 1) % kKeep;
            count--;
        }
        const int n = (first + count) % kKeep;
        came[n] = p;
        at[n] = t;
        count++;
        if (!any) {
            now = p;
            play = (double) t - apart;
            stepped = gNow;
            any = true;
        }
    }

    static bool leap(const Pose& a, const Pose& b)
    {
        const float dx = a.pos[0] - b.pos[0], dy = a.pos[1] - b.pos[1], dz = a.pos[2] - b.pos[2];
        return a.parts != b.parts || a.aboard != b.aboard || dx * dx + dy * dy + dz * dz > 3000.0f * 3000.0f;
    }

    void step()
    {
        if (!any || !count) {
            return;
        }
        // on with his time: a little quicker or slower until it is where it should be, never back
        const double passed = (double) (gNow - stepped), want = (double) gNow - gClock - gLate - apart - 4.0;
        stepped = gNow;
        const double off = want - (play + passed);
        if (fabs(off) > 500.0) {
            play = want;
        } else {
            const double most = passed * 0.2;
            play += passed + (off * 0.1 > most ? most : off * 0.1 < -most ? -most : off * 0.1);
        }
        if (play < (double) at[first] && count == kKeep) play = (double) at[first];  // (more behind than is kept)
        while (count > 1 && (double) at[(first + 1) % kKeep] <= play) {
            first = (first + 1) % kKeep;
            count--;
        }
        const Pose& from = came[first];
        gShownSteps++;
        if (count < 2 || play <= (double) at[first]) {
            if (play > (double) at[first] + apart) gDry++;
            now = from;
            return;
        }
        const Pose& to = came[(first + 1) % kKeep];
        if (leap(from, to)) {
            now = from;
            return;
        }
        const float f = (float) ((play - (double) at[first]) / (double) (at[(first + 1) % kKeep] - at[first]));
        now.parts = to.parts;
        now.rise = to.rise;
        now.aboard = to.aboard;
        for (int k = 0; k < 3; k++) {
            now.pos[k] = from.pos[k] + (to.pos[k] - from.pos[k]) * f;
            now.ang[k] = wrap(from.ang[k] + wrap(to.ang[k] - from.ang[k]) * f);
        }
        for (int i = 0; i < to.parts; i++) {
            float dot = 0.0f, n = 0.0f;
            for (int k = 0; k < 4; k++) dot += from.q[i][k] * to.q[i][k];
            const float s = dot < 0.0f ? -f : f;
            for (int k = 0; k < 4; k++) {
                now.q[i][k] = from.q[i][k] * (1.0f - f) + to.q[i][k] * s;
                n += now.q[i][k] * now.q[i][k];
            }
            n = n > 1e-9f ? 1.0f / sqrtf(n) : 1.0f;
            for (int k = 0; k < 4; k++) now.q[i][k] *= n;
            now.moved[i] = to.moved[i];
            for (int k = 0; k < 3; k++) {
                now.t[i][k] = from.moved[i] == to.moved[i] ? from.t[i][k] + (to.t[i][k] - from.t[i][k]) * f : to.t[i][k];
            }
        }
    }
};
typedef Shown<14> ShownOne;   // thirty of them a second
typedef Shown<6> ShownFoe;    // fifteen, or fewer further off
s64 gHisTime;                 // of the message being read

// ---- what is known of the other device ---------------------------------------------------------------------------

enum Msg { kMsgLeon = 1, kMsgFoes = 2, kMsgHit = 3, kMsgDead = 4, kMsgWay = 5, kMsgTake = 6,
           kMsgLook = 7, kMsgBoat = 8, kMsgSpear = 9, kMsgBossDead = 10, kMsgReel = 11, kMsgScene = 12 };

// (more: his room has the two players' extra villagers; tiller: he has the lake boat's; spear: a harpoon in his hand)
enum { kTellPlays = 1, kTellBusy = 2, kTellMore = 4, kTellTiller = 8, kTellSpear = 16 };

// What a figure is made of: the character's file and its models in it
struct LookPart {
    u16 bin, tpl;  // entries of the archive (PL_ARC_PTR)
    u32 flags;     // of cModelInfo::be_flag, kLookFlags
};
const u32 kLookFlags = 0x68;  // drawn, hair and lashes, Krauser's

struct Look {
    char stem[8];  // "pl08"
    unsigned size, print;
    u8 tev;
    u8 n;
    LookPart part[24];
};

struct Other {
    u8 flags;
    u16 room;
    u32 way;        // his count of changes of the room
    u32 roomTime;   // frames he has been in it
    u8 weapon, weaponType, plType;
    u8 grip;        // the hand round it: the entry of the weapon's file, 0 none
    s16 life, lifeMax;
    u32 shots;
    u32 aboard;     // frames he has been on the lake boat
    int silent;     // frames since his last word
    bool any;
    ShownOne body;
    Look look;
};

// A villager of the room's list
struct Foe {
    bool mine;
    u16 turn;        // grows with every change of who plays him
    u16 silent;      // frames since the other device told of him
    u16 nearer;      // frames the other Leon has been nearer
    u16 downed;      // frames without life
    u16 dying;       // frames since he had to die here
    u16 missing;     // the other device tells of one this room does not have
    bool dead;
    bool told;       // his death is told
    bool lived;      // he was here with life
    bool busy;       // the other device's one is down or holds somebody
    bool wearing;    // a pose came
    u8 id;
    bool shown;      // the other device's here until now (a dog begins anew when he becomes ours)
    float at[3];     // where a missing one stands there
};

std::atomic<Re4NetLink*> gCurrent(0);  // as the menu chose last (any thread; also while the game stands still under it)
std::atomic<bool> gBoth(false);  // gShared, for the menu
std::atomic<bool> gHere{false}, gThere{false};  // a game runs here, on the other device (the menu)
std::atomic<int> gHisRoom(0);
// Before the game (DevJunior, 27.12.2026: "que ... tengas el botón de iniciar partida cuando estés listo y los demás también"):
// each says at the title that he is ready, and whether with his latest save (1) or a new game (2); the host starts both, or
// one goes into the running game of the other. The title's menu then does it by itself (title_menu.cpp re4_title_go)
std::atomic<int> gReady(0), gStarts(0);
std::atomic<bool> gHisReady(false), gHisStart(false);
std::atomic<bool> gHooked(false);
bool gResume;      // the game two players had goes on once the title waits (re4_instant_together)
bool gOnlineRun;   // the game that runs is one of two players: its place is noted now and then

// A cutscene both see ends when both want it (DevJunior, 28.12.2026: "se debería votar para saltar las cinemáticas ambos").
// Bits: 1 one that START ends runs, 2 he wants it over
u8 gMyScene, gHisScene;
int gSceneFor;     // frames this one's has run
std::atomic<int> gVotes(0);  // for the app: 1 mine, 2 his

Re4NetLink* gLink;               // gCurrent as this frame uses it
int gLinkIs;                     // what gLink was opened as
unsigned gSession;
Other gOther;
Foe gFoes[kNumbers];
ShownFoe* gFoeBody;               // [kNumbers], the mods' place
u16 gRoom;
u32 gRoomTime;
u32 gWay;
bool gWayTold;
int gMoreIn = -1;                // the room whose villagers were set out for two (re4_net_more)
bool gShared;                    // both play in the same room
u32 gFrame;
u8 gLastFlag[256];               // what each place of the enemies' list had as its hit last frame
u8 gFromNet[256];                // the hit in it came from the other device

struct WayTo {
    bool any;
    u32 way;
    u16 room;
    u8 part;
    Vec pos, ang;
    u32 scenario[8], key[2], em[12][8], work[64];
    u8 chapter;
    bool ashley;    // Ashley's own part of the castle
    int wait;
} gTo;

bool inGame() { return pG && pPL && pG->Rno0 == 3 && !re4_room_gone(); }

bool storyGame() { return !SysFlagChk(pG, SYS_OMAKE_ADA_GAME) && !SysFlagChk(pG, SYS_OMAKE_ETC_GAME); }

// the player plays: no cutscene, sub screen or movie
bool plays()
{
    return inGame() && storyGame() && !StaFlagChk(pG, STA_EVENT) && !StaFlagChk(pG, STA_SUB_SCRN) &&
           !StaFlagChk(pG, STA_MOVIE_ON);
}

float flat2(const Vec& a, const float* b)
{
    const float x = a.x - b[0], y = a.y - b[1], z = a.z - b[2];
    return x * x + y * y + z * z;
}

bool foeId(int id) { return (id >= 0x10 && id <= 0x20) || id == 0x22; }

bool isFoe(const cEm* em) { return foeId(em->id) && em->emset_no != 0xFF; }

int placeOf(const cEm* em)
{
    const ptrdiff_t at = (const u8*) em - (const u8*) EmMgr.fastAt(0);
    const ptrdiff_t each = (const u8*) EmMgr.fastAt(1) - (const u8*) EmMgr.fastAt(0);
    return EmMgr.getArrayNum() < 2 || at < 0 || each <= 0 || at / each > 255 ? -1 : (int) (at / each);
}

cEm* foeOf(int no)
{
    const u32 count = EmMgr.getArrayNum();
    for (u32 i = 0; i < count; i++) {
        cEm* m = EmMgr.fastAt(i);
        if (m && m->isAlive() && m->emset_no == no && isFoe(m)) {
            return m;
        }
    }
    return 0;
}

void rememberDead(int no)
{
    if (pG->em_list_no >= 0 && pG->em_list_no < 12) {
        pG->Em_flg[pG->em_list_no][no >> 5] |= 0x80000000u >> (no & 31);
    }
}

bool deadOf(int no)
{
    return pG->em_list_no >= 0 && pG->em_list_no < 12 &&
           (pG->Em_flg[pG->em_list_no][no >> 5] & 0x80000000u >> (no & 31)) != 0;
}

// ---- the other Leon's body and weapon ----------------------------------------------------------------------------

struct Body {
    cObj* obj;
    void* model;
    int failed;     // frames until it is tried again
};

Body gGun, gHeld;    // his weapon; his harpoon

// A figure made of a character's file: the other Leon, and the look of this player in Ashley's part
struct Figure {
    const char* who;
    Body body;
    Look have;        // what `place` and `body` are made of
    void* place;      // the file (the mods' place)
    unsigned size, print;  // that file
    int exact;        // it is the file asked for, not this device's own of that character
    cModelInfo* hand; // his right hand's model, and what it is made of
    void* handData;
    int wait;         // frames the old body is out of sight before it goes
};
Figure gLeon = {"the other player", Body(), Look(), 0, 0, 0, 0, 0, 0, 0};
Figure gDouble = {"this player in Ashley's part", Body(), Look(), 0, 0, 0, 0, 0, 0, 0};
std::atomic<int> gDoubleWant(0);  // the app's choice: 0 Ashley, else a pl_type (2..5) or 1 Leon
bool gHidden;                     // Ashley is taken out of the picture (the double stands there)
cEm* gBoat;                       // the lake boat of this room, and when it last moved
u32 gBoatAt;

int gGunNo = -1, gGunType = -1;
int gGunWait;       // frames a body taken out of sight still waits before its file's place is used again
u32 gGunAt;
u32 gShotsSeen;

bool stands(const Body& b)
{
    return b.obj && b.obj->isAlive() && b.obj->id == cObjMgr::ID_EVENT && b.obj->pModelInfo &&
           (void*) b.obj->pModelInfo->model_addr == b.model;
}

void forget(Body& b)  // the room's objects go with it
{
    b.obj = 0;
    b.model = 0;
    b.failed = 0;
}

void* entryOf(const PlArc* arc, int no);

void lightAs(cObj* o, int tev)
{
    // lit and drawn as the player's own figure (pl_leon.cpp, event.cpp ExePacket_SetOm)
    const cBoundingBox& b = o->pModelInfo->bound;
    Vec size = b.size, ofs;
    PSVECSubtract(&b.offset, &o->pList->pos, &ofs);
    o->LightInfo.init2(2, 1, &ofs, &size, 1);
    o->be_flag |= 0x10 | 0x05000000 | 0x02000000;
    o->pFsdTbl = pl_fs_tbl;
    o->TevScaleGroup = (u8) tev;
    o->atari.off();
    o->setNoClip(1);
    o->setNoSuspend(1);
    o->setTrans(0);
}

// from the character's file
void makeFrom(Figure& f)
{
    const PlArc* arc = (const PlArc*) f.place;
    cObj* o = 0;
    int models = 0, missing = 0;
    f.hand = 0;
    for (int i = 0; i < f.have.n && i < 24; i++) {
        const LookPart& p = f.have.part[i];
        void* bin = entryOf(arc, p.bin);
        void* tpl = entryOf(arc, p.tpl);
        if (!bin || !tpl) {
            missing++;
            continue;
        }
        if (!o) {
            Vec zero = {0.0f, 0.0f, 0.0f};
            o = SetObj18(bin, tpl, &zero, &zero, OBJ18_TYPE_PLXX);
            if (!o || !o->pModelInfo) {
                break;
            }
            o->pModelInfo->be_flag = (o->pModelInfo->be_flag & ~kLookFlags) | p.flags;
        } else {
            cModelInfo* c = ModInfoMgr.create(bin, tpl);
            if (!c) {
                missing++;
                continue;
            }
            o->addModel(c);
            c->be_flag = (c->be_flag & ~kLookFlags) | p.flags;
            if (p.bin == 0x12 && p.tpl == 0x11) {
                f.hand = c;
                f.handData = bin;
            }
        }
        models++;
    }
    if (!o || !o->pModelInfo || !o->pList) {
        re4_log("look: no body for %s from %s in r%03x", f.who, f.have.stem, (unsigned) G_ROOM_ID);
        f.body.failed = 300;
        return;
    }
    lightAs(o, f.have.tev);
    f.body.obj = o;
    f.body.model = (void*) o->pModelInfo->model_addr;
    re4_log("look: %s in r%03x: %s, %d models, %d parts%s%s", f.who, (unsigned) G_ROOM_ID, f.have.stem, models,
            (int) o->nParts, missing ? " (some missing)" : "", f.exact ? "" : ", this device's own file");
}

// with the models this device's player wears: the other one's file is not to be had
void makeLeon()
{
    cModelInfo* first = pPL->pModelInfo;
    if (!first || !first->model_addr || !first->tpl_addr) {
        return;
    }
    Vec zero = {0.0f, 0.0f, 0.0f};
    cObj* o = SetObj18(first->model_addr, first->tpl_addr, &zero, &zero, OBJ18_TYPE_PLXX);
    if (!o || !o->pModelInfo) {
        re4_log("net: no room for the other Leon's body in r%03x", (unsigned) G_ROOM_ID);
        gLeon.body.failed = 300;
        return;
    }
    int models = 1, missing = 0;
    o->pModelInfo->be_flag = first->be_flag;
    memcpy(o->pModelInfo->mat, first->mat, sizeof first->mat);
    for (cModelInfo* i = first->pList; i && models < 24; i = i->pList) {
        if (!i->model_addr || !i->tpl_addr) {
            continue;
        }
        cModelInfo* c = ModInfoMgr.create(i->model_addr, i->tpl_addr);
        if (!c) {
            missing++;
            continue;
        }
        o->addModel(c);
        c->be_flag = i->be_flag;
        memcpy(c->mat, i->mat, sizeof i->mat);
        models++;
    }
    lightAs(o, pPL->TevScaleGroup);
    gLeon.body.obj = o;
    gLeon.body.model = (void*) o->pModelInfo->model_addr;
    re4_log("net: the other Leon's body in r%03x: %d models, %d parts%s", (unsigned) G_ROOM_ID, models, (int) o->nParts,
            missing ? " (some had no room)" : "");
}

struct GunFile {
    u8 no;
    s8 type;  // -1: any
    const char* file;
    u8 bin, tpl;
};

// as each weapon's own code takes them (runtime/ashley_gun.cpp, runtime/wardrobe.cpp)
const GunFile kGuns[] = {
    {0x01, 1, "em/wep01.drs", 7, 5},  {0x01, -1, "em/wep01.drs", 6, 5}, {0x02, 1, "em/wep02.drs", 7, 5},
    {0x02, -1, "em/wep02.drs", 6, 5}, {0x03, 2, "em/wep18.drs", 7, 5},  {0x03, -1, "em/wep03.drs", 6, 5},
    {0x04, 1, "em/wep04.drs", 7, 5},  {0x04, -1, "em/wep04.drs", 6, 5}, {0x05, -1, "em/wep05.drs", 6, 5},
    {0x06, 1, "em/wep06.drs", 7, 5},  {0x06, -1, "em/wep06.drs", 6, 5}, {0x07, -1, "em/wep07.drs", 5, 6},
    {0x08, -1, "em/wep08.drs", 5, 6}, {0x09, 1, "em/wep21.drs", 10, 9}, {0x09, 2, "em/wep24.drs", 10, 9},
    {0x09, -1, "em/wep09.drs", 10, 9}, {0x0A, 1, "em/wep31.drs", 10, 9}, {0x0A, 2, "em/wep32.drs", 10, 9},
    {0x0A, -1, "em/wep10.drs", 10, 9}, {0x0B, 0, "em/wep11.drs", 6, 5}, {0x0B, 1, "em/wep11.drs", 7, 5},
    {0x0B, 2, "em/wep20.drs", 8, 5},  {0x0B, 3, "em/wep20.drs", 9, 5},  {0x0C, -1, "em/wep12.drs", 6, 5},
    {0x0E, 1, "em/wep25.drs", 8, 7},  {0x0E, -1, "em/wep14.drs", 8, 7}, {0x0F, -1, "em/wep15.drs", 6, 5},
    {0x11, -1, "em/wep17.drs", 6, 5},
};

const GunFile* gunOf(int no, int type)
{
    for (u32 i = 0; i < sizeof kGuns / sizeof kGuns[0]; i++) {
        if (kGuns[i].no == no && (kGuns[i].type < 0 || kGuns[i].type == type)) {
            return &kGuns[i];
        }
    }
    return 0;
}

u32 be32At(const u8* p) { return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3]; }

bool readGun(const char* file)
{
    if (!gGunAt) {
        gGunAt = (u32) (unsigned long) re4_mod_place_alloc(kWepMax, "the other player's weapon");
    }
    DVDFileInfo fi;
    if (!gGunAt || !DVDOpen((char*) file, &fi)) {
        return false;
    }
    u8* const base = (u8*) (unsigned long) gGunAt;
    u32 ofs = 0, size = 0;
    if (DVDReadPrio(&fi, base, 0x400, 0, 2) == 0x400) {
        for (u32 at = 0x20; at + 0x20 <= 0x400; at += 0x20) {
            const u32 kind = be32At(base + at);
            if (kind == 0xFFFFFFFFu) {
                break;
            }
            if (kind == TRANS_MRAM) {
                size = be32At(base + at + 4);
                ofs = be32At(base + at + 0xC);
                break;
            }
        }
    }
    const u32 len = (size + 0x1F) & ~0x1Fu;
    const bool ok = size >= 0x20 && len <= kWepMax && DVDReadPrio(&fi, base, (s32) len, (s32) ofs, 2) == (s32) len;
    DVDClose(&fi);
    if (!ok) {
        return false;
    }
    DvdHeader h;
    memset(&h, 0, sizeof h);
    h.type = TRANS_MRAM;
    h.size = size;
    h.dest = gGunAt;
    re4_formats_part_loaded(file, 0, 0, &h, gGunAt);
    return true;
}

void* entryOf(const PlArc* arc, int no)
{
    const u32 count = arc->ofs[0];
    if (no < 4 || (u32) (no - 4) >= count || count > 0x400 || arc->ofs[no] == 0) {
        return 0;
    }
    // (an empty part of the disc's archives points where the next one starts)
    return (u32) (no - 3) < count && arc->ofs[no] == arc->ofs[no + 1] ? 0 : PL_ARC_PTR(arc, no);
}

// his weapon as he holds it now; a body is out of sight some frames before it is destroyed (runtime/wardrobe.cpp: a
// drawing list may still hold it)
void makeGun(int no, int type)
{
    if (gGunNo != no || gGunType != type) {
        if (stands(gGun)) {
            gGun.obj->setTrans(0);
            if (gGunWait == 0) {
                gGunWait = 4;
            } else if (--gGunWait == 0) {
                ObjMgr.destroy(gGun.obj);
                forget(gGun);
            }
            return;
        }
        gGunWait = 0;
        gGunNo = no;
        gGunType = type;
        forget(gGun);
        const GunFile* g = gunOf(no, type);
        if (g && !readGun(g->file)) {
            re4_log("net: %s not readable: the other Leon's hand stays empty", g->file);
            gGun.failed = 1;
        }
    }
    const GunFile* g = gunOf(no, type);
    if (!g || stands(gGun) || gGun.failed) {
        return;
    }
    const PlArc* arc = (const PlArc*) (unsigned long) gGunAt;
    void* bin = entryOf(arc, g->bin);
    void* tpl = entryOf(arc, g->tpl);
    Vec zero = {0.0f, 0.0f, 0.0f};
    cObj* o = bin && tpl ? SetObj18(bin, tpl, &zero, &zero, OBJ18_TYPE_WEPXX) : 0;
    if (!o || !o->pModelInfo) {
        re4_log("net: weapon 0x%x type %d of the other Leon could not be made", no, type);
        gGun.failed = 1;
        return;
    }
    o->atari.off();
    o->setNoClip(1);
    o->setNoSuspend(1);
    o->setTrans(0);
    gGun.obj = o;
    gGun.model = (void*) o->pModelInfo->model_addr;
}

bool same(const Look& a, const Look& b)
{
    if (strncmp(a.stem, b.stem, sizeof a.stem) != 0 || a.size != b.size || a.print != b.print || a.n != b.n || a.tev != b.tev) {
        return false;
    }
    for (int i = 0; i < a.n; i++) {
        if (a.part[i].bin != b.part[i].bin || a.part[i].tpl != b.part[i].tpl || a.part[i].flags != b.part[i].flags) {
            return false;
        }
    }
    return true;
}

// a body is out of sight some frames before it goes (a drawing list may still hold it); true: gone
bool takeAway(Body& b, int& wait)
{
    if (!stands(b)) {
        forget(b);
        wait = 0;
        return true;
    }
    b.obj->setTrans(0);
    if (wait == 0) {
        wait = 4;
    } else if (--wait == 0) {
        ObjMgr.destroy(b.obj);
        forget(b);
        return true;
    }
    return false;
}

// the figure as `l` has it; true: it stands
bool dress(Figure& f, const Look& l)
{
    if (!same(f.have, l)) {
        if (!takeAway(f.body, f.wait)) {
            return false;
        }
        const bool file = strncmp(f.have.stem, l.stem, sizeof l.stem) != 0 || f.have.size != l.size || f.have.print != l.print;
        f.have = l;
        if (file) {
            re4_mod_em_release(f.place);
            f.place = l.n ? re4_look_read(l.stem, l.size, l.print, &f.exact) : 0;
            if (f.place) re4_look_last(&f.size, &f.print);
        }
    }
    if (stands(f.body)) {
        return true;
    }
    if (f.body.failed > 0) {
        f.body.failed--;
        return false;
    }
    if (gRoomTime < 30 && gLink) {
        return false;
    }
    forget(f.body);
    if (f.place) {
        makeFrom(f);
    } else if (&f == &gLeon) {
        makeLeon();
    } else {
        f.body.failed = 300;
    }
    return stands(f.body);
}

// Leon's right hand closes round the weapon as his own does (the weapon's file has that hand)
void gripIt(Figure& f)
{
    if (!f.place || !f.hand || !stands(f.body)) {
        return;
    }
    const PlArc* own = (const PlArc*) f.place;
    void* want = 0;
    if (gOther.grip && gGunAt && stands(gGun) && gGunNo == gOther.weapon && gGunType == gOther.weaponType) {
        want = entryOf((const PlArc*) (unsigned long) gGunAt, gOther.grip);
    }
    if (!want) want = entryOf(own, 0x12);
    void* tpl = entryOf(own, 0x11);
    if (!want || !tpl || want == f.handData) {
        return;
    }
    cModelInfo* c = ModInfoMgr.create(want, tpl);
    if (!c) {
        return;
    }
    const u32 flags = f.hand->be_flag & kLookFlags;
    f.body.obj->deleteModelInfo(f.hand);
    f.body.obj->addModel(c);
    c->be_flag = (c->be_flag & ~kLookFlags) | flags;
    f.hand = c;
    f.handData = want;
}

// ---- the harpoon ---------------------------------------------------------------------------------------------------

const float kSpearHand[3] = {-70.0f, -30.0f, -500.0f};  // pl0f.cpp plboatSetSpear
struct Flying {
    Body body;
    Vec pos, speed;
    int left, wait;
} gFlying[3];

bool boatHere() { return gBoat && gBoat->isAlive() && gBoat->id == 0xF && gFrame - gBoatAt < 3; }

cObj* makeSpear(Body& b)
{
    if (stands(b)) {
        return b.obj;
    }
    if (!boatHere() || !gBoat->subArc) {
        return 0;
    }
    Vec zero = {0.0f, 0.0f, 0.0f};
    cObj* o = SetObj18(PL_ARC_PTR(gBoat->subArc, 7), PL_ARC_PTR(gBoat->subArc, 6), &zero, &zero, OBJ18_TYPE_WEPXX);
    if (!o || !o->pModelInfo) {
        return 0;
    }
    o->atari.off();
    o->setNoClip(1);
    o->setNoSuspend(1);
    o->setTrans(0);
    b.obj = o;
    b.model = (void*) o->pModelInfo->model_addr;
    return o;
}

void showSpears(cObj* man)
{
    cParts* hand = man && gOther.flags & kTellSpear && man->nParts > 10 ? man->getPartsPtr(10) : 0;
    cObj* o = hand ? makeSpear(gHeld) : 0;
    if (o) {
        Mtx turn;
        PSMTXRotRad(turn, 'y', 3.14159274f);
        Vec at = {kSpearHand[0], kSpearHand[1], kSpearHand[2]};
        TransMatrix(turn, &at);
        PSMTXConcat(hand->mat, turn, o->mat);
        o->pos.x = o->mat[0][3], o->pos.y = o->mat[1][3], o->pos.z = o->mat[2][3];
        o->partsMatCalc();
        o->partsWorldCalc();
        o->setTrans(1);
    } else if (stands(gHeld)) {
        gHeld.obj->setTrans(0);
    }
    for (int i = 0; i < 3; i++) {
        Flying& f = gFlying[i];
        if (f.left <= 0) {
            if (f.body.obj) takeAway(f.body, f.wait);
            continue;
        }
        f.left--;
        cObj* s = makeSpear(f.body);
        if (!s) {
            continue;
        }
        f.speed.y -= 15.0f;  // obj1b.cpp obj1b_R1_Throw
        PSVECAdd(&f.pos, &f.speed, &f.pos);
        s->pos = f.pos;
        s->ang.x = -atan2f(f.speed.y, sqrtf(f.speed.x * f.speed.x + f.speed.z * f.speed.z));
        s->ang.y = atan2f(f.speed.x, f.speed.z);
        s->ang.z = 0.0f;
        s->matCalc();
        s->partsMatCalc();
        s->partsWorldCalc();
        s->setTrans(1);
        if (f.pos.y < gBoat->pos.y - 3000.0f) f.left = 0;
    }
}

void showOther()
{
    const bool aboard = gOther.body.now.aboard;
    const bool show = plays() && gOther.any && gOther.body.any && gOther.room == G_ROOM_ID &&
                      (gOther.silent < 90 || (aboard && gOther.silent < 100000 && gSession)) && (!aboard || boatHere());
    if (!show) {
        if (inGame()) {
            if (stands(gLeon.body)) gLeon.body.obj->setTrans(0);
            if (stands(gGun)) gGun.obj->setTrans(0);
            showSpears(0);
        }
        return;
    }
    gOther.body.step();
    static unsigned packs;
    if (packs != re4_net_mods_arrived()) {  // his pack may have come in: his own file looked for again
        packs = re4_net_mods_arrived();
        if (!gLeon.exact && gLeon.have.n) gLeon.have.print ^= 1;
    }
    if (!dress(gLeon, gOther.look)) {
        showSpears(0);
        return;
    }
    cObj* o = gLeon.body.obj;
    const bool his = gLeon.place ? gLeon.exact != 0 : gOther.plType == pG->pl_type;
    wearPose(o, gOther.body.now, his ? kParts : kCommon, aboard ? gBoat : 0);
    o->setTrans(1);
    makeGun(gOther.weapon, gOther.weaponType);
    gripIt(gLeon);
    if (stands(gGun) && gGunNo == gOther.weapon && gGunType == gOther.weaponType) {
        cParts* hand = o->nParts > 10 ? o->getPartsPtr(10) : 0;  // Leon's right hand (objWep.cpp parentSet)
        if (hand) {
            cObj* g = gGun.obj;
            g->pos = hand->world;
            PSMTXCopy(hand->mat, g->mat);
            g->partsMatCalc();
            g->partsWorldCalc();
            g->setTrans(1);
        }
    }
    showSpears(o);
    if (gOther.shots != gShotsSeen) {
        const u32 more = gOther.shots - gShotsSeen;
        gShotsSeen = gOther.shots;
        if (more < 8 && flat2(pPL->pos, &o->pos.x) < 25000.0f * 25000.0f) {
            re4_partner_shot_sound(gOther.weapon);
        }
    }
}

// ---- Ashley's part with another look ("la sección de Ashley ambos puedan ser otro personaje") ---------------------------

struct Kind {
    const char* stem;
    u8 tev, n;
    LookPart part[8];
};

// as each character's own setModel puts them together (pl_leon.cpp, pl02.cpp, pl06.cpp, pl_klauser.cpp, pl_wesker.cpp), with
// open hands; flags: those it sets (0x40 hair and lashes, 0x20) beside the ones every model has; pl06's {8, 5}: a skin's second
// body model (patch 1040), empty on the disc
const Kind kKinds[6] = {
    {"", 0, 0, {}},
    {"pl08", 0, 8, {{4, 5, 0}, {0xA, 5, 0}, {8, 7, 0}, {6, 7, 0}, {9, 7, 0x40}, {0x10, 5, 0}, {0x12, 0x11, 0}, {0x14, 0x11, 0}}},
    {"pl0b", 1, 6, {{4, 5, 0}, {6, 7, 0}, {8, 7, 0}, {9, 0xA, 0x40}, {0x11, 5, 0}, {0x12, 5, 0}}},
    {"pl06", 1, 5, {{4, 5, 0}, {6, 7, 0}, {8, 5, 0}, {0x12, 0x11, 0}, {0x15, 0x11, 0}}},
    {"pl0a", 1, 7, {{4, 5, 0}, {6, 7, 0}, {8, 9, 0x20}, {0xE, 9, 0}, {0xF, 0x10, 0}, {0x12, 0x11, 0}, {0x14, 0x11, 0}}},
    {"pl0d", 1, 6, {{4, 5, 0}, {0xA, 5, 0}, {8, 7, 0}, {6, 7, 0}, {0x12, 0x11, 0}, {0x14, 0x11, 0}}},
};

bool lookOfDouble(int kind, Look& l)
{
    memset(&l, 0, sizeof l);
    if (kind < 1 || kind > 5 || !pPL->pModelInfo) {
        return false;
    }
    const Kind& k = kKinds[kind];
    const char* stem = k.stem;
    int n = k.n;
    if (kind == 1) {  // Leon as he is dressed in the story now (pl_sub.cpp PlSetCostume)
        static const char* const kOutfit[4] = {"pl00", "pl08", "pl09", "pl10"};
        const int c = re4_leon_outfit(pG->game_costume == 1 ? 3 : ItemMgr.num(0xFE, 0) ? 2 : ScfFlagChk(pG, SCF_R106_EVENT) ? 1 : 0);
        stem = kOutfit[c & 3];
    } else if (kind == 2 && pG->game_costume == 1) {
        stem = "pl0c";
    }
    snprintf(l.stem, sizeof l.stem, "%s", stem);
    l.tev = k.tev;
    for (int i = 0; i < n; i++) {
        if (kind == 1 && k.part[i].bin == 0x10 && strcmp(stem, "pl00") == 0) {
            continue;  // (only the other outfits have it)
        }
        l.part[l.n] = k.part[i];
        l.part[l.n++].flags |= 8;
    }
    return true;
}

bool doubled() { return gHidden && stands(gDouble.body); }

void showDouble()
{
    const int kind = gDoubleWant.load(std::memory_order_relaxed);
    if (!inGame()) {
        return;
    }
    Look l;
    const bool want = kind && pG->pl_type == 1 && pPL->pList && lookOfDouble(kind, l);
    if (!want || !(pPL->be_flag & 2)) {
        if (stands(gDouble.body)) gDouble.body.obj->setTrans(0);
        if (!want && gDouble.place && pG->pl_type != 1) {  // her part is over: the room back
            if (takeAway(gDouble.body, gDouble.wait)) {
                re4_mod_em_release(gDouble.place);
                gDouble.place = 0;
                gDouble.have = Look();
            }
        }
        return;
    }
    static Pose p;
    if (!dress(gDouble, l) || !poseOf(pPL, p)) {
        return;  // (Ashley herself until he stands)
    }
    wearPose(gDouble.body.obj, p, kCommon);
    gDouble.body.obj->setTrans(1);
    // her pistol into the hand that is seen, as it lies in hers
    int part = -1;
    cObj* gun = re4_ashley_pistol(&part);
    if (gun && part >= 0 && part < (int) gDouble.body.obj->nParts && part < (int) pPL->nParts) {
        Mtx inv, in;
        if (PSMTXInverse(pPL->getPartsPtr(part)->mat, inv)) {
            PSMTXConcat(inv, gun->mat, in);
            PSMTXConcat(gDouble.body.obj->getPartsPtr(part)->mat, in, gun->mat);
            gun->partsMatCalc();
            gun->partsWorldCalc();
        }
    }
    pPL->be_flag &= ~2u;
    gHidden = true;
}

// ---- telling -----------------------------------------------------------------------------------------------------

Pose gPose;  // (large: not on the game's stack)
u8 gOut[kNetMaxData];
bool gTiller;        // the lake boat's tiller is this player's (steer)
bool gThrew;         // in this room he sat at the bow
u32 gAboard;         // frames he has been on that boat
Look gTold;          // the look told last
bool gTellLook;      // it is to be told again

// the models this player is made of now
bool lookOfPlayer(Look& l)
{
    memset(&l, 0, sizeof l);
    if (!pG->pPlayer || !re4_look_own(l.stem, &l.size, &l.print)) {
        return false;
    }
    const PlArc* arc = pG->pPlayer;
    l.tev = pPL->TevScaleGroup;
    const int last = arc->ofs[0] < 0xFC ? (int) arc->ofs[0] + 3 : 0xFF;
    for (cModelInfo* i = pPL->pModelInfo; i && l.n < 24; i = i->pList) {
        if (!i->model_addr || i->mat[0][0] == 0.0f) {  // (the knife in its place, folded away)
            continue;
        }
        LookPart p = {0, 0, i->be_flag & kLookFlags};
        for (int k = 4; k <= last; k++) {
            if (!arc->ofs[k]) continue;
            const void* at = PL_ARC_PTR(arc, k);
            if (at == (const void*) i->model_addr) p.bin = (u16) k;
            if (at == (const void*) i->tpl_addr) p.tpl = (u16) k;
        }
        // the hands change with the weapon and each reload: the open ones here (the grip goes with the weapon, gripOf)
        const int type = pG->pl_type < 6 ? pG->pl_type : 0;
        if (p.tpl && pPL->Body && i == pPL->Body->m_pHandR) {
            static const u8 kRight[6] = {0x12, 0x11, 0x11, 0x12, 0x12, 0x12};
            p.bin = kRight[type];
        } else if (p.tpl && pPL->Body && i == pPL->Body->m_pHandL) {
            static const u8 kLeft[6] = {0x15, 0x14, 0x12, 0x15, 0x14, 0x14};
            p.bin = kLeft[type];
        }
        if (p.bin && p.tpl) {
            l.part[l.n++] = p;
        }
    }
    return l.n > 0;
}

void tellLook()
{
    static u32 last;
    if (!inGame() || !pPL->pList || (!gTellLook && gFrame - last < 60)) {
        return;
    }
    last = gFrame;
    Look l;
    if (doubled()) {
        l = gDouble.have;
        l.size = gDouble.size, l.print = gDouble.print;
    } else if (!lookOfPlayer(l)) {
        return;
    }
    if (!gTellLook && same(l, gTold)) {
        return;
    }
    u8 b[256];
    Out o(b, sizeof b);
    o.u8_(kMsgLook);
    o.raw(l.stem, 4);
    o.u32_(l.size);
    o.u32_(l.print);
    o.u8_(l.tev);
    o.u8_(l.n);
    for (int i = 0; i < l.n; i++) {
        o.u16_(l.part[i].bin), o.u16_(l.part[i].tpl), o.u32_(l.part[i].flags);
    }
    if (o.ok && re4_net_send_sure(gLink, b, o.n)) {
        gTold = l;
        gTellLook = false;
        re4_log("net: told this player's look: %s, %d models", l.stem, l.n);
    }
}

bool riding()  // on the lake boat (not the ferries of r10d and r10e, which steer themselves, nor the jet ski)
{
    return inGame() && pPL->m_pBoat && (cEm*) pPL->m_pBoat == gBoat && boatHere() && pPL->r_no_0 == 0 && pPL->r_no_1 == 0xF &&
           gBoat->type == 0;
}

bool sitting()  // ... in it, not swimming, boarding or getting off
{
    const int r = pPL->r_no_2;
    return riding() && ((r >= 2 && r <= 4) || r == 7 || (r >= 0xA && r <= 0xC));
}

int gripOf()
{
    if (!inGame() || pG->pl_type != 0 || !pPL->Body || !pG->pWep || pPL->Body->pRightData != pPL->Body->pWepHand) {
        return 0;
    }
    const PlArc* arc = (const PlArc*) pG->pWep;
    for (int k = 4; k < 0x20 && k < (int) arc->ofs[0] + 4; k++) {
        if (arc->ofs[k] && (const void*) PL_ARC_PTR(arc, k) == (const void*) pPL->Body->pWepHand) return k;
    }
    return 0;
}

void tellLeon()
{
    Out o(gOut, sizeof gOut);
    const bool body = inGame() && pPL->pList && poseOf(doubled() ? (cModel*) gDouble.body.obj : (cModel*) pPL, gPose);
    const bool boat = body && sitting();
    if (boat) {
        Mtx inv;
        Vec at;
        if (PSMTXInverse(gBoat->mat, inv)) {
            PSMTXMultVec(inv, &pPL->pos, &at);
            gPose.pos[0] = at.x, gPose.pos[1] = at.y, gPose.pos[2] = at.z;
            gPose.aboard = true;
        }
    }
    o.u8_(kMsgLeon);
    o.u16_((unsigned) gNow & 0xFFFFu);
    o.u8_((plays() ? kTellPlays : 0) | (inGame() && StaFlagChk(pG, STA_PL_CATCHED) ? kTellBusy : 0) |
          (inGame() && gMoreIn == G_ROOM_ID ? kTellMore : 0) | (gTiller ? kTellTiller : 0) |
          (boat && pPL->m_pSpear ? kTellSpear : 0));
    o.u16_(inGame() ? G_ROOM_ID : 0);
    o.u32_(gWay);
    o.u32_(gRoomTime);
    o.u8_(pG && !riding() ? pG->weapon_no : 0);
    o.u8_(pG ? pG->weapon_type : 0);
    o.u8_(pG ? pG->pl_type : 0);
    o.s16_(pG ? pG->pl_life : 0);
    o.s16_(pG ? pG->pl_life_max : 0);
    o.u32_(pG ? pG->c_shot_cnt : 0);
    o.u32_(gAboard);
    o.u8_(gripOf());
    o.u8_(body ? 1 : 0);
    if (body) {
        writePose(o, gPose);
    }
    if (o.ok) {
        re4_net_send(gLink, gOut, o.n);
    }
}

bool holds(cEm* em)  // down, hurt or at a throat: not to be handed over now
{
    // (a dog from his jump on: it ends where it began)
    return em->r_no_0 != 1 || em->dmg.isDamage() || (em->id == 0x22 && em->r_no_1 >= 0xD) ||
           (StaFlagChk(pG, STA_PL_CATCHED) && em->l_pl < 1500.0f * 1500.0f);
}

bool parasite(cEm* em) { return em->id == 0x22 ? (EM22_WK(em)->flags & 0x10) != 0 : EM10_WK(em)->pCore || EM10_WK(em)->pParasite; }

void tellFoes()
{
    Out o(gOut, 1300);
    o.u8_(kMsgFoes);
    o.u16_((unsigned) gNow & 0xFFFFu);
    o.u16_(G_ROOM_ID);
    const u32 count = EmMgr.getArrayNum();
    for (u32 i = 0; i < count; i++) {
        cEm* em = EmMgr.fastAt(i);
        if (!em || !em->isAlive() || !isFoe(em)) {
            continue;
        }
        const int no = em->emset_no;
        Foe& f = gFoes[no];
        if (!f.mine || f.dead || em->hp <= 0) {
            continue;
        }
        const float far2 = flat2(em->pos, gOther.body.now.pos);
        const u32 every = far2 < 12000.0f * 12000.0f ? 2 : far2 < 30000.0f * 30000.0f ? 4 : 10;
        if ((gFrame / (re4_net_far(gLink) ? 2 : 1) + (u32) no) % every != 0 || !poseOf(em, gPose)) {
            continue;
        }
        const int before = o.n;
        o.u8_(no);
        o.u8_(em->id);
        o.u16_(f.turn);
        o.s16_(em->hp);
        o.s16_(em->hp_max);
        o.u8_((holds(em) || parasite(em) ? 1 : 0) | (em->be_flag & 2 ? 2 : 0));
        writePose(o, gPose);
        if (!o.ok) {  // full: off with it, this one first in the next
            if (before > 5) {
                re4_net_send(gLink, gOut, before);
                o = Out(gOut, sizeof gOut);
                o.u8_(kMsgFoes);
                o.u16_((unsigned) gNow & 0xFFFFu);
                o.u16_(G_ROOM_ID);
                o.max = 1300;
                i--;
                continue;
            }
            return;
        }
    }
    if (o.n > 5) {
        re4_net_send(gLink, gOut, o.n);
    }
}

void tellNumber(int msg, int no, unsigned turn)
{
    u8 b[8];
    Out o(b, sizeof b);
    o.u8_(msg);
    o.u16_(G_ROOM_ID);
    o.u8_(no);
    o.u16_(turn);
    re4_net_send_sure(gLink, b, o.n);
}

void tellHit(cEm* em)
{
    u8 b[64];
    Out o(b, sizeof b);
    int part = 0;
    const YARARE_INFO* hit = em->dmg.m_pDamageYarare;
    bool found = false;
    for (const YARARE_INFO* y = &em->hitInfo; y && part < 64; y = y->pList, part++) {
        if (y == hit) {
            found = true;
            break;
        }
    }
    o.u8_(kMsgHit);
    o.u16_(G_ROOM_ID);
    o.u8_(em->id);
    o.u8_(em->emset_no);
    o.f(em->pos.x), o.f(em->pos.y), o.f(em->pos.z);
    o.u8_(em->dmg.m_Flag);
    o.u8_(em->dmg.m_Timer);
    o.u8_(em->dmg.m_Wep);
    o.f(em->dmg.m_PosFrom.x), o.f(em->dmg.m_PosFrom.y), o.f(em->dmg.m_PosFrom.z);
    o.u32_((unsigned) (em->dmg.m_Dist > 0.0f && em->dmg.m_Dist < 4e9f ? em->dmg.m_Dist : 0.0f));
    o.u8_(found ? part : 0);
    if (found) {
        o.f(hit->cross.x), o.f(hit->cross.y), o.f(hit->cross.z);
    }
    if (o.ok) {
        re4_net_send_sure(gLink, b, o.n);
    }
}

void tellWay()
{
    static u8 b[kNetMaxSure];
    Out o(b, sizeof b);
    o.u8_(kMsgWay);
    o.u32_(gWay);
    o.u16_(G_ROOM_ID);
    o.u8_(pG->Part);
    o.f(pPL->pos.x), o.f(pPL->pos.y), o.f(pPL->pos.z);
    o.f(wrap(pPL->ang.y));
    o.u8_(pG->chapter);
    o.u8_(pG->pl_type == 1 ? 1 : 0);
    for (int i = 0; i < 8; i++) o.u32_(pG->Scenario_flg[i]);
    for (int i = 0; i < 2; i++) o.u32_(pG->Key_flg[i]);
    for (int i = 0; i < 12; i++) {
        for (int k = 0; k < 8; k++) o.u32_(pG->Em_flg[i][k]);
    }
    for (int i = 0; i < 64; i++) o.u32_(pG->save_free_work[i]);
    if (o.ok && re4_net_send_sure(gLink, b, o.n)) {
        gWayTold = true;
        re4_log("net: told the way to r%03x (change %u, %d bytes)", (unsigned) G_ROOM_ID, (unsigned) gWay, o.n);
    }
}

// ---- the lake ------------------------------------------------------------------------------------------------------

struct Shared {      // the boat or Del Lago as the other device has it
    bool any;
    bool followed;   // shown here so, the frame before
    int r1, r2;      // the routine shown last
    ShownOne pose;
    Re4NetBoat boat;
    Re4NetBoss boss;
    float turn[4];   // the boat's roll and all
    bool drawn;
};
Shared gHisBoat, gHisBoss;
cEm* gBoss;          // Del Lago here, and when he last moved
u32 gBossAt;
bool gBossDead;      // dead on the other device
Re4NetBoat gMyBoat;
Re4NetBoss gMyBoss;

bool alone() { return !gSession || !gOther.any || !inGame() || gOther.room != G_ROOM_ID; }

// the other one has the tiller. While he is in a menu or a cutscene of his the boat stands still here (his game does as well);
// once he is dead or gone it is this player's
bool hisTiller() { return !alone() && (gOther.flags & kTellTiller) && gOther.life > 0; }

void steer()
{
    if (!riding() || (s16) pG->pl_life <= 0) {
        gTiller = false;
        gAboard = 0;
        return;
    }
    gAboard++;
    const bool was = gTiller;
    if (!hisTiller()) {
        // (a cutscene of this room gives both a new boat: whoever threw before it waits for the other one at first)
        gTiller = gTiller || !gThrew || gAboard > 300 || alone();
    } else if (gTiller) {  // both think so: whoever has been on it longer
        const s32 longer = (s32) (gAboard - gOther.aboard);
        if (longer < -10 || (longer <= 10 && gLinkIs != 1)) gTiller = false;
    }
    if (hisTiller() && !gTiller) gThrew = true;
    if (was != gTiller) {
        gThrew = !gTiller;
        re4_log("net: the boat in r%03x: %s", (unsigned) G_ROOM_ID, gTiller ? "this player steers" : "the other one steers");
    }
}

void tellBoat()
{
    if (!gTiller || !boatHere() || !plays()) {
        return;
    }
    Out o(gOut, sizeof gOut);
    o.u8_(kMsgBoat);
    o.u16_((unsigned) gNow & 0xFFFFu);
    o.u16_(G_ROOM_ID);
    o.u8_(gMyBoat.routine), o.u8_(gMyBoat.tiller), o.u8_(gMyBoat.chase), o.s16_(gMyBoat.hp);
    float r[3][3], q[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    if (pureTurn(gBoat->mat, r)) turnOf(r, q);
    for (int k = 0; k < 4; k++) o.s16_((int) lroundf(q[k] * kTurn));
    if (!poseOf(gBoat, gPose)) {
        return;
    }
    writePose(o, gPose);
    const bool boss = gBoss && gFrame - gBossAt < 3 && gBoss->isAlive() && gBoss->hp > 0 && poseOf(gBoss, gPose);
    o.u8_(boss ? 1 : 0);
    if (boss) {
        o.u32_(gMyBoss.flag), o.u32_(gMyBoss.work), o.u8_(gMyBoss.r1), o.u8_(gMyBoss.r2), o.u16_(gMyBoss.seq);
        o.s16_(gBoss->hp);
        o.u8_(gBoss->be_flag & 2 ? 1 : 0);
        writePose(o, gPose);
    }
    if (o.ok) {
        re4_net_send(gLink, gOut, o.n);
    }
}

void hearBoat(In& in)
{
    static Pose p, b;
    if (in.u16_() != (inGame() ? G_ROOM_ID : 0xFFFF)) {
        return;
    }
    Re4NetBoat w = Re4NetBoat();
    w.routine = (u8) in.u8_(), w.tiller = (u8) in.u8_(), w.chase = (u8) in.u8_(), w.hp = (s16) in.s16_();
    float q[4], n = 0.0f;
    for (int k = 0; k < 4; k++) {
        q[k] = (float) in.s16_() / kTurn;
        n += q[k] * q[k];
    }
    if (!readPose(in, p) || !(n > 0.5f && n < 1.5f)) {
        return;
    }
    Re4NetBoss s = Re4NetBoss();
    const bool boss = in.u8_() == 1;
    bool drawn = false;
    if (boss) {
        s.flag = in.u32_(), s.work = in.u32_(), s.r1 = (u8) in.u8_(), s.r2 = (u8) in.u8_(), s.seq = (u16) in.u16_();
        s.hp = (s16) in.s16_();
        drawn = in.u8_() == 1;
        if (!readPose(in, b)) {
            return;
        }
    }
    if (!in.ok) {
        return;
    }
    gHisBoat.any = true;
    gHisBoat.boat = w;
    n = 1.0f / sqrtf(n);
    for (int k = 0; k < 4; k++) gHisBoat.turn[k] = q[k] * n;
    gHisBoat.pose.come(p, gHisTime);
    gHisBoss.any = boss;
    if (boss) {
        gHisBoss.boss = s;
        gHisBoss.drawn = drawn;
        gHisBoss.pose.come(b, gHisTime);
    }
}

void hearSpear(In& in)
{
    const unsigned room = in.u16_();
    Vec at, speed;
    at.x = in.f(), at.y = in.f(), at.z = in.f();
    speed.x = in.f(), speed.y = in.f(), speed.z = in.f();
    if (!in.ok || alone() || room != G_ROOM_ID || !boatHere()) {
        return;
    }
    for (int i = 0; i < 3; i++) {
        Flying& f = gFlying[i];
        if (f.left <= 0 && f.wait == 0) {
            // (told in the boat's own room: the two boats are not quite at the same place)
            PSMTXMultVec(gBoat->mat, &at, &f.pos);
            PSMTXMultVecSR(gBoat->mat, &speed, &f.speed);
            f.left = 60;
            return;
        }
    }
}

void forgetLake()
{
    gHisBoat = Shared();
    gHisBoss = Shared();
    gHisBoat.pose.start();
    gHisBoss.pose.start();
    gBoat = gBoss = 0;
    gBossDead = gTiller = gThrew = false;
    gAboard = 0;
    forget(gHeld);
    for (int i = 0; i < 3; i++) gFlying[i] = Flying();
}

// ---- hearing -----------------------------------------------------------------------------------------------------

void hearLeon(In& in)
{
    Other n = Other();
    n.flags = (u8) in.u8_();
    n.room = (u16) in.u16_();
    n.way = in.u32_();
    n.roomTime = in.u32_();
    n.weapon = (u8) in.u8_();
    n.weaponType = (u8) in.u8_();
    n.plType = (u8) in.u8_();
    n.life = (s16) in.s16_();
    n.lifeMax = (s16) in.s16_();
    n.shots = in.u32_();
    n.aboard = in.u32_();
    n.grip = (u8) in.u8_();
    const bool body = in.u8_() == 1;
    static Pose p;
    if (!in.ok || (body && !readPose(in, p))) {
        return;
    }
    if (!gOther.any) {
        gShotsSeen = n.shots;
    }
    if (n.room != gOther.room) {
        gOther.body.start();
    }
    gOther.flags = n.flags;
    gOther.room = n.room;
    gOther.way = n.way;
    gOther.roomTime = n.roomTime;
    gOther.weapon = n.weapon;
    gOther.weaponType = n.weaponType;
    gOther.plType = n.plType;
    gOther.life = n.life;
    gOther.lifeMax = n.lifeMax;
    gOther.shots = n.shots;
    gOther.aboard = n.aboard;
    gOther.grip = n.grip;
    gOther.silent = 0;
    gOther.any = true;
    if (body) {
        gOther.body.come(p, gHisTime);
    }
}

void hearLook(In& in)
{
    Look l;
    memset(&l, 0, sizeof l);
    in.raw(l.stem, 4);
    l.size = in.u32_();
    l.print = in.u32_();
    l.tev = (u8) in.u8_();
    l.n = (u8) in.u8_();
    if (!in.ok || l.n < 1 || l.n > 24) {
        return;
    }
    for (int i = 0; i < l.n; i++) {
        l.part[i].bin = (u16) in.u16_(), l.part[i].tpl = (u16) in.u16_(), l.part[i].flags = in.u32_();
        if (l.part[i].bin < 4 || l.part[i].bin > 0xFF || l.part[i].tpl < 4 || l.part[i].tpl > 0xFF) {
            return;
        }
    }
    if (in.ok) {
        gOther.look = l;
    }
}

void mustDie(int no)
{
    Foe& f = gFoes[no];
    f.dead = true;
    f.told = true;
    f.mine = true;  // his own routine lets him fall
    f.dying = 1;
    rememberDead(no);
}

void hearFoes(In& in)
{
    if (!inGame() || in.u16_() != G_ROOM_ID || !gFoeBody) {
        return;
    }
    while (in.ok && in.n < in.max) {
        static Pose p;
        const int no = in.u8_();
        const int id = in.u8_();
        const unsigned turn = in.u16_();
        const int hp = in.s16_();
        const int hpMax = in.s16_();
        const int flags = in.u8_();
        if (!readPose(in, p) || no >= kNumbers || !foeId(id)) {
            return;
        }
        Foe& f = gFoes[no];
        if (f.dead) {
            continue;
        }
        cEm* em = foeOf(no);
        if (!em) {
            // a script made him there only (foes makes him here), or ours is gone already
            if (!f.lived) {
                f.missing++;
                f.id = (u8) id;
                memcpy(f.at, p.pos, sizeof f.at);
            }
            continue;
        }
        const s16 ahead = (s16) (u16) (turn - f.turn);
        if (f.mine) {
            if (ahead < 0 || (ahead == 0 && gLinkIs == 1)) {
                continue;  // he hears from us that he is ours
            }
            f.mine = false;
            f.wearing = false;
            gFoeBody[no].start();
        } else if (ahead < 0) {
            continue;
        }
        f.turn = (u16) turn;
        f.silent = 0;
        f.nearer = 0;
        f.busy = (flags & 1) != 0;
        f.missing = 0;
        if (em->id != id) {
            f.mine = true;  // not the same one (the cheat "Random enemies" on one device)
            continue;
        }
        em->hp_max = (s16) (hpMax > 0 ? hpMax : em->hp_max);
        em->hp = (s16) (hp > 0 ? hp : 1);
        gFoeBody[no].come(p, gHisTime);
        f.wearing = true;
    }
}

void hearHit(In& in)
{
    const unsigned room = in.u16_();
    const int id = in.u8_(), no = in.u8_();
    float pos[3];
    for (int k = 0; k < 3; k++) pos[k] = in.f();
    const int flag = in.u8_(), timer = in.u8_(), wep = in.u8_();
    Vec from;
    from.x = in.f(), from.y = in.f(), from.z = in.f();
    const float dist = (float) in.u32_();
    const int part = in.u8_();
    if (!in.ok || !inGame() || room != G_ROOM_ID) {
        return;
    }
    Vec cross;
    const bool crossed = in.n < in.max;
    if (crossed) {
        cross.x = in.f(), cross.y = in.f(), cross.z = in.f();
        if (!in.ok) {
            return;
        }
    }
    cEm* em = 0;
    float best = 1500.0f * 1500.0f;
    const bool foe = foeId(id) && no != 0xFF;
    if (foe) {
        em = foeOf(no);
        if (em && !gFoes[no].mine) {
            return;  // handed over meanwhile: his device had the hit too, or the next one counts
        }
    } else {
        const u32 count = EmMgr.getArrayNum();
        for (u32 i = 0; i < count; i++) {
            cEm* m = EmMgr.fastAt(i);
            if (!m || !m->isAlive() || m == pPL || m == pSUB || m->id != id) {
                continue;
            }
            if (no != 0xFF && m->emset_no == no) {
                em = m;
                break;
            }
            const float d = flat2(m->pos, pos);
            if (d < best) {
                best = d;
                em = m;
            }
        }
    }
    if (!em || em->hp <= 0) {
        return;
    }
    YARARE_INFO* y = &em->hitInfo;
    for (int k = 0; k < part && y->pList; k++) y = y->pList;
    if (crossed) {
        y->cross = cross;
    }
    em->dmg.set(flag, timer & 0x7F, (u8) wep, &from, dist, y);
    const int at = placeOf(em);
    if (at >= 0) {
        gFromNet[at] = 1;
    }
}

void hearNumber(In& in, int msg)
{
    const unsigned room = in.u16_();
    const int no = in.u8_();
    const unsigned turn = in.u16_();
    if (!in.ok || !inGame() || room != G_ROOM_ID || no >= kNumbers) {
        return;
    }
    Foe& f = gFoes[no];
    if (msg == kMsgDead) {
        if (!f.dead) {
            mustDie(no);
        }
    } else if (!f.dead && (s16) (u16) (turn - f.turn) > 0) {  // kMsgTake: ours from now on
        f.turn = (u16) turn;
        f.mine = true;
        f.nearer = 0;
    }
}

void hearWay(In& in)
{
    static WayTo w;
    memset(&w, 0, sizeof w);
    w.way = in.u32_();
    w.room = (u16) in.u16_();
    w.part = (u8) in.u8_();
    w.pos.x = in.f(), w.pos.y = in.f(), w.pos.z = in.f();
    w.ang.y = in.f();
    w.chapter = (u8) in.u8_();
    w.ashley = in.u8_() == 1;
    for (int i = 0; i < 8; i++) w.scenario[i] = in.u32_();
    for (int i = 0; i < 2; i++) w.key[i] = in.u32_();
    for (int i = 0; i < 12; i++) {
        for (int k = 0; k < 8; k++) w.em[i][k] = in.u32_();
    }
    for (int i = 0; i < 64; i++) w.work[i] = in.u32_();
    if (!in.ok || w.room == 0 || w.room >> 8 > 5) {
        return;
    }
    w.any = true;
    gTo = w;
}

// the other one's perfect dodge: the villagers played here reel round him
void hearReel(In& in)
{
    const unsigned room = in.u16_();
    Vec at;
    at.x = in.f(), at.y = in.f(), at.z = in.f();
    const float radius = (float) in.u16_();
    if (in.ok && inGame() && gShared && room == G_ROOM_ID && radius > 0.0f && radius <= 6000.0f) {
        re4_breath_stagger(&at, radius);
    }
}

void message(const u8* b, int n)
{
    In in(b, n);
    const int msg = in.u8_();
    if (msg == kMsgLeon || msg == kMsgFoes || msg == kMsgBoat) {
        const u16 stamp = (u16) in.u16_();
        if (!in.ok) return;
        gHisTime = heardAt(stamp);
    }
    switch (msg) {
    case kMsgLeon: hearLeon(in); break;
    case kMsgFoes: hearFoes(in); break;
    case kMsgHit: hearHit(in); break;
    case kMsgDead:
    case kMsgTake: hearNumber(in, msg); break;
    case kMsgWay: hearWay(in); break;
    case kMsgLook: hearLook(in); break;
    case kMsgBoat: hearBoat(in); break;
    case kMsgSpear: hearSpear(in); break;
    case kMsgReel: hearReel(in); break;
    case kMsgScene: gHisScene = in.u8_() & 3; break;
    case kMsgBossDead: gBossDead = !alone() && in.u16_() == G_ROOM_ID; break;
    default: break;
    }
}

void hear()
{
    static u8 b[kNetMaxData];
    for (int k = 0; k < 600; k++) {
        const int n = re4_net_receive(gLink, b);
        if (n <= 0) {
            return;
        }
        message(b, n);
    }
}

// ---- each frame --------------------------------------------------------------------------------------------------

void newRoom()
{
    for (int i = 0; i < kNumbers; i++) {
        gFoes[i] = Foe();
        gFoes[i].mine = true;
        if (gFoeBody) gFoeBody[i].start();
    }
    memset(gLastFlag, 0, sizeof gLastFlag);
    memset(gFromNet, 0, sizeof gFromNet);
    gRoomTime = 0;
    gShared = false;
}

bool ahead(u32 way) { return (s32) (way - gWay) > 0 || (way == gWay && gLinkIs == 2); }

// which room, who leads the way, and the other one's arrival
void walk()
{
    if (!inGame()) {
        return;
    }
    if (gRoom != G_ROOM_ID) {
        gRoom = G_ROOM_ID;
        newRoom();
        if (gTo.any && gTo.room == gRoom) {
            gWay = gTo.way;  // brought along
            gWayTold = true;
            gTo.any = false;
        } else if (gLinkIs == 2 && gWay == 0) {
            gWayTold = true;  // the one who joins loads his game: he comes to the host, not the host to him
        } else {
            gWay = ((s32) (gOther.way - gWay) > 0 ? gOther.way : gWay) + 1;
            gWayTold = false;
        }
    }
    gRoomTime++;
    if (!plays()) {
        return;
    }
    if (!gWayTold && gRoomTime > 30 && gOther.any && gOther.room != gRoom) {
        tellWay();
    }
    if (!gTo.any || !ahead(gTo.way)) {
        gTo.any = false;
        return;
    }
    if (gTo.room == gRoom) {
        gWay = gTo.way;
        gWayTold = true;
        gTo.any = false;
        return;
    }
    if (gTo.wait > 0) {
        gTo.wait--;
        return;
    }
    if (pPL->r_no_0 != 0 || StaFlagChk(pG, STA_PL_CATCHED) || (s16) pG->pl_life <= 0) {
        return;
    }
    // the story as the one ahead has it: what happened, the opened locks, the dead
    for (int i = 0; i < 8; i++) pG->Scenario_flg[i] |= gTo.scenario[i];
    for (int i = 0; i < 2; i++) pG->Key_flg[i] |= gTo.key[i];
    for (int i = 0; i < 12; i++) {
        for (int k = 0; k < 8; k++) pG->Em_flg[i][k] |= gTo.em[i][k];
    }
    for (int i = 0; i < 64; i++) pG->save_free_work[i] = gTo.work[i];
    if (gTo.chapter > pG->chapter) pG->chapter = gTo.chapter;
    if (gTo.ashley != (pG->pl_type == 1)) {  // both play her part, both leave it (r206.cpp, r20d.cpp)
        if (gTo.ashley && pSUB) {
            EmMgr.destroy(pSUB);
            StaFlagOff(pG, STA_SUB_ASHLEY);
        }
        PlSelect(gTo.ashley ? 1 : 0);
        re4_log("net: %s", gTo.ashley ? "Ashley's part here too" : "Ashley's part is over here too");
    }
    Vec pos = gTo.pos, ang = gTo.ang;
    SceAtExecRoomJump(gTo.room, &pos, &ang, gTo.part);
    re4_log("net: along to r%03x (change %u)%s", (unsigned) gTo.room, (unsigned) gTo.way,
            pG->Rno0 == 4 ? "" : " - not now");
    gTo.wait = 90;
}

void foes()
{
    const bool shared = plays() && gFoeBody && gOther.any && gOther.silent < 30 && (gOther.flags & kTellPlays) &&
                        gOther.room == G_ROOM_ID && gRoomTime > 30;
    if (shared != gShared) {
        gShared = shared;
        for (int i = 0; i < kNumbers; i++) {
            Foe& f = gFoes[i];
            if (!shared) {
                // the other one is away (a menu, a door): ours, and still so when he comes back with what he knew
                if (plays()) f.turn++;
                f.mine = true;
            } else if (gRoomTime > gOther.roomTime && f.turn == 0) {
                f.turn = 1;  // who was here first plays them
            }
            f.silent = 0;
        }
        re4_log("net: %s in r%03x", shared ? "both play" : "no longer shared", (unsigned) G_ROOM_ID);
    }
    if (!shared) {
        return;
    }
    static bool here[kNumbers];
    memset(here, 0, sizeof here);
    const u32 count = EmMgr.getArrayNum();
    for (u32 i = 0; i < count; i++) {
        cEm* em = EmMgr.fastAt(i);
        if (!em || !em->isAlive() || !isFoe(em)) {
            continue;
        }
        const int no = em->emset_no;
        Foe& f = gFoes[no];
        here[no] = true;
        if (em->hp > 0 && !f.dead) f.lived = true;
        if (f.dead) {
            // dead on the other device: here too (tried again: some moments take no hit)
            if (em->hp > 0 && f.dying && f.dying < 200 && f.dying++ % 15 == 1) {
                Vec from = pPL->pos;
                em->hp = 1;
                em->dmg.set(0, 10, 3, &from, 1.0f, &em->hitInfo);
                const int at = placeOf(em);
                if (at >= 0) gFromNet[at] = 1;
            }
            continue;
        }
        const float me = flat2(em->pos, &pPL->pos.x);
        const float him = flat2(em->pos, gOther.body.now.pos);
        if (f.mine) {
            if (em->hp <= 0) {
                if (++f.downed == 10) {
                    f.dead = f.told = true;
                    tellNumber(kMsgDead, no, f.turn);
                }
                continue;
            }
            f.downed = 0;
            f.nearer = gOther.body.any && him * 1.6f + 250000.0f < me && !holds(em) && !parasite(em) ? f.nearer + 1 : 0;
            if (f.nearer > 20) {
                f.nearer = 0;
                f.turn++;
                f.mine = false;
                f.silent = 0;
                f.wearing = false;
                gFoeBody[no].start();
                tellNumber(kMsgTake, no, f.turn);
            }
        } else {
            f.silent++;
            // at our Leon: ours at once (a kick, a finisher, a grab need his routine here)
            if (f.silent > 45 || (!f.busy && me < 2600.0f * 2600.0f && me * 1.5f < him)) {
                f.turn++;
                f.mine = true;
                f.nearer = 0;
            }
        }
    }
    for (int no = 0; no < kNumbers; no++) {
        Foe& f = gFoes[no];
        if (here[no] || f.dead) {
            continue;
        }
        if (f.lived && f.mine && deadOf(no)) {
            f.dead = f.told = true;  // gone in one frame (blown to pieces)
            tellNumber(kMsgDead, no, f.turn);
        } else if (!f.lived && f.missing > 20 && !deadOf(no)) {
            // a script made him on the other device only
            f.missing = 0;
            const EM_LIST& l = pG->Em_list[no];
            if (l.id == f.id && !SceSys.checkCTaskRange()) {
                cEm* em = EmSetFromList2(no, 1);
                re4_log("net: villager %d of the other device made here too: %s", no,
                        em && em->isAlive() && em->emset_no == no ? "yes" : "no");
            }
            if (f.id == 0x22 && l.id == 0 && !SceSys.checkCTaskRange()) {
                re4_log("net: dog %d of the other device made here too: %s", no, re4_dog_made(no, f.at) ? "yes" : "no");
            }
            f.lived = true;  // once is enough
            f.mine = foeOf(no) == 0;
            f.silent = 0;
        }
    }
}

s64 clockMs()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (s64) t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// The room before the game. Called every frame and with every question of the app (another thread): with the app's menu open the
// game stands, and the two must still hear of each other (DevJunior, 27.12.2026: "no funciona el cooperativo de Lan"), so it
// goes by the connection's own thread (re4_net_say)
enum { kSayReady = 1, kSayStart = 2, kSayPlays = 4 };
void lobby(int heard, bool here, s64 now)
{
    gHisReady = (heard & kSayReady) != 0;
    const bool his = (heard & kSayStart) != 0;
    const bool started = his && !gHisStart.exchange(his);
    if (!his) gHisStart = false;
    static int asked;
    static s64 since;
    if (here) {
        if (gStarts.load() || gReady.load()) {
            re4_title_go(0);
            gResume = false;
            re4_log("net: the room: this one plays");
        }
        gStarts = 0;
        gReady = 0;
        asked = 0;
        since = 0;
        return;
    }
    const int ready = gReady.load();
    if (started && ready && !gStarts.load()) {
        gStarts = 1;  // (he waits for nobody who is not ready: his button asks for it)
    }
    if (!gStarts.load()) {
        since = 0;
    } else if (!since) {
        since = now;
    } else if (now - since > 90000) {  // a minute and a half and still at the title: over, the room is as it was
        gStarts = 0;
        gReady = 0;
        since = 0;
    }
    const int what = gStarts.load() ? ready ? ready : 1 : 0;
    if (what != asked) {
        asked = what;
        gResume = what == 3;
        re4_title_go(what == 3 ? 0 : what);
        re4_log("net: the room: %s", what == 0 ? "nothing to start" : what == 3 ? "both start, this one where the two were" : what == 1 ? "both start, this one with its latest save" : "both start, this one with a new game");
    }
}

void lobbyNow()
{
    static std::atomic_flag busy = ATOMIC_FLAG_INIT;
    if (busy.test_and_set()) {
        return;  // (the other thread does it)
    }
    Re4NetLink* const l = gCurrent.load();
    const int state = re4_net_state(l);
    lobby(state == kNetTogether ? re4_net_heard(l) : 0, gHere.load(), clockMs());
    re4_net_say(l, (uint8_t) ((gReady.load() ? kSayReady : 0) | (gStarts.load() ? kSayStart : 0) | (gHere.load() ? kSayPlays : 0)));
    busy.clear();
}

void status()
{
    gHere = inGame();
    gThere = gOther.any && gOther.room != 0;
    gBoth = gShared;
    gHisRoom = gOther.any ? gOther.room & 0xFFF : 0;
}

// how evenly the other one is shown, for the reports
void tellPace()
{
    static u32 last;
    if (gFrame - last < 900) return;
    last = gFrame;
    if (gShownSteps) {
        re4_log("net: pace: the way takes %d ms, late ones %d ms more; shown %d ms behind, %u of %u steps had nothing newer", re4_net_delay_ms(gLink),
                (int) gLate, (int) (gLate + gOther.body.apart), (unsigned) gDry, (unsigned) gShownSteps);
    }
    gDry = gShownSteps = 0;
}

// The game of two players: their own memory card from the title on, their place noted now and then, and back to it
void together()
{
    static u32 last, calm;
    static u16 room;
    const bool on = gLink && re4_net_state(gLink) == kNetTogether;
    if (!inGame()) {
        calm = 0;
        gOnlineRun = false;
        if (!pG || !StaFlagChk(pG, STA_TITLE)) {
            return;  // (between the title and the game: the card stays)
        }
        const int want = on || gStarts.load() ? 1 : 0;
        if (re4_card_side(-1) != want) re4_card_side(want);
        if (gResume && re4_instant_game_at_title()) {
            gResume = false;
            Re4InstantInfo info;
            const int r = re4_instant_together(RE4_INSTANT_LOAD, &info);
            re4_log("net: where the two were: r%03x, %u s played: %d", (unsigned) info.room, (unsigned) info.playTime, r);
            if (r != RE4_INSTANT_OK) re4_title_go(1);  // none, or a broken one: the latest save, else a new game
        }
        return;
    }
    gResume = false;
    if (on) gOnlineRun = true;
    if (!gOnlineRun) {
        return;
    }
    const bool still = plays() && re4_instant_game_ready();
    calm = still ? calm + 1 : 0;
    const u32 frames = pG->Frame_cnt;
    // 2 s after a room's start, later every 2 minutes, in a quiet moment
    if (calm > 60 && (room != G_ROOM_ID || frames - last > 3600u)) {
        room = G_ROOM_ID;
        last = frames;
        calm = 0;
        Re4InstantInfo info;
        const int r = re4_instant_together(RE4_INSTANT_SAVE, &info);
        static int said;
        if (said++ < 60) re4_log("net: the place of the two noted in r%03x: %d", (unsigned) room, r);
    }
}

void frame(unsigned)
{
    if (gHidden) {  // the game goes on with Ashley as she is
        gHidden = false;
        if (inGame()) pPL->be_flag |= 2;
    }
    gNow = clockMs();
    Re4NetLink* const current = gCurrent.load();
    together();
    if (current != gLink) {
        gLink = current;
        gLinkIs = !gLink ? 0 : re4_net_host(gLink) ? 1 : 2;
        gSession = 0;
        gOther = Other();
        gTo.any = false;
        newRoom();
        if (gLink) {
            if (!gFoeBody) {
                gFoeBody = (ShownFoe*) re4_mod_place_alloc(sizeof(ShownFoe) * kNumbers, "the other player's villagers");
                newRoom();
            }
        }
    }
    if (!gLink) {
        status();
        lobbyNow();
        gTiller = false;
        if (gLeon.body.obj && inGame()) showOther();  // off: out of sight
        if (!inGame() && (gLeon.place || gFoeBody) && !stands(gLeon.body)) {
            // back at the title without him: his file's place and the villagers' for the title's scene (DevJunior, 28.12.2026: "mi
            // consola al salir del modo multijugador se quedó en el menú clásico": 4 MB in one piece were not left)
            re4_mod_em_release(gLeon.place);
            gLeon.place = 0;
            memset((void*) &gLeon.have, 0, sizeof gLeon.have);
            re4_mod_em_release(gFoeBody);
            gFoeBody = 0;
        }
        return;
    }
    gFrame++;
    const unsigned session = re4_net_session(gLink);
    if (session != gSession) {
        gSession = session;
        gHisScene = 0;
        gMyScene |= 0x80;  // (told anew)
        gClockKnown = false;
        gOther = Other();
        gTo.any = false;
        gWayTold = false;
        gTellLook = true;
        gWay = gLinkIs == 1 ? gWay + 1 : 0;  // the one who joins comes to the host
        for (int i = 0; i < kNumbers; i++) {
            gFoes[i].turn = 0;
            gFoes[i].mine = true;
        }
    }
    if (gOther.silent < 100000) gOther.silent++;
    hear();
    if (session) {
        walk();
        foes();
        steer();
        tellLook();
        tellPace();
    }
    status();
    lobbyNow();
}

}  // namespace

extern "C" {

// Before the frame's figures are drawn (runtime/cpu_skip.cpp re4_cpu_skip_decide, main.cpp before Trans): every figure has
// its pose of this frame. The other Leon takes his; ours and the villagers played here are told.
void re4_net_drawn(void)
{
    showDouble();
    if (!gLink) {
        return;
    }
    showOther();
    if (!gSession) {
        return;
    }
    // (over the internet, maybe mobile data, half as often: the poses between are made up on the way, Shown)
    if (re4_net_far(gLink) && gFrame & 1) {
        return;
    }
    tellLeon();
    tellBoat();
    if (gShared && inGame()) {
        tellFoes();
    }
}

// Patch 1029 (em.cpp emMove, before a figure's routine): 1 = the other device plays him, no routine here.
int re4_net_em(cEm* em)
{
    if (!gShared || !em) {
        return 0;
    }
    const int at = placeOf(em);
    const u8 flag = em->dmg.m_Flag;
    const bool fromNet = at >= 0 && gFromNet[at];
    const bool fresh = at >= 0 && flag && !gLastFlag[at] && !fromNet;
    if (at >= 0) {
        gLastFlag[at] = flag;
        gFromNet[at] = 0;
    }
    if (!isFoe(em)) {
        if (fresh && em != pPL && em != pSUB && em->id >= 0x10) {
            tellHit(em);
        }
        return 0;
    }
    const int no = em->emset_no;
    Foe& f = gFoes[no];
    if (f.mine && f.shown && em->id == 0x22 && em->hp > 0) {
        em->setRno(1, 7, 0, 0);  // (em22's way round: his routine here is from before)
    }
    f.shown = !f.mine && !f.dead;
    if (f.mine || f.dead) {
        return 0;
    }
    if (flag) {
        if (!fromNet) {
            EmDmBloodSet(em);
            tellHit(em);
        }
        em->dmg.clear();
        if (at >= 0) gLastFlag[at] = 0;
    }
    if (f.wearing) {
        gFoeBody[no].step();
        wearPose(em, gFoeBody[no].now);
    }
    return 1;
}

// What becomes of START in a cutscene with two players: 0 nothing, 1 it ends now. `scene` one runs here that it ends, `pressed` this
// frame, `run` the frames it has run here, `near_` the other one is in the same room or on his way
int re4_net_vote(int scene, int pressed, int run, int near_, unsigned char* mine, int his)
{
    if (!scene) {
        *mine = 0;
        return 0;
    }
    *mine |= pressed ? 3 : 1;
    if (!(*mine & 2)) {
        return 0;
    }
    // his is over or has not begun: just after its start he may still come into it
    if (!(his & 1)) {
        return !near_ || run > 60;
    }
    return (his & 2) != 0;
}

// Patch 1062 (pad.cpp, the keys of this frame are made): the key that ends a cutscene or a film counts when both want it
void re4_net_scene_key(void)
{
    u8 now = 0;
    if (gLink && gSession && re4_net_state(gLink) == kNetTogether && pG) {
        const bool film = re4_movie_playing() != 0;
        const bool scene = film || re4_touch_scene() == RE4_TOUCH_SCENE;
        const bool pressed = scene && ((Key.trg & 0x20000000u) || (film && (Joy[0].trg & 0x1200)));
        gSceneFor = scene ? gSceneFor + 1 : 0;
        now = gMyScene & 3;
        const int over = re4_net_vote(scene, pressed, gSceneFor, gOther.any && gOther.silent < 90 && gOther.room == G_ROOM_ID, &now, gHisScene);
        if (scene) {
            Key.trg &= ~(u64) 0x20000000u;
            if (film) Joy[0].trg &= ~0x1200;
            if (over) {
                Key.trg |= 0x20000000u;
                if (film) Joy[0].trg |= 0x1000;
                re4_log("net: the scene ends: %s", gHisScene & 1 ? "both want it" : "the other one sees none");
            }
        }
        if (now != gMyScene) {
            u8 b[4];
            Out o(b, sizeof b);
            o.u8_(kMsgScene);
            o.u8_(now);
            if (!o.ok || !re4_net_send_sure(gLink, b, o.n)) now |= 0x80;  // (again next frame)
        }
    }
    gMyScene = now;
    gVotes = now & 1 && gHisScene & 1 ? (now & 2 ? 1 : 0) | (gHisScene & 2) : now & 2 ? 1 : 0;
}

int re4_net_scene_votes(void) { return gVotes.load(); }

// runtime/dodge.cpp: 1 while the two players' devices are connected
int re4_net_together(void)
{
    return gLink && re4_net_state(gLink) == kNetTogether ? 1 : 0;
}

// runtime/breath.cpp: this device plays the villager (alone it plays them all)
int re4_net_plays(cEm* em) { return !gShared || !isFoe(em) || (gFoes[em->emset_no].mine && !gFoes[em->emset_no].dead) ? 1 : 0; }

// runtime/dodge.cpp, a perfect dodge with two players: the Ganados round `at` reel, those the other device plays as well
void re4_net_stagger(const Vec* at, f32 radius)
{
    const int n = re4_breath_stagger(at, radius);
    static int said;
    if (said < 12) {
        said++;
        re4_log("net: a perfect dodge: %d Ganados played here reel", n);
    }
    if (!gShared || !inGame()) {
        return;
    }
    u8 b[32];
    Out o(b, sizeof b);
    o.u8_(kMsgReel);
    o.u16_(G_ROOM_ID);
    o.f(at->x), o.f(at->y), o.f(at->z);
    o.u16_((unsigned) radius);
    if (o.ok) {
        re4_net_send_sure(gLink, b, o.n);
    }
}

// runtime/enemy_random.cpp, as a room sets its enemies out: with two players connected the seed for more of them (both devices
// take the same, so the same villagers get the same numbers), 0 none. Whoever comes to a room the other one is in already does
// as he did there: villagers of one device alone would be neither seen nor hit on the other.
int re4_net_more(int room)
{
    gMoreIn = -1;
    if (!gSession || !gOther.any || re4_net_state(gLink) != kNetTogether) {
        return 0;
    }
    if (gOther.room == room && !(gOther.flags & kTellMore)) {
        return 0;
    }
    gMoreIn = room;
    return (int) (gSession & 0xFFFFF) | 1;
}

// runtime/dogs.cpp: 0 he plays alone here, 1 both in this room and this device brings the dogs, 2 both, the other one does.
// `other` the other player's place then
int re4_net_dogs(Vec* other)
{
    if (!gShared || !gOther.body.any) {
        return 0;
    }
    other->x = gOther.body.now.pos[0], other->y = gOther.body.now.pos[1], other->z = gOther.body.now.pos[2];
    return gLinkIs == 1 ? 1 : 2;
}

// Patch 0195's room start: the room's objects go with the old room
void re4_net_room(void)
{
    forget(gLeon.body);
    forget(gDouble.body);
    gLeon.wait = gDouble.wait = 0;
    gHidden = false;
    forgetLake();
    forget(gGun);
    gGunNo = gGunType = -1;
    gGunWait = 0;
    gRoom = 0;
}

// The app's menu (re4_core_cheat_action): 30 off, 31 host, 32 join, 34 and 35 the same over the internet, 33 the state: bits 0..3 Re4NetState, 4 host, 5 both
// play in the same room, 6 this device's game runs, 7 the other one's (as last heard), 8..15 the delay in ms, 16..27 the other one's room, 28 this one
// is ready, 29 the other one is, 30 they start (36..39 below). Any thread.
int re4_net_command(int what)
{
    if (what == 46) {  // ready to go on where the two were
        gReady = 3;
        return 1;
    }
    if (what >= 36 && what <= 39) {  // 36 ready with the latest save, 39 with a new game, 37 not ready, 38 off we go
        if (what == 38) gStarts = 1;
        else if (what == 37) gReady = 0, gStarts = 0;
        else gReady = what == 36 ? 1 : 2;
        return 1;
    }
    if (what != 33) {
        gReady = gStarts = 0;
        const char* only = getenv("RE4_NET_PEER");  // (tests: "1", this device alone)
        Re4NetLink* const l = what == 31 || what == 32 ? re4_net_open(what == 31, kNetPort, only && *only ? 0x7F000001u : 0u)
                              : what == 34 || what == 35 ? re4_net_open_far(what == 34, 0, 0) : 0;
        re4_net_close(gCurrent.exchange(l));
        re4_net_mods_link(l);
        gBoth = false;
        if (l && !gHooked.exchange(true)) {
            re4_add_frame_hook(frame);
        }
        return 1;
    }
    lobbyNow();
    Re4NetLink* const l = gCurrent.load();
    const int s = re4_net_state(l);
    const bool there = gThere.load() || (re4_net_heard(l) & kSayPlays);
    const int ms = re4_net_delay_ms(l);
    return s | (re4_net_host(l) ? 0x10 : 0) | (gBoth.load() ? 0x20 : 0) | (gHere.load() ? 0x40 : 0) | (there ? 0x80 : 0) | (ms < 0 ? 0 : ms > 255 ? 255 : ms) << 8 |
           (s == kNetTogether ? gHisRoom.load() : 0) << 16 | (gReady.load() ? 1 << 28 : 0) | (gHisReady.load() ? 1 << 29 : 0) | (gStarts.load() ? 1 << 30 : 0);
}

// ---- the lake: re4_net_boat.h (patches 1031, 1032) ----

int re4_net_boat_move(cEm* boat, Re4NetBoat* out)
{
    Shared& s = gHisBoat;
    if (!gLink) {
        return 0;
    }
    gBoat = boat;
    gBoatAt = gFrame;
    if (gTiller || !hisTiller() || !s.any || !plays()) {
        const bool was = s.followed;
        s.followed = false;
        s.any = s.any && !gTiller;
        return was ? 2 : 0;
    }
    s.pose.step();
    wearPose(boat, s.pose.now);
    Mtx m;
    matrixOf(s.turn, m);
    TransMatrix(m, &boat->pos);
    PSMTXCopy(m, boat->mat);
    boat->partsWorldCalc();
    *out = s.boat;
    out->fresh = !s.followed || s.r1 != s.boat.routine;
    s.r1 = s.boat.routine;
    s.followed = true;
    return 1;
}

int re4_net_boss_move(cEm* boss, Re4NetBoss* out)
{
    Shared& s = gHisBoss;
    if (!gLink) {
        return 0;
    }
    gBoss = boss;
    gBossAt = gFrame;
    if (gBossDead && !gTiller && boss->hp > 0) {
        gBossDead = false;
        *out = Re4NetBoss();  // no life: he dies here too
        return 1;
    }
    if (gTiller || !hisTiller() || !s.any || !plays()) {
        const bool was = s.followed;
        s.followed = false;
        s.any = s.any && !gTiller;
        return was ? 2 : 0;
    }
    s.pose.step();
    wearPose(boss, s.pose.now);
    if (s.drawn) {
        boss->be_flag |= 2;
    } else {
        boss->be_flag &= ~2u;
    }
    *out = s.boss;
    if (out->hp < 1) out->hp = 1;  // (his death is told for itself)
    out->fresh = !s.followed || s.r1 != s.boss.r1 || s.r2 != s.boss.r2;
    s.r1 = s.boss.r1;
    s.r2 = s.boss.r2;
    s.followed = true;
    return 1;
}

// Patch 1031, 1032: the boat and Del Lago as they are played here, for the other one
void re4_net_boat_is(int routine, int tiller, int chase, int hp)
{
    gMyBoat.routine = (u8) routine, gMyBoat.tiller = (u8) tiller, gMyBoat.chase = (u8) chase, gMyBoat.hp = (s16) hp;
}

void re4_net_boss_is(unsigned flag, unsigned work, int r1, int r2, int seq)
{
    gMyBoss.flag = flag, gMyBoss.work = work, gMyBoss.r1 = (u8) r1, gMyBoss.r2 = (u8) r2, gMyBoss.seq = (u16) seq;
}

void re4_net_boss_died(cEm*)
{
    if (gLink && gSession && gTiller && !alone()) {
        u8 b[4];
        Out o(b, sizeof b);
        o.u8_(kMsgBossDead);
        o.u16_(G_ROOM_ID);
        re4_net_send_sure(gLink, b, o.n);
    }
}

int re4_net_boat_mate(void)
{
    return gLink && gTiller && !alone() && gOther.silent < 30 && (gOther.flags & kTellPlays) && gOther.aboard > 0 && gOther.life > 0;
}

float re4_net_boat_seat(void) { return gLink && !gTiller && hisTiller() ? 1400.0f : 0.0f; }

void re4_net_spear(const float* from, const float* speed)
{
    Mtx inv;
    if (!gLink || !gSession || alone() || !boatHere() || !PSMTXInverse(gBoat->mat, inv)) {
        return;
    }
    Vec at = {from[0], from[1], from[2]}, v = {speed[0], speed[1], speed[2]};
    PSMTXMultVec(inv, &at, &at);
    PSMTXMultVecSR(inv, &v, &v);
    u8 b[32];
    Out o(b, sizeof b);
    o.u8_(kMsgSpear);
    o.u16_(G_ROOM_ID);
    o.f(at.x), o.f(at.y), o.f(at.z), o.f(v.x), o.f(v.y), o.f(v.z);
    if (o.ok) re4_net_send_sure(gLink, b, o.n);
}

// The app's choice for Ashley's part (re4_core_cheat_action 40..45): 0 Ashley, 1 Leon, 2 Ada, 3 HUNK, 4 Krauser, 5 Wesker
int re4_double_choose(int who)
{
    gDoubleWant = who < 0 || who > 5 ? 0 : who;
    if (who && !gHooked.exchange(true)) {
        re4_add_frame_hook(frame);
    }
    return 1;
}

// The other player's life for his bar (runtime/health_bars.cpp): 0 not to be shown, else his head and how much he has left
int re4_net_mate(Vec* head, f32* left)
{
    if (!gLink || !stands(gLeon.body) || !(gLeon.body.obj->be_flag & 2) || gOther.lifeMax <= 0) {
        return 0;
    }
    cObj* o = gLeon.body.obj;
    cParts* p = o->nParts > 5 ? o->getPartsPtr(5) : o->pList;
    *head = p->world;
    *left = gOther.life <= 0 ? 0.0f : gOther.life >= gOther.lifeMax ? 1.0f : (f32) gOther.life / (f32) gOther.lifeMax;
    return 1;
}

// The codes of the way over the internet (net_link.h): `peer` a text with the other one's code, or "" to ask only. This
// device's code in `out` (kNetCode bytes; "" not known yet); 0: `peer` held no code that can be used. Any thread.
int re4_net_codes(const char* peer, char* out)
{
    Re4NetLink* const l = gCurrent.load();
    if (peer && strcmp(peer, "net:here") == 0) {  // this device's address on the local network
        re4_net_here(l, out);
        return 1;
    }
    const int ok = !peer || !*peer || re4_net_peer_code(l, peer);
    re4_net_code(l, out);
    return ok;
}

// runtime-test netplay: a figure's pose through the message and back; what is damaged is refused
int re4_net_selftest(void)
{
    int bad = 0;
    static u8 mem[sizeof(cModel)] __attribute__((aligned(16)));
    static u8 memB[sizeof(cModel)] __attribute__((aligned(16)));
    static u8 parts[2][5 * sizeof(cParts)] __attribute__((aligned(16)));
    static Pose a, b;
    cModel* m[2] = {(cModel*) mem, (cModel*) memB};
    for (int s = 0; s < 2; s++) {
        memset((void*) m[s], 0, sizeof(cModel));
        memset(parts[s], 0, sizeof parts[s]);
        m[s]->scale.x = m[s]->scale.y = m[s]->scale.z = s ? 1.0f : 1.0f;
        cParts* p = (cParts*) parts[s];
        m[s]->pList = p;
        m[s]->nParts = 5;
        for (int i = 0; i < 5; i++) {
            p[i].pList = i < 4 ? p + i + 1 : 0;
            p[i].pParent = i == 0 ? (cCoord*) m[s] : (cCoord*) (p + (i == 4 ? 1 : i - 1));
            p[i].scale.x = p[i].scale.y = p[i].scale.z = 1.0f;
            PSMTXIdentity(p[i].lt_inv_mat);
            const int up = i == 0 ? -1 : i == 4 ? 1 : i - 1;
            p[i].pos.x = i * 13.0f, p[i].pos.y = 200.0f, p[i].pos.z = i * -7.0f;
            const float place[3] = {p[i].pos.x, p[i].pos.y, p[i].pos.z};
            for (int k = 0; k < 3; k++) {
                p[i].lt_inv_mat[k][3] = (up < 0 ? 0.0f : p[up].lt_inv_mat[k][3]) - place[k];
            }
            p[i].ang.x = 0.4f * i, p[i].ang.y = -0.9f + i, p[i].ang.z = 3.0f - i;
        }
    }
    cParts* pa = (cParts*) parts[0];
    cParts* pb = (cParts*) parts[1];
    pa[2].pos.y += 55.0f;  // off its place of rest
    m[0]->pos.x = 12345.5f, m[0]->pos.y = -700.0f, m[0]->pos.z = 88.25f;
    m[0]->ang.y = 2.5f;
    m[0]->matCalc();
    m[0]->partsMatCalc();
    m[0]->partsWorldCalc();
    static u8 buf[2048];
    Out o(buf, sizeof buf);
    if (!poseOf(m[0], a) || a.parts != 5 || a.moved[1] || !a.moved[2] || a.moved[3]) bad |= 1;
    writePose(o, a);
    In in(buf, o.n);
    if (!o.ok || !readPose(in, b) || in.n != o.n) bad |= 2;
    wearPose(m[1], b);
    for (int i = 0; i < 5; i++) {
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 4; c++) {
                if (fabsf(pa[i].mat[r][c] - pb[i].mat[r][c]) > (c == 3 ? 0.6f : 0.002f)) bad |= 4;
            }
        }
    }
    for (int n = 0; n < o.n; n++) {  // cut short anywhere: refused
        In cut(buf, n);
        if (readPose(cut, b)) bad |= 8;
    }
    // another character's legs: his hips as much higher as his legs are longer, the rest of him as he is
    static Pose tall;
    tall = b;
    tall.rise = b.rise * 0.8f;
    tall.t[1][1] = 300.0f, tall.moved[1] = true;
    float high;
    if (riseOf(m[1], &high) != 1) bad |= 512;
    wearPose(m[1], tall, 3);
    if (fabsf(pb[1].l_mat[1][3] - 375.0f) > 0.5f || fabsf(pb[2].l_mat[1][3] - 200.0f) > 0.5f) bad |= 1024;
    // a part a hundred metres off
    tall = b;
    tall.moved[2] = true, tall.t[2][2] = -133000.0f;
    static u8 other[2048];
    Out far(other, sizeof other);
    writePose(far, tall);
    In back(other, far.n);
    static Pose got;
    if (!readPose(back, got) || back.n != far.n || got.t[2][2] != -133000.0f) bad |= 8192;
    // in the boat: where it is, turned as it is
    static u8 memC[sizeof(cModel)] __attribute__((aligned(16)));
    memset(memC, 0, sizeof memC);
    cModel* ship = (cModel*) memC;
    PSMTXRotRad(ship->mat, 'y', 1.57079633f);
    Vec place = {1000.0f, 50.0f, -2000.0f};
    TransMatrix(ship->mat, &place);
    tall = b;
    tall.pos[0] = tall.pos[1] = 0.0f, tall.pos[2] = 1400.0f;
    wearPose(m[1], tall, kParts, ship);
    if (fabsf(m[1]->pos.x - 2400.0f) > 0.5f || fabsf(m[1]->pos.z + 2000.0f) > 0.5f || fabsf(m[1]->mat[0][2] - 1.0f) > 0.001f) bad |= 2048;
    if (re4_look_selftest()) bad |= 4096;
    {  // the vote for a cutscene's end
        u8 m = 0;
        if (re4_net_vote(1, 0, 5, 1, &m, 1) || m != 1) bad |= 1 << 23;
        if (re4_net_vote(1, 1, 6, 1, &m, 1) || m != 3) bad |= 1 << 23;   // he does not want it yet
        if (re4_net_vote(1, 0, 7, 1, &m, 3) != 1) bad |= 1 << 23;          // now he does
        if (re4_net_vote(1, 0, 8, 1, &m, 0) || re4_net_vote(1, 0, 61, 1, &m, 0) != 1) bad |= 1 << 24;  // he sees none
        if (re4_net_vote(1, 0, 8, 0, &m, 0) != 1) bad |= 1 << 24;          // nor is he near
        if (re4_net_vote(0, 0, 0, 1, &m, 3) || m) bad |= 1 << 24;
    }
    {  // the room before the game: nothing starts before one is ready; then his word starts this one too
        gReady = gStarts = 0, gHisStart = false;
        lobby(kSayReady | kSayStart, false, 1000);
        if (gStarts.load() || !gHisReady.load() || re4_title_going()) bad |= 1 << 20;
        lobby(kSayReady, false, 1000);
        re4_net_command(39);
        lobby(kSayReady, false, 1000);
        if (gStarts.load() || re4_title_going()) bad |= 1 << 20;
        lobby(kSayReady | kSayStart, false, 2000);
        if (!gStarts.load() || re4_title_going() != 2) bad |= 1 << 21;
        lobby(kSayReady | kSayStart, false, 80000);
        if (!gStarts.load()) bad |= 1 << 21;
        lobby(kSayReady | kSayStart, false, 92001);  // still at the title: given up
        if (gStarts.load() || gReady.load() || re4_title_going()) bad |= 1 << 22;
        re4_net_command(36);
        re4_net_command(38);
        lobby(0, false, 100000);
        if (re4_title_going() != 1) bad |= 1 << 22;
        lobby(kSayPlays, true, 100001);  // in the game
        if (re4_title_going() || gReady.load() || gStarts.load()) bad |= 1 << 22;
        lobby(0, false, 100002);
    }
    buf[18] = 255;  // more parts than there is room for
    In many(buf, o.n);
    if (readPose(many, b)) bad |= 16;
    const uint32_t nan = 0x7FC00000u;
    memcpy(buf, &nan, 4);
    buf[18] = 5;
    In no(buf, o.n);
    if (readPose(no, b)) bad |= 32;
    // he walks 3 m a second, his words thirty a second come late by up to 70 ms and in bursts: shown at an even pace
    {
        static ShownOne s;
        const s64 was = gNow;
        gClockKnown = false;
        s.start();
        int next = 0;
        float before = 0.0f, least = 1e9f, most = 0.0f;
        for (int f = 0; f < 600; f++) {
            gNow = 1000000 + f * 100 / 3;
            for (; next < 600; next++) {
                const s64 sent = 70000 + next * 100 / 3;  // (past the stamp's 65536)
                const s64 due = sent + 930000 + 5 + ((next / 4 * 37) % 8) * 10;
                if (due > gNow) break;
                b = a;
                b.pos[0] = (float) (sent - 70000) * 3.0f;
                s.come(b, heardAt((u16) sent));
            }
            s.step();
            if (f > 150) {
                const float d = s.now.pos[0] - before;
                least = d < least ? d : least, most = d > most ? d : most;
            }
            before = s.now.pos[0];
        }
        re4_log("  netplay: 100 mm a frame shown as %.0f..%.0f, %.0f ms behind", (double) least, (double) most,
                (double) (gLate + s.apart));
        if (least < 60.0f || most > 140.0f) bad |= 64;
        if (gLate + s.apart > 170.0f) bad |= 128;
        // a leap (a door) is not walked
        s.start();
        s.come(a, 1000), b = a, b.pos[0] += 9000.0f, s.come(b, 1033);
        for (int f = 0; f < 60; f++) {
            gNow += 33;
            s.step();
            if (fabsf(s.now.pos[0] - a.pos[0]) > 0.1f && fabsf(s.now.pos[0] - b.pos[0]) > 0.1f) bad |= 64;
        }
        if (fabsf(s.now.pos[0] - b.pos[0]) > 0.1f) bad |= 128;
        gClockKnown = false;
        gNow = was;
        gDry = gShownSteps = 0;
    }
    // any bytes at all (outside a room): nothing but a refusal
    unsigned seed = 1;
    for (int n = 0; n < 20000; n++) {
        const int size = 1 + (int) ((seed = seed * 1103515245u + 12345u) >> 16) % (int) sizeof buf;
        for (int i = 0; i < size && (n % 8 == 0 || i < 40); i++) buf[i] = (u8) ((seed = seed * 1103515245u + 12345u) >> 16);
        buf[0] = (u8) (1 + n % 11);
        message(buf, size);
        if (gOther.any && gOther.body.any && (gOther.body.now.parts < 1 || gOther.body.now.parts > kParts)) bad |= 256;
        gOther.body.step();
    }
    gOther = Other();
    gTo.any = false;
    return bad;
}

}  // extern "C"
