// The hands and the gun before the chest, first HUNK's (DevJunior, 25.12.2026, picture 131164: "la de la tmp, la mano se mete en el torso"; then
// "sí por favor para hunk" for the shotgun, where hand and gun were in the vest). The packs' carries (move.dat 0xE0 + k the TMP's,
// 0x2C + k and 0x98 + k the shotguns'; runtime/locomotion.cpp heavyUpper) were made for Leon's slim chest; HUNK wears a vest with
// pouches. Compiled with the game's flags into libre4_main.
//
// After the pose of the frame is made (patch 0940's place in cPlayer::move, before the parts' world matrices) both hands go kRoom mm
// (up and ahead of the chest) further, turned as they were, so that the gun lies in them as before; each arm bends anew (two bones),
// with the TMP the left elbow about the line from the shoulder to the hand, out past the pouch at his side. From one movement to the
// next over a few frames. The numbers were measured against the skin "Commander" and, for the shotgun, a long modded gun
// (port/docs/whole-program-status.md, 25.12.2026 (16) and (17)).
//
// Leon too since 28.12.2026, with the TMP only ("le atraviesa el cuerpo el codo", pictures of the skin "Leon R.P.D."): his left
// elbow went 100 mm into the vest; with kLeon it is at most 13 mm in, the cloth's own folds (measured on that skin, all four
// movements). The shotguns' carries keep clear of him.
#include "types.h"
#include "global.h"
#include "player.h"
#include "model.h"

#include <math.h>
#include <string.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" int re4_plays_hunk(void);         // cheats.cpp
extern "C" float re4_move_carried(int* kind, int* move);  // locomotion.cpp
extern cPlayer* pPL;

namespace {

struct Room {
    f32 up, ahead;  // mm
    f32 out;        // radians: the left elbow
};
const Room kRoom[2][4] = {  // standing, walk, jog, back step
    {{0.0f, 70.0f, 0.96f}, {0.0f, 70.0f, 0.96f}, {0.0f, 70.0f, 0.96f}, {0.0f, 70.0f, 0.96f}},       // the TMP
    {{0.0f, 70.0f, 0.0f}, {30.0f, 110.0f, 0.0f}, {0.0f, 50.0f, 0.0f}, {60.0f, 150.0f, 0.0f}}};  // the shotguns
const Room kLeon[2] = {{0.0f, 45.0f, 0.8f}, {0.0f, 0.0f, 0.0f}};  // the TMP, the shotguns; every movement
const int kArm[2][4] = {{7, 8, 9, 10}, {13, 14, 15, 16}};  // upper arm, forearm, its turning half, hand
const int kChest = 2;
const f32 kStep[3] = {150.0f / 8.0f, 150.0f / 8.0f, 0.96f / 6.0f};  // at most a frame
f32 gNow[3];  // up, ahead, out as they are

// `now` a step towards `to`
void nearer(f32* now, f32 to, f32 step)
{
    const f32 d = to - *now;
    *now = d > step ? *now + step : d < -step ? *now - step : to;
}

Vec add(const Vec& a, const Vec& b, f32 s = 1.0f)
{
    Vec r = {a.x + b.x * s, a.y + b.y * s, a.z + b.z * s};
    return r;
}
f32 dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
f32 len(const Vec& a) { return sqrtf(dot(a, a)); }
Vec unit(const Vec& a)
{
    const Vec none = {0.0f, 0.0f, 0.0f};
    const f32 l = len(a);
    return l > 0.0001f ? add(none, a, 1.0f / l) : none;
}
Vec cross(const Vec& a, const Vec& b)
{
    Vec r = {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    return r;
}
Vec place(const Mtx m)
{
    Vec r = {m[0][3], m[1][3], m[2][3]};
    return r;
}

// m's turn (its place left alone) after the shortest turn from a to b
void turned(const Mtx m, const Vec& a, const Vec& b, Mtx out)
{
    const Vec u = unit(a), w = unit(b), v = cross(u, w);
    const f32 c = dot(u, w), k = 1.0f / (1.0f + (c < -0.99f ? -0.99f : c));
    const f32 r[3][3] = {{c + k * v.x * v.x, k * v.x * v.y - v.z, k * v.x * v.z + v.y},
                         {k * v.x * v.y + v.z, c + k * v.y * v.y, k * v.y * v.z - v.x},
                         {k * v.x * v.z - v.y, k * v.y * v.z + v.x, c + k * v.z * v.z}};
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            out[i][j] = r[i][0] * m[0][j] + r[i][1] * m[1][j] + r[i][2] * m[2][j];
        }
        out[i][3] = 0.0f;
    }
}

// The part's own matrix so that its world turn is `world` under a parent turned as `parent`; its offset stays
void setTurn(cParts* p, const Mtx parent, const Mtx world)
{
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            p->l_mat[i][j] = parent[0][i] * world[0][j] + parent[1][i] * world[1][j] + parent[2][i] * world[2][j];
        }
    }
}

// One arm, its parts' world matrices made: the hand by `by`, the elbow turned by `out`; false: no arm to bend
bool bend(cParts* const* p, const Mtx shoulder, const Vec& by, f32 out)
{
    const Vec s = place(p[0]->mat), e0 = place(p[1]->mat), h0 = place(p[3]->mat);
    const f32 l1 = len(add(e0, s, -1.0f)), l2 = len(add(h0, e0, -1.0f));
    if (l1 < 1.0f || l2 < 1.0f) {
        return false;
    }
    const Vec way = add(add(h0, by), s, -1.0f), d = unit(way);
    f32 n = len(way);
    n = n > (l1 + l2) * 0.995f ? (l1 + l2) * 0.995f : n;
    const Vec up = add(e0, s, -1.0f);
    Vec side = unit(add(up, d, -dot(up, d)));
    if (n < 1.0f || len(side) < 0.5f) {
        return false;  // a straight arm: no elbow to tell
    }
    side = add(add(side, side, cosf(out) - 1.0f), cross(d, side), sinf(out));
    const f32 along = (l1 * l1 - l2 * l2 + n * n) / (2.0f * n), high = l1 * l1 - along * along;
    const Vec e = add(add(s, d, along), side, high > 0.0f ? sqrtf(high) : 0.0f), h = add(s, d, n);
    Mtx upper, fore, half;
    turned(p[0]->mat, up, add(e, s, -1.0f), upper);
    turned(p[1]->mat, add(h0, e0, -1.0f), add(h, e, -1.0f), fore);
    turned(p[2]->mat, add(h0, e0, -1.0f), add(h, e, -1.0f), half);
    setTurn(p[0], shoulder, upper);
    setTurn(p[1], upper, fore);
    setTurn(p[2], fore, half);
    setTurn(p[3], half, p[3]->mat);
    return true;
}

}  // namespace

extern "C" {

// codec_call.cpp re4_codec_arm (patch 0940), every frame before the hand goes to the ear
void re4_carry_room(cPlayer* pl)
{
    int kind = 0, move = 0;
    const bool hunk = re4_plays_hunk() != 0;
    const f32 w = pl && pl == pPL ? re4_move_carried(&kind, &move) : 0.0f;
    const Room& room = hunk ? kRoom[kind == 1][move >= 0 && move < 4 ? move : 0] : kLeon[kind == 1];
    nearer(&gNow[0], room.up * w, kStep[0]);
    nearer(&gNow[1], room.ahead * w, kStep[1]);
    nearer(&gNow[2], room.out * w, kStep[2]);
    if ((gNow[0] <= 0.0f && gNow[1] <= 0.0f && gNow[2] <= 0.0f) || !pl || !pl->pList) {
        return;
    }
    cParts* const chest = pl->getPartsPtr(kChest);
    cParts* arm[2][4];
    for (int a = 0; a < 2; a++) {
        for (int i = 0; i < 4; i++) {
            arm[a][i] = pl->getPartsPtr(kArm[a][i]);
            if (!arm[a][i]) {
                return;
            }
        }
    }
    if (!chest || !arm[0][0]->pParent || !arm[1][0]->pParent) {
        return;
    }
    pl->partsWorldCalc();  // this frame's pose (the game computes it again after us)
    Vec by;
    by.x = chest->mat[0][1] * gNow[0] + chest->mat[0][2] * gNow[1];
    by.y = chest->mat[1][1] * gNow[0] + chest->mat[1][2] * gNow[1];
    by.z = chest->mat[2][1] * gNow[0] + chest->mat[2][2] * gNow[1];
    const bool right = bend(arm[0], arm[0][0]->pParent->mat, by, 0.0f);
    const bool left = bend(arm[1], arm[1][0]->pParent->mat, by, gNow[2]);
    static int said;
    if (w > 0.0f && !(said & (1 << kind))) {
        said |= 1 << kind;
        re4_log("move: the %s before %s vest: the hands up to %.0f mm further ahead%s%s", kind ? "shotgun" : "TMP",
                hunk ? "HUNK's" : "Leon's", (double) room.ahead, right ? "" : " (NOT the right one)", left ? "" : " (NOT the left one)");
    }
}

// runtime-test: 0 right: the hand goes where it should, turned as before, the bones as long as before
int re4_carry_room_test(void)
{
    alignas(16) static u8 mem[5 * sizeof(cParts)];
    memset(mem, 0, sizeof(mem));
    cParts* const all = (cParts*) mem;
    static const f32 kOffset[5][3] = {{10, 1300, 5}, {-130, 45, 0}, {-262, 0, 0}, {-154, 0, 0}, {-114, 0, 0}};
    static const f32 kTurn[5] = {0.2f, 0.9f, -1.3f, 0.1f, 0.4f};
    cParts* p[4];
    int bad = 0;
    for (int i = 0; i < 5; i++) {
        PSMTXRotRad(all[i].l_mat, i % 2 ? 'y' : 'z', kTurn[i]);
        for (int k = 0; k < 3; k++) {
            all[i].l_mat[k][3] = kOffset[i][k];
        }
        if (i) {
            p[i - 1] = &all[i];
        }
    }
    const auto world = [&]() {
        for (int i = 0; i < 5; i++) {
            if (i) {
                PSMTXConcat(all[i - 1].mat, all[i].l_mat, all[i].mat);
            } else {
                PSMTXCopy(all[0].l_mat, all[0].mat);
            }
        }
    };
    for (int k = 0; k < 2; k++) {
        world();
        Mtx hand, chest;
        PSMTXCopy(p[3]->mat, hand);
        PSMTXCopy(all[0].mat, chest);
        const Vec by = {5.0f, -20.0f, 70.0f}, want = add(place(hand), by);
        bad |= bend(p, chest, by, k ? 0.96f : 0.0f) ? 0 : 1;
        world();
        bad |= len(add(place(p[3]->mat), want, -1.0f)) > 0.5f ? 2 : 0;
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                bad |= fabsf(p[3]->mat[i][j] - hand[i][j]) > 0.001f ? 4 : 0;
            }
            bad |= fabsf(p[i + 1]->l_mat[0][3] - kOffset[i + 2][0]) > 0.001f ? 8 : 0;
        }
    }
    // from one movement's room to another's: no jump, and there in the end
    f32 now = 0.0f;
    for (int i = 0; i < 8; i++) {
        const f32 was = now;
        nearer(&now, kRoom[1][3].ahead, kStep[1]);
        bad |= now < was || now - was > kStep[1] + 0.001f ? 16 : 0;
    }
    bad |= fabsf(now - kRoom[1][3].ahead) > 0.01f ? 32 : 0;
    re4_log("move: the arms round the vest: %s (0x%x)", bad ? "WRONG" : "right", (unsigned) bad);
    return bad;
}

}  // extern "C"
