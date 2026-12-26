// Leon aims, shoots and moves lying on his back after a dive (DevJunior, 23.12.2026: "nueva mejora a Leon, el sistema de
// apuntado y movimiento cuando este hace las volteretas de re6"). Compiled with the game's flags into libre4_main.
//
// RE6's dives (runtime/dodge.cpp) all end in one pose: on his back, his feet the way he faces. With the aim key held he
// now stays there instead of getting up. The game's own aim runs (routine 0/6: the laser or crosshair, the shots, the
// reload, the turns with the right stick), nothing of it changes; only his body is drawn lying: the pack's fists.dat
// "la_aim", pushing himself along the floor under the stick "la_f" / "la_b" / "la_l" / "la_r" ("_ar" for a long gun;
// port/tools/re6_moves_pack.py --ground). Once a frame, right before his last matrices (re4_move_lean, patch 0977):
//  - the pose the game's aim made this frame tells how the gun points and where the left hand holds it;
//  - the lying clip's turns take its place on the trunk, the head, the arms and the legs;
//  - the trunk is turned until the gun points as the aim's does, the right hand takes the aim's turn, the left arm
//    reaches for its hold on the gun: the shots, the laser and each weapon's grip are the game's.
// While he reloads the arms are the reload's own, on the lying trunk.
//
// (DevJunior, 23.12.2026, video 130410: "falto la mira", "no puedo usar esa camara comodamente como re6") The game took him for fallen
// (his waist under 500 mm) and changed to its fall camera, which stands still and only looks at him: patch 1005 keeps the
// shoulder camera now. While he lies it is low behind his head, over the right shoulder, and looks where the gun points
// (re4_lie_camera). The laser and the crosshair start at the gun as it is drawn, on the floor, not where a standing Leon would
// hold it (patch 1012, re4_lie_sight). He begins level, whatever the camera looked at in the dive.
// In and out of it the pose is blended over kBlend frames from the one drawn last. Without the clips in the pack, with a
// rifle, a launcher or a grenade in hand he gets up as before.
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "pl_wep.h"
#include "model.h"
#include "motion.h"
#include "atari.h"
#include "cam_ctrl.h"
#include "cam_qfps.h"

#include <math.h>
#include <string.h>

extern GLOBAL_WK* pG;
extern cPlayer* pPL;

extern "C" void re4_log(const char* fmt, ...);
extern "C" void* re4_fists_clip(const char* name, unsigned* last, unsigned* safe, unsigned* cancel);  // runtime/fists.cpp
extern "C" int re4_fists_long_gun(void);  // runtime/locomotion.cpp
extern "C" int re4_aim_moving(float* x, float* y);  // runtime/free_move.cpp
extern "C" float re4_lie_pace(void);
extern "C" int re4_free_cam_yaw(float* yaw);

#include <stdio.h>
#include <stdlib.h>

extern "C" int re4_move_bends(void);     // runtime/locomotion.cpp
extern "C" int re4_plays_as_leon(void);  // runtime/cheats.cpp: Leon, or HUNK in the story (his skeleton and motions)
namespace {

const int kParts = 0x1A;          // the trunk, head, arms, legs (0 the hips .. 0x19 the toes)
const int kMaxParts = 160;
const int kBlend = 8;             // frames
const f32 kMostBend = 1.0f;       // radians the trunk may be turned for the aim
const f32 kLoinShare = 0.2f, kChestShare = 0.2f;  // of the gun's way to the aim in the loins, of the rest in the chest
const f32 kOverKnee = 560.0f;     // mm: the hand with the gun over the floor at least, clear of the raised knee
const f32 kHeadUp = 0.8f;         // of the head's way back to look along the gun
const f32 kStart = 0.04f;         // the aim's rise as he lands (m3r: 1 is 90 degrees)
// the camera against his feet's frame (x to his left, z ahead): what it turns round, how far behind it and ahead it looks
const Vec kPivot = {-330.0f, 640.0f, -350.0f};
const f32 kBehind = 1500.0f, kAhead = 2600.0f, kLowest = 230.0f, kFov = 48.0f;
const f32 kCamDown = -0.6f, kCamUp = 1.0f;  // radians
const f32 kCamIn = 0.16f, kCamOut = 0.12f;  // a frame
f32 gCamW, gPitch;                // the lying camera's share; the gun's rise, eased
f32 gTurn;                        // radians he still turns to where the camera looked
bool gLevel;                      // the aim's start is still to be levelled
int gSight = -1;                  // the sight asked for this frame (patch 1012): draw | noCalc << 1
const f32 kAimEase = 0.2f;

bool gOn;                         // lying and aiming
int gFade;                        // frames left of the blend from gFrom (in or out)
int gWait;                        // frames since he lies without the aim's routine
f32 gAimW, gArmW;                 // the trunk's turn to the aim; the arms on the gun (0: the reload's)
void* gMot;
MOTION_INFO gWork;
HERMITE_KEY gHist[kMaxParts][6];
alignas(16) u8 gSave[kMaxParts * sizeof(cParts)];
Mtx gPose[kParts];                // the clip's local matrices
Quaternion gShown[kParts], gFrom[kParts];
Vec gShownHip, gFromHip;
bool gHave;                       // gShown is this or the last frame's
unsigned gTimes, gSaid;
f32 gProbeOff, gProbeHand;        // re4_lie_probe

Vec v3(f32 x, f32 y, f32 z)
{
    Vec v = {x, y, z};
    return v;
}
Vec sub(const Vec& a, const Vec& b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
Vec add(const Vec& a, const Vec& b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
Vec mul(const Vec& a, f32 k) { return v3(a.x * k, a.y * k, a.z * k); }
f32 dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
f32 len(const Vec& a) { return sqrtf(dot(a, a)); }
Vec unit(const Vec& a)
{
    const f32 l = len(a);
    return l > 1e-6f ? mul(a, 1.0f / l) : v3(0.0f, 0.0f, 1.0f);
}

Quaternion turnOf(const Mtx m)
{
    // the columns without their scale
    Mtx r;
    for (int c = 0; c < 3; c++) {
        const Vec v = unit(v3(m[0][c], m[1][c], m[2][c]));
        r[0][c] = v.x, r[1][c] = v.y, r[2][c] = v.z;
        r[c][3] = 0.0f;
    }
    Quaternion q;
    C_QUATMtx(&q, r);
    return q;
}
Quaternion times(const Quaternion& a, const Quaternion& b)
{
    Quaternion q;
    q.w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z;
    q.x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y;
    q.y = a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x;
    q.z = a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w;
    return q;
}
Quaternion back(const Quaternion& a)
{
    Quaternion q = {-a.x, -a.y, -a.z, a.w};
    return q;
}
Vec turned(const Quaternion& q, const Vec& v)
{
    const Quaternion p = {v.x, v.y, v.z, 0.0f};
    const Quaternion r = times(times(q, p), back(q));
    return v3(r.x, r.y, r.z);
}
Quaternion mix(const Quaternion& a, const Quaternion& b, f32 t)
{
    Quaternion q;
    C_QUATSlerp(&a, &b, &q, t);
    return q;
}
// the turn that takes direction a to b, at most `most` radians of it times `share`
Quaternion between(const Vec& a, const Vec& b, f32 share, f32 most)
{
    const Vec u = unit(a), v = unit(b);
    f32 c = dot(u, v);
    c = c > 1.0f ? 1.0f : c < -1.0f ? -1.0f : c;
    f32 ang = acosf(c);
    const Vec ax = v3(u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x);
    Quaternion q = {0.0f, 0.0f, 0.0f, 1.0f};
    if (len(ax) < 1e-5f) {
        return q;
    }
    ang = (ang > most ? most : ang) * share;
    const Vec n = mul(unit(ax), sinf(ang * 0.5f));
    q.x = n.x, q.y = n.y, q.z = n.z, q.w = cosf(ang * 0.5f);
    return q;
}

void setLocal(cParts* p, const Quaternion& q)
{
    Vec t = v3(p->l_mat[0][3], p->l_mat[1][3], p->l_mat[2][3]);
    Quaternion c = q;
    PSMTXQuat(p->l_mat, &c);
    TransMatrix(p->l_mat, &t);
    ScaleMatrix(p->l_mat, &p->scale);
}
// `p` turned by `q` (a turn in the world), the model's matrices made anew
void turnBy(cPlayer* pl, cParts* p, const Quaternion& q)
{
    const Quaternion up = turnOf(p->pParent->mat);
    setLocal(p, times(times(back(up), times(q, up)), turnOf(p->l_mat)));
    pl->partsWorldCalc();
}
void worldTurn(cPlayer* pl, cParts* p, const Quaternion& want, f32 w)
{
    setLocal(p, mix(turnOf(p->l_mat), times(back(turnOf(p->pParent->mat)), want), w));
    pl->partsWorldCalc();
}
// the arm (upper, fore, hand) with its hand at `at`, the elbow staying on its side
void reach(cPlayer* pl, cParts* u, cParts* f, cParts* h, const Vec& at, f32 w)
{
    const Vec s = u->world;
    const f32 a = len(sub(f->world, s)), b = len(sub(h->world, f->world));
    const Vec way = sub(at, s);
    f32 d = len(way);
    if (a < 1.0f || b < 1.0f || d < 1.0f) {
        return;
    }
    const f32 most = a + b - 1.0f, least = fabsf(a - b) + 1.0f;
    d = d > most ? most : d < least ? least : d;
    const Vec dir = unit(way);
    const f32 along = (a * a - b * b + d * d) / (2.0f * d);
    const f32 off = a * a - along * along;
    Vec side = sub(f->world, s);
    side = unit(sub(side, mul(dir, dot(side, dir))));
    const Vec elbow = add(add(s, mul(dir, along)), mul(side, off > 0.0f ? sqrtf(off) : 0.0f));
    turnBy(pl, u, between(sub(f->world, s), sub(elbow, s), w, 3.2f));
    turnBy(pl, f, between(sub(h->world, f->world), sub(add(s, mul(dir, d)), f->world), w, 3.2f));
}

bool weaponLies()
{
    const int no = pG ? pG->weapon_no : 0;
    // the handguns, the magnums, the shotguns, the TMP; not the rifles (their scope), the launchers, what is thrown
    return (no >= 1 && no <= 8) || no == 0xB || no == 0xF || no == 0x11 || no == 0x21 || no == 0x26;
}

void* clip(const char* name)
{
    char full[16];
    unsigned last, safe, cancel;
    strncpy(full, name, 11);
    full[11] = 0;
    if (re4_fists_long_gun() || (pG && pG->weapon_no == 0x21)) {
        strcat(full, "_ar");
    }
    return re4_fists_clip(full, &last, &safe, &cancel);
}

// The clip for what he does now, one frame of it, as local matrices
bool pose(cPlayer* pl)
{
    f32 x = 0.0f, y = 0.0f;
    const char* name = "la_aim";
    f32 speed = 1.0f;
    if (gOn && re4_aim_moving(&x, &y)) {
        name = fabsf(y) >= fabsf(x) ? (y > 0.0f ? "la_f" : "la_b") : x > 0.0f ? "la_r" : "la_l";
        const f32 m = sqrtf(x * x + y * y);
        // as fast as he goes over the floor (free_move.cpp re4_lie_pace), so that he pushes himself and does not slide
        speed = (m < 0.4f ? 0.4f : m > 1.0f ? 1.0f : m) * re4_lie_pace();
    }
    void* mot = clip(name);
    if (!mot) {
        return false;
    }
    int n = 0;
    for (cParts* p = pl->pList; p; p = p->pList) {
        if (++n > kMaxParts) {
            return false;
        }
    }
    if (n < kParts) {
        return false;
    }
    int i = 0;
    for (cParts* p = pl->pList; p; p = p->pList, i++) {
        memcpy(gSave + i * sizeof(cParts), (void*) p, sizeof(cParts));
    }
    Mtx model;
    PSMTXCopy(pl->mat, model);
    const Vec at = pl->pos, ang = pl->ang;
    if (mot != gMot) {
        if (gMot && gOn && gHave && gFade <= 0) {  // from one clip to the next
            memcpy(gFrom, gShown, sizeof gFrom);
            gFromHip = gShownHip;
            gFade = kBlend;
        }
        memset(&gWork, 0, sizeof gWork);
        gWork.Mot_flag = 0x20000000 | 0x10000000;  // the player's own blend motion and IK stay (move_aim_legs.cpp)
        MotionSetCore(pl, &gWork, mot, 0, 0, 4, 0);
        gWork.Mot_flag |= 0x40000000;  // MotionMoveCore: leave the model's matrix alone
        memset(gHist, 0, sizeof gHist);
        gMot = mot;
    }
    i = 0;
    for (cParts* p = pl->pList; p; p = p->pList, i++) {
        memcpy(p->motParts.hist, gHist[i], sizeof gHist[i]);
    }
    gWork.Hokan_cnt = 0;
    gWork.Seq_speed = speed;
    MotionMoveCore(pl, &gWork, 0);
    MotionSequenceCtrl(&gWork);
    pl->partsMatCalc();
    for (i = 0; i < kParts; i++) {
        PSMTXCopy(pl->getPartsPtr(i)->l_mat, gPose[i]);
    }
    i = 0;
    for (cParts* p = pl->pList; p; p = p->pList, i++) {
        memcpy(gHist[i], p->motParts.hist, sizeof gHist[i]);
        memcpy((void*) p, gSave + i * sizeof(cParts), sizeof(cParts));
    }
    PSMTXCopy(model, pl->mat);
    pl->pos = at;
    pl->ang = ang;
    return true;
}

bool isArm(int i)
{
    return i >= 6 && i <= 0x10;
}

void note(cPlayer* pl)
{
    gHave = false;
    int n = 0;
    for (cParts* p = pl->pList; p; p = p->pList) {
        n++;
    }
    if (n < kParts) {
        return;  // (the runtime test's bare player)
    }
    for (int i = 0; i < kParts; i++) {
        gShown[i] = turnOf(pl->getPartsPtr(i)->l_mat);
    }
    const Mtx& m = pl->getPartsPtr(0)->l_mat;
    gShownHip = v3(m[0][3], m[1][3], m[2][3]);
    gHave = true;
}

// The pose drawn last blended away
void fade(cPlayer* pl)
{
    if (gFade <= 0) {
        return;
    }
    f32 t = (f32) gFade / (f32) (kBlend + 1);
    t = t * t * (3.0f - 2.0f * t);
    for (int i = 0; i < kParts; i++) {
        cParts* p = pl->getPartsPtr(i);
        setLocal(p, mix(turnOf(p->l_mat), gFrom[i], t));
    }
    cParts* hips = pl->getPartsPtr(0);
    hips->l_mat[0][3] += (gFromHip.x - hips->l_mat[0][3]) * t;
    hips->l_mat[1][3] += (gFromHip.y - hips->l_mat[1][3]) * t;
    hips->l_mat[2][3] += (gFromHip.z - hips->l_mat[2][3]) * t;
    gFade--;
}

// (DevJunior, 26.12.2026, picture 131208: HUNK standing in r103 with his chest beside his hips and bent over, the TMP in hand,
// half a minute after an aim from the floor) A guard over the plain stand, walk, run and aim: the way from the hips to the
// neck, in the model's space. No motion there leans further than kBent (the TMP aimed steeply down: about 45 degrees). Longer
// than kBentFrames past it a layer is stuck: the trunk goes back to the turns it had upright, over kBentFrames, for as long
// as it lasts, the blend motion and a turn left on the root are dropped, and the log says what he was doing
const f32 kBent = 0.59f, kUpright = 0.82f;  // cosines: 54 and 35 degrees
const int kBentFrames = 5, kTrunk = 5;
Quaternion gGood[kTrunk];
bool gGoodHas;
int gBentFor, gBentSaid;
f32 gStraight;

f32 trunkUp(cPlayer* pl)
{
    Mtx m;
    PSMTXCopy(pl->getPartsPtr(0)->l_mat, m);
    const Vec from = v3(m[0][3], m[1][3], m[2][3]);
    for (int i = 1; i <= 3; i++) {
        PSMTXConcat(m, pl->getPartsPtr(i)->l_mat, m);
    }
    const Vec way = sub(v3(m[0][3], m[1][3], m[2][3]), from);
    const f32 l = len(way);
    return l > 1.0f ? way.y / l : 1.0f;
}

// `plain`: a routine that keeps him on his feet. true: the trunk was put right this frame
bool straighten(cPlayer* pl, bool plain)
{
    if (!plain) {
        gBentFor = 0;
        gStraight = 0.0f;
        return false;
    }
    const f32 up = trunkUp(pl);
    if (up >= kBent) {
        if (up > kUpright && gStraight <= 0.0f) {
            for (int i = 0; i < kTrunk; i++) {
                gGood[i] = turnOf(pl->getPartsPtr(i)->l_mat);
            }
            gGoodHas = true;
        }
        gBentFor = 0;
        gStraight -= 1.0f / (f32) kBentFrames;
    } else if (++gBentFor > kBentFrames) {
        if (gBentFor == kBentFrames + 1 && gBentSaid < 6) {
            gBentSaid++;
            const Vec& a = pl->getPartsPtr(0)->ang;
            const Vec& b = pl->getPartsPtr(1)->ang;
            re4_log("posture: his trunk %.0f degrees off upright (routine %d/%d/%d/%d, weapon %d, room r%03x): put right. "
                    "motion %p frame %.0f of %d, blend %p at %.2f, pitch %.2f, waist %.2f, root %.2f %.2f %.2f, waist part "
                    "%.2f %.2f %.2f, aims from the floor so far %u", (double) (acosf(up) * 57.29578f), (int) pl->r_no_0,
                    (int) pl->r_no_1, (int) pl->r_no_2, (int) pl->r_no_3, pG ? (int) pG->weapon_no : -1,
                    pG ? (unsigned) G_ROOM_ID : 0u, (void*) pl->Motion.pMot, (double) pl->Motion.Seq_frame,
                    (int) pl->Motion.Seq_frame_num, (void*) pl->pMotionB, pl->pMotionB ? (double) pl->pMotionB->Brate : 0.0,
                    pl->Wep ? (double) pl->Wep->pitch : 0.0, pl->Waist ? (double) (f32) *pl->Waist : 0.0, (double) a.x,
                    (double) a.y, (double) a.z, (double) b.x, (double) b.y, (double) b.z, gTimes);
        }
        if (pl->r_no_1 != 6) {
            pl->pMotionB = 0;
        }
        pl->getPartsPtr(0)->ang = v3(0.0f, 0.0f, 0.0f);
        gStraight += 1.0f / (f32) kBentFrames;
    }
    gStraight = gStraight < 0.0f ? 0.0f : gStraight > 1.0f ? 1.0f : gStraight;
    if (gStraight <= 0.0f || !gGoodHas) {
        return false;
    }
    for (int i = 0; i < kTrunk; i++) {
        cParts* q = pl->getPartsPtr(i);
        setLocal(q, mix(turnOf(q->l_mat), gGood[i], gStraight));
    }
    return true;
}

}  // namespace

extern "C" {

// The gun in his hands has a body against figures while it aims (the Punisher's: pl_handgun.cpp, atari flag 0x200; objRuger.cpp
// 100 round the gun, Leon's 200 round his hips). Standing it is out of his reach; on his back it lies over his hips,
// and EmAtCheck, right after the pose, pushed him off his own gun, which came along: about 100 mm a frame, whatever the stick
// did (DevJunior, 24.12.2026, video 130650: "sali deslizándome al apuntar desde abajo"). The aim's own steps set it again
void re4_lie_gun_apart(void* p)
{
    cPlayer* pl = (cPlayer*) p;
    if (pl && pl->Wep && pl->Wep->m_pWep) {
        ((cObjWep*) pl->Wep->m_pWep)->atari.offOba();
    }
}

// 1 while he lies and aims
int re4_lie_active(void)
{
    return gOn && pPL ? 1 : 0;
}

// runtime/dodge.cpp: whether he may stay down with the gun in hand
int re4_lie_can(void)
{
    return pG && re4_plays_as_leon() && weaponLies() && clip("la_aim") != 0 ? 1 : 0;
}

// runtime/dodge.cpp, on the floor after a dive with the aim held (`pl`'s parts as the dive's motion has them)
void re4_lie_begin(void* p)
{
    cPlayer* pl = (cPlayer*) p;
    note(pl);
    memcpy(gFrom, gShown, sizeof gFrom);
    gFromHip = gShownHip;
    gFade = kBlend;
    gOn = true;
    gMot = 0;
    gWait = 0;
    gAimW = 0.0f;
    gArmW = 1.0f;
    gLevel = true;
    gPitch = kStart * 1.5707964f;
    gTurn = 0.0f;
    f32 yaw;
    if (re4_free_cam_yaw(&yaw)) {
        gTurn = yaw - pl->ang.y;
        gTurn = atan2f(sinf(gTurn), cosf(gTurn));
    }
    gTimes++;
    if (gSaid < 8 || gTimes % 50 == 0) {
        gSaid++;
        re4_log("lying: he aims from the floor (%u, weapon %d)", gTimes, (int) pG->weapon_no);
    }
}

// runtime/dodge.cpp: up again, rolling, or something else took him: the pose blends out
void re4_lie_end(void)
{
    if (!gOn) {
        return;
    }
    gOn = false;
    if (gHave) {
        memcpy(gFrom, gShown, sizeof gFrom);
        gFromHip = gShownHip;
        gFade = kBlend;
    }
    // (26.12.2026) the floor's steep aim does not go on standing: the next aim starts level
    if (pPL && pPL->Wep) {
        m3r.reset(0.0f);
        pPL->Wep->pitch = 0.0f;
        pPL->Wep->m_CamAdjY = 0.0f;
    }
}

// runtime/dodge.cpp, each frame before the routines: 0 not lying, 1 lying and aiming, 2 the aim is over (up now)
int re4_lie_input(void* p, int aim)
{
    cPlayer* pl = (cPlayer*) p;
    if (!gOn) {
        return 0;
    }
    if (!pl || !pG || pG->Rno0 != 3 || pl->hp <= 0 || pl->r_no_0 != 0 || StaFlagChk(pG, STA_EVENT) ||
        pl->stat.check(cPlayer::F_EVENT) || pl->stat.check(cPlayer::F_CROUCH)) {
        re4_lie_end();  // hurt, held, an event
        return 0;
    }
    if (gFade > 0 && gTurn != 0.0f) {  // round to where the camera looked, over the blend
        const f32 now = gTurn / (f32) gFade;
        pl->ang.y = LIMIT_ANGLE(pl->ang.y + now);
        gTurn -= now;
    }
    if (pl->r_no_1 == 6) {
        gWait = 0;
        const bool busy = pl->r_no_2 == 2 || pl->r_no_2 == 4;  // the shot, the reload played out
        return weaponLies() && (aim || busy) ? 1 : 2;
    }
    return aim && weaponLies() && ++gWait <= 4 ? 1 : 2;
}

// runtime/free_move.cpp re4_move_lean (patch 0977, right before his last matrices). 1: he lies
int re4_lie_pose(void* p)
{
    cPlayer* pl = (cPlayer*) p;
    if (!pl || pl != pPL) {
        return 0;
    }
    if (!gOn) {
        gSight = -1;
        if (gFade > 0) {
            int n = 0;
            for (cParts* q = pl->pList; q; q = q->pList) {
                n++;
            }
            if (n >= kParts && pl->r_no_0 <= 4) {
                fade(pl);
            } else {
                gFade = 0;
            }
        } else if (pl->nParts >= kParts && re4_plays_as_leon()) {
            straighten(pl, !re4_move_bends() && pl->r_no_0 == 0 && (pl->r_no_1 <= 3 || pl->r_no_1 == 6) && pl->hp > 0 && pG && pG->Rno0 == 3 &&
                       !StaFlagChk(pG, STA_EVENT) && !pl->stat.check(cPlayer::F_EVENT) && !pl->stat.check(cPlayer::F_CROUCH));
        }
        gHave = false;
        return 0;
    }
    if (!pose(pl)) {
        gOn = false;
        gFade = 0;
        return 0;
    }
    if (gLevel && pl->r_no_1 == 6 && (pl->r_no_2 != 0 || pl->r_no_3 != 0)) {
        gLevel = false;  // (PlSetLockPitch took the camera's look down at him)
        m3r = kStart;
        if (pl->Wep) {
            pl->Wep->pitch = kStart * 1.5707964f;
            pl->Wep->m_CamAdjY = 0.0f;
        }
    }
    re4_lie_gun_apart(pl);
    // how the aim holds the gun this frame: the right hand's turn, the left one against it
    pl->partsWorldCalc();
    cParts* rh = pl->getPartsPtr(10);
    cParts* lh = pl->getPartsPtr(16);
    const Quaternion aimHand = turnOf(rh->mat);
    const Quaternion hold = times(back(aimHand), turnOf(lh->mat));
    const Vec holdAt = turned(back(aimHand), sub(lh->world, rh->world));
    for (int i = 0x11; i < kParts; i++) {
        pl->getPartsPtr(i)->motParts.flags &= ~2u;  // the standing feet's IK
    }
    const bool aims = pl->r_no_1 == 6 && (pl->r_no_2 == 1 || pl->r_no_2 == 2);
    const bool reload = pl->r_no_1 == 6 && pl->r_no_2 == 4;
    gAimW += ((aims ? 1.0f : 0.0f) - gAimW) * kAimEase;
    gArmW += ((reload ? 0.0f : 1.0f) - gArmW) * kAimEase;
    for (int i = 0; i < kParts; i++) {
        cParts* q = pl->getPartsPtr(i);
        const Quaternion c = turnOf(gPose[i]);
        setLocal(q, isArm(i) && gArmW < 0.999f ? mix(turnOf(q->l_mat), c, gArmW) : c);
    }
    cParts* hips = pl->getPartsPtr(0);
    for (int k = 0; k < 3; k++) {
        hips->l_mat[k][3] = gPose[0][k][3];
    }
    pl->partsWorldCalc();
    // the gun points along the hand's -X (the game's line of the shot, runtime/shot_laser.cpp)
    const f32 w = gAimW * gArmW;
    if (w > 0.01f) {
        const Vec line = turned(aimHand, v3(-1.0f, 0.0f, 0.0f));
        const f32 up = line.y > 1.0f ? 1.0f : line.y < -1.0f ? -1.0f : line.y;
        if (aims && gAimW > 0.5f) {
            gPitch += (asinf(up) - gPitch) * 0.35f;
        }
        auto way = [&]() { return turned(turnOf(rh->mat), v3(-1.0f, 0.0f, 0.0f)); };
        const Quaternion head = turnOf(pl->getPartsPtr(4)->mat);
        Vec hold0 = rh->world;
        turnBy(pl, pl->getPartsPtr(1), between(way(), line, w * kLoinShare, kMostBend));
        turnBy(pl, pl->getPartsPtr(2), between(way(), line, w * kChestShare, kMostBend));
        // the hand stays where the clip holds it, or over the knee: the gun turns in it, the trunk alone took it down between his legs
        if (hold0.y < pl->pos.y + kOverKnee) {
            hold0.y = pl->pos.y + kOverKnee;
        }
        reach(pl, pl->getPartsPtr(7), pl->getPartsPtr(8), rh, hold0, w);
        // the head does not go down with the trunk: half in the neck, the rest in itself
        worldTurn(pl, pl->getPartsPtr(3), mix(turnOf(pl->getPartsPtr(3)->mat),
                  times(times(head, back(turnOf(pl->getPartsPtr(4)->mat))), turnOf(pl->getPartsPtr(3)->mat)), 0.5f), w * kHeadUp);
        worldTurn(pl, pl->getPartsPtr(4), head, w * kHeadUp);
        worldTurn(pl, rh, aimHand, w);
        const Quaternion now = turnOf(rh->mat);
        reach(pl, pl->getPartsPtr(13), pl->getPartsPtr(14), lh, add(rh->world, turned(now, holdAt)), w);
        worldTurn(pl, lh, times(now, hold), w);
        static unsigned told;
        if (gAimW > 0.98f && told < 4) {
            told++;
            const Vec to = turned(turnOf(rh->mat), v3(-1.0f, 0.0f, 0.0f));
            f32 c = dot(to, line);
            c = c > 1.0f ? 1.0f : c < -1.0f ? -1.0f : c;
            gProbeOff = acosf(c) * 57.29578f;
            gProbeHand = len(sub(lh->world, add(rh->world, turned(turnOf(rh->mat), holdAt))));
            re4_log("lying: the gun %.1f degrees off the aim, the left hand %.0f mm off its hold, the hips %.0f high",
                    (double) (acosf(c) * 57.29578f), (double) len(sub(lh->world, add(rh->world, turned(turnOf(rh->mat), holdAt)))),
                    (double) (hips->world.y - pl->pos.y));
        }
    }
    fade(pl);
    note(pl);
    if (gSight >= 0 && pl->Wep && pl->Wep->m_pWep) {
        // the sight from the gun where it is drawn (cPlayer::setLaserSight's own steps)
        cObjWep* gun = pl->Wep->m_pWep;
        pl->partsWorldCalc();
        gun->partsWorldCalc();
        gun->flag.on(cObjWep::F_ON_LASER_SIGHT_D);
        gun->drawLaserSight(gSight & 1, gSight >> 1);
    }
    gSight = -1;
    return 1;
}

// Patch 1012 (cPlayer::setLaserSight, the matrices made): 1 while he lies: the sight is drawn once he does (re4_lie_pose)
int re4_lie_sight(int draw, int noCalc)
{
    if (!gOn) {
        return 0;
    }
    gSight = (draw ? 1 : 0) | (noCalc ? 2 : 0);
    return 1;
}

// runtime/follow_cam.cpp, each frame of the shoulder camera: its place, the point it may be drawn in to, what it looks at (his
// feet's frame) and its angle, blended to the lying one's. 1 while it has a share
int re4_lie_camera(Vec* cam, Vec* close, Vec* target, float* fov, int init)
{
    const f32 want = gOn ? 1.0f : 0.0f;
    gCamW = init ? want : gCamW + (want > gCamW ? kCamIn : -kCamOut);
    gCamW = gCamW > 1.0f ? 1.0f : gCamW < 0.0f || (want == 0.0f && gCamW < kCamOut * 0.5f) ? 0.0f : gCamW;
    if (gCamW <= 0.0f) {
        return 0;
    }
    const f32 p = gPitch < kCamDown ? kCamDown : gPitch > kCamUp ? kCamUp : gPitch;
    const f32 s = sinf(p), c = cosf(p);
    f32 far = kBehind;
    if (s > 0.01f && kPivot.y - s * far < kLowest) {
        far = (kPivot.y - kLowest) / s;  // looking up: nearer, not under the floor
    }
    const Vec dir = v3(0.0f, s, c);
    const f32 t = gCamW * gCamW * (3.0f - 2.0f * gCamW);
    const Vec to[3] = {sub(kPivot, mul(dir, far)), sub(kPivot, mul(dir, 120.0f)), add(kPivot, mul(dir, kAhead))};
    Vec* at[3] = {cam, close, target};
    for (int i = 0; i < 3; i++) {
        *at[i] = add(*at[i], mul(sub(to[i], *at[i]), t));
    }
    *fov += (kFov - *fov) * t;
    return 1;
}

// The lying camera against the room (DevJunior, 24.12.2026, video 130796: "el arrastrarse hace que la camara se vaya trabada"). It
// stands half a metre over the ground, 1.5 m behind him, so uneven ground met the game's test of the line to it (hitCheck) one
// frame and not the next: lying still the picture went in and out 30 mm at 15 Hz, crawling it was thrown into his head and back.
// Patch 1026, before that test: over the ground there. After it: the nearest place of the last kHold frames, reached and left
// gently, straight behind him, and over his head when near
namespace {
const int kHold = 12;            // frames
const f32 kClear = 330.0f;       // mm over the ground behind him
const f32 kMostLift = 650.0f;
const f32 kNearCam = 800.0f, kOverHead = 280.0f;
f32 gLift, gDist = -1.0f, gSeen[kHold];
int gSeenN;

// this frame's distance for the test's `hit`
f32 steady(f32 hit)
{
    gSeen[gSeenN++ % kHold] = hit;
    f32 want = hit;
    for (int i = 0; i < kHold && i < gSeenN; i++) {
        want = gSeen[i] < want ? gSeen[i] : want;
    }
    if (gDist < 0.0f) {
        gDist = hit;
        return gDist;
    }
    const f32 d = want - gDist;
    if (d < 0.0f) {
        const f32 go = d * 0.35f;
        gDist += go > -6.0f ? (d < -6.0f ? -6.0f : d) : go;
    } else {
        const f32 go = d * 0.12f;
        gDist += go > 30.0f ? 30.0f : go;
    }
    return gDist;
}
}  // namespace

// Patch 1026 (cam_qfps.cpp CameraQuasiFPS::move, before hitCheck): `frame` the camera's (Leon's), `offset` a QFPS_OFFSET
void re4_lie_cam_ground(void* frame, void* offset, int init)
{
    if (gCamW <= 0.0f || init) {
        gLift = 0.0f;
        return;
    }
    QFPS_OFFSET* o = (QFPS_OFFSET*) offset;
    f32 want = 0.0f;
    for (int i = 1; i <= 2; i++) {  // half way and at the camera
        const f32 k = 0.5f * (f32) i;
        const Vec at = add(o->m_campos[1], mul(sub(o->m_campos[0], o->m_campos[1]), k));
        Vec w;
        PSMTXMultVec(*(Mtx*) frame, (Vec*) &at, &w);
        const f32 floor = SatMgr.getFloor(&w, 0, 500.0f, 2000.0f, 0);
        if (floor > -90000.0f) {
            const f32 up = (floor + kClear - w.y) / k;
            want = up > want ? up : want;
        }
    }
    want = want > kMostLift ? kMostLift : want;
    gLift += (want - gLift) * 0.25f;
    o->m_campos[0].y += gLift * gCamW;
}

// ... and after it, `point` the CAMERA_POINT it left
void re4_lie_cam_steady(void* offset, void* point, int init)
{
    if (gCamW <= 0.0f || init) {
        gDist = -1.0f;
        gSeenN = 0;
        return;
    }
    QFPS_OFFSET* o = (QFPS_OFFSET*) offset;
    CAMERA_POINT* c = (CAMERA_POINT*) point;
    const Vec line = sub(o->m_campos[0], o->m_campos[1]);
    const f32 full = len(line);
    f32 d = steady(len(sub(c->Campos, o->m_campos[1])));
    d = d > full ? full : d;
    Vec to = add(o->m_campos[1], mul(unit(line), d));
    f32 k = 1.0f - d / kNearCam;
    k = k > 0.0f ? kOverHead * k * k * (3.0f - 2.0f * k) : 0.0f;
    to.y += k;
    c->Target.y += k * gCamW;
    c->Campos = add(c->Campos, mul(sub(to, c->Campos), gCamW));
}

// (DevJunior, 24.12.2026, video 130888: "la camara como que tiembla") lying still the picture still went to and fro 15 times a
// second, a game frame here and the next there: the filter above knows only the test's distance, not a place of Leon's or a frame
// of the camera's that does so. Two more steps, whichever it is:
// - the camera's finished place and aim in the world: the mean of this frame's and the last one's, which takes such a two-frame
//   swing out altogether (half a frame later in return);
// - his own place at rest: once it goes there and back twice, he stays put (restAt).
// Each says once a lying what swings, so that a report names it
namespace {
struct Swing {
    Vec a, b;       // the last place, the one before
    int seen, runs; // places so far; frames in a row that went back to where it was two frames ago
};

// true: `v` is back where it was two frames ago, not where it was last frame, for `least` frames in a row
bool swings(Swing* s, const Vec& v, int least, f32* width)
{
    const f32 step = len(sub(v, s->a)), back2 = len(sub(v, s->b));
    const bool now = s->seen >= 2 && step > 3.0f && back2 < step * 0.25f;
    s->runs = now ? s->runs + 1 : 0;
    s->b = s->a;
    s->a = v;
    s->seen++;
    *width = step;
    return s->runs >= least;
}

Swing gBody, gEye, gFrameAt, gFromAt, gToAt;
bool gPinned, gBodySaid, gEyeSaid;
Vec gPin;
CAMERA_POINT gRaw;
bool gRawSeen;

// his place with the stick at rest
Vec restAt(const Vec& pos, bool rest)
{
    if (!rest || (gPinned && len(sub(pos, gPin)) > 60.0f)) {  // he crawls, or something really moves him
        gPinned = false;
        memset(&gBody, 0, sizeof gBody);
        return pos;
    }
    if (gPinned) {
        return gPin;
    }
    const Vec last = gBody.a;
    f32 width;
    if (swings(&gBody, pos, 3, &width)) {
        gPinned = true;
        gPin = mul(add(pos, last), 0.5f);
        if (!gBodySaid) {
            gBodySaid = true;
            re4_log("lying: at rest his place swung %.0f mm a frame (%.0f %.0f %.0f), held", (double) width,
                    (double) (pos.x - last.x), (double) (pos.y - last.y), (double) (pos.z - last.z));
        }
        return gPin;
    }
    return pos;
}
}  // namespace

// free_move.cpp re4_player_after_routine, before his matrices are made
void re4_lie_rest(void* p)
{
    cPlayer* pl = (cPlayer*) p;
    f32 x = 0.0f, y = 0.0f;
    pl->pos = restAt(pl->pos, gOn && gFade <= 0 && re4_aim_moving(&x, &y) == 0);
}

// Patch 1026 (CameraQuasiFPS::move, the camera in the world, before the game's smoothing): `frame` and `offset` only for the log
void re4_lie_cam_still(void* frame, void* offset, void* point, int init)
{
    CAMERA_POINT* c = (CAMERA_POINT*) point;
    if (gCamW <= 0.0f || init) {
        gRawSeen = false;
        gEyeSaid = gCamW > 0.0f && gEyeSaid;
        gBodySaid = gCamW > 0.0f && gBodySaid;
        memset(&gEye, 0, sizeof gEye);
        memset(&gFrameAt, 0, sizeof gFrameAt);
        memset(&gFromAt, 0, sizeof gFromAt);
        memset(&gToAt, 0, sizeof gToAt);
        return;
    }
    const CAMERA_POINT raw = *c;
    if (frame && offset) {
        const Mtx& m = *(Mtx*) frame;
        const QFPS_OFFSET* o = (const QFPS_OFFSET*) offset;
        f32 eye, at, from, to;
        const bool sw = swings(&gEye, raw.Campos, 6, &eye);
        swings(&gFrameAt, v3(m[0][3], m[1][3], m[2][3]), 1, &at);
        swings(&gFromAt, o->m_campos[1], 1, &from);
        swings(&gToAt, o->m_campos[0], 1, &to);
        if (sw && !gEyeSaid) {
            gEyeSaid = true;
            re4_log("lying: the camera swung %.0f mm a frame, taken out (his frame %.1f, near point %.1f, far point %.1f, lift %.1f, "
                    "distance %.1f, pitch %.4f)", (double) eye, (double) at, (double) from, (double) to, (double) gLift,
                    (double) gDist, (double) gPitch);
        }
    }
    if (gRawSeen) {
        const f32 k = 0.5f * gCamW;
        c->Campos = add(raw.Campos, mul(sub(gRaw.Campos, raw.Campos), k));
        c->Target = add(raw.Target, mul(sub(gRaw.Target, raw.Target), k));
    }
    gRaw = raw;
    gRawSeen = true;
}

// The runtime test: a hit that comes and goes must not be seen, a wall must be reached, and left again. 0, else what is wrong
int re4_lie_cam_probe(void)
{
    const f32 was = gCamW;
    gCamW = 1.0f;
    QFPS_OFFSET o;
    CAMERA_POINT c;
    memset(&o, 0, sizeof o);
    memset(&c, 0, sizeof c);
    o.m_campos[0] = v3(-330.0f, 700.0f, -1850.0f);
    o.m_campos[1] = v3(-330.0f, 700.0f, -470.0f);
    re4_lie_cam_steady(&o, &c, 1);
    int bad = 0;
    f32 last = 0.0f;
    for (int k = 0; k < 220; k++) {
        const f32 hit = k < 80 ? (k & 1 ? 1380.0f : 1345.0f) : k < 120 ? 300.0f : 1380.0f;
        c.Campos = v3(-330.0f + (k & 1 ? 20.0f : 0.0f), 700.0f, -470.0f - hit);
        c.Target = v3(-330.0f, 700.0f, 2250.0f);
        re4_lie_cam_steady(&o, &c, 0);
        const f32 d = -470.0f - c.Campos.z;
        const f32 step = fabsf(d - last);
        bad |= k > 30 && k < 80 && step > 0.5f ? 1 : 0;      // still, though the test's answer jumps 35 mm
        bad |= k == 95 && d > 320.0f ? 2 : 0;                 // at the wall in half a second
        bad |= k >= 80 && k < 119 && c.Target.y < 700.0f ? 4 : 0;
        bad |= k > 120 && step > 31.0f ? 8 : 0;               // and gently back
        last = d;
    }
    bad |= last < 1370.0f ? 16 : 0;
    re4_lie_cam_steady(&o, &c, 1);
    // a place that swings two frames long (video 130888), whatever makes it: still; then on the way it follows, half a frame late
    re4_lie_cam_still(0, 0, &c, 1);
    Vec eye = v3(0.0f, 0.0f, 0.0f);
    for (int k = 0; k < 60; k++) {
        const f32 go = k < 40 ? 0.0f : 30.0f * (f32) (k - 39);
        c.Campos = v3(go, 900.0f + (k & 1 ? 7.0f : -7.0f), k & 1 ? 23.0f : -23.0f);
        c.Target = c.Campos;
        re4_lie_cam_still(0, 0, &c, 0);
        bad |= k > 2 && k < 40 && len(sub(c.Campos, eye)) > 0.5f ? 32 : 0;
        bad |= k >= 40 && fabsf(c.Campos.x - (go - 15.0f)) > 0.5f ? 64 : 0;
        eye = c.Campos;
    }
    re4_lie_cam_still(0, 0, &c, 1);
    // his own place: swinging at rest it is held within ten frames, crawling it is his again, a real push moves him
    restAt(eye, false);
    Vec at = v3(0.0f, 0.0f, 0.0f);
    for (int k = 0; k < 40; k++) {
        const Vec to = restAt(v3(500.0f + (k & 1 ? 12.0f : -12.0f), 0.0f, 0.0f), true);
        bad |= k > 10 && len(sub(to, at)) > 0.01f ? 128 : 0;
        at = to;
    }
    bad |= fabsf(restAt(v3(700.0f, 0.0f, 0.0f), true).x - 700.0f) > 0.01f ? 256 : 0;
    bad |= fabsf(restAt(v3(520.0f, 0.0f, 0.0f), false).x - 520.0f) > 0.01f ? 256 : 0;
    gBodySaid = false;
    gCamW = was;
    re4_log("  lying camera: %s (%d)", bad ? "wrong" : "steady", bad);
    return bad;
}

// The runtime test (RE4_TEST_SKELETON: "parent x y z" a line, the player's first parts): the pose on a bare skeleton under a
// made-up aim; the gun's way and the left hand's hold must be the aim's. Returns 0, else what is wrong
int re4_lie_probe(const char* path)
{
    alignas(16) static u8 mem[sizeof(cPlayer)], parts[kParts][sizeof(cParts)];
    FILE* f = fopen(path, "r");
    if (!f) {
        return 1;
    }
    cPlayer* pl = (cPlayer*) mem;
    memset(mem, 0, sizeof mem);
    memset(parts, 0, sizeof parts);
    pl->scale = pl->r_scale = v3(1.0f, 1.0f, 1.0f);
    PSMTXIdentity(pl->mat);
    PSMTXIdentity(pl->l_mat);
    pl->nParts = kParts;
    pl->pList = (cParts*) parts[0];
    for (int i = 0; i < kParts; i++) {
        cParts* p = (cParts*) parts[i];
        int parent;
        if (fscanf(f, "%d %f %f %f", &parent, &p->pos.x, &p->pos.y, &p->pos.z) != 4) {
            fclose(f);
            return 2;
        }
        p->scale = v3(1.0f, 1.0f, 1.0f);
        p->pParent = parent < 0 ? (cCoord*) pl : (cCoord*) parts[parent];
        p->pList = i + 1 < kParts ? (cParts*) parts[i + 1] : 0;
    }
    fclose(f);
    cPlayer* was = pPL;
    pPL = pl;
    pl->r_no_1 = 6;
    pl->r_no_2 = 1;
    pl->partsMatCalc();
    pl->partsWorldCalc();
    re4_lie_begin(pl);
    gProbeOff = gProbeHand = 999.0f;
    // RE4_TEST_LIE="rise file": the aim's rise (its tangent), and his parts' matrices then, to look at
    f32 rise = -0.09f;
    char out3[200] = "";
    if (const char* e = getenv("RE4_TEST_LIE")) {
        sscanf(e, "%f %199s", &rise, out3);
    }
    int bad = 0;
    f32 jump = 0.0f, hips = 0.0f;
    Vec last = pl->getPartsPtr(4)->world;
    for (int k = 0; k < 60 && !bad; k++) {
        pl->partsMatCalc();
        if (k > 0) {
            // the made-up aim: the clip's own hold on the gun, turned 12 degrees to the left and 5 down, a metre up
            for (int i = 1; i < kParts; i++) {
                setLocal(pl->getPartsPtr(i), turnOf(gPose[i]));
            }
            pl->partsWorldCalc();
            turnBy(pl, pl->pList, between(turned(turnOf(pl->getPartsPtr(10)->mat), v3(-1.0f, 0.0f, 0.0f)), v3(0.2f, rise, 1.0f), 1.0f, 3.2f));
        }
        if (!re4_lie_pose(pl)) {
            bad = 3;
            break;
        }
        pl->partsWorldCalc();
        const Vec head = pl->getPartsPtr(4)->world;
        const f32 d = len(sub(head, last));
        jump = k > 1 && d > jump ? d : jump;
        last = head;
        hips = pl->getPartsPtr(0)->world.y;
        for (int i = 0; i < kParts; i++) {
            const Vec v = pl->getPartsPtr(i)->world;
            bad |= !(fabsf(v.x) < 3000.0f && v.y > -250.0f && v.y < 2000.0f && fabsf(v.z) < 3000.0f) ? 4 : 0;
        }
    }
    const f32 rh = pl->getPartsPtr(10)->world.y, head = last.y;
    if (FILE* o = *out3 ? fopen(out3, "w") : 0) {
        for (int i = 0; i < kParts; i++) {
            const Mtx& m = pl->getPartsPtr(i)->mat;
            for (int k = 0; k < 12; k++) {
                fprintf(o, "%f%c", (double) m[k / 4][k % 4], k == 11 ? '\n' : ' ');
            }
        }
        fclose(o);
    }
    re4_lie_end();
    int out = 0;
    for (; gFade > 0 && out < 40; out++) {
        pl->partsMatCalc();
        re4_lie_pose(pl);
    }
    pl->partsWorldCalc();
    const f32 up = pl->getPartsPtr(4)->world.y;
    // the guard over his posture: a waist thrown over for three frames is left alone, one that stays is put right and,
    // once the layer lets go, his own again
    if (!bad) {
        const Quaternion over = {0.0f, 0.0f, 0.70710678f, 0.70710678f};
        gGoodHas = false, gBentFor = 0, gStraight = 0.0f;
        f32 worst = 1.0f, after = 0.0f, own = 0.0f;
        for (int k = 0; k < 60; k++) {
            pl->partsMatCalc();
            const bool thrown = (k >= 10 && k < 13) || (k >= 20 && k < 45);
            if (thrown) {
                setLocal(pl->getPartsPtr(1), over);
            }
            const bool put = straighten(pl, true);
            const f32 now = trunkUp(pl);
            bad = (k < 20 && put) || (k == 22 && now > kBent) ? 7 : bad;
            if (k >= 20 + 2 * kBentFrames && k < 45) {
                worst = now < worst ? now : worst;
            }
            after = k == 44 ? now : after;
            own = k == 59 ? (put ? -1.0f : now) : own;
        }
        re4_log("  posture: put right to %.0f degrees off upright, afterwards %.0f", (double) (acosf(worst) * 57.29578f),
                (double) (acosf(own) * 57.29578f));
        bad = bad ? bad : worst < kUpright || own < kUpright ? 8 : 0;
        gGoodHas = false, gBentFor = 0, gStraight = 0.0f, gBentSaid = 0;
    }
    pPL = was;
    gMot = 0;
    gHave = false;
    // the camera: behind him and over the floor at every rise of the gun, looking along it
    gOn = true;
    for (int k = -9; k <= 9; k++) {
        gPitch = (f32) k * 0.15f;
        Vec cam = v3(0.0f, 0.0f, 0.0f), close = cam, target = cam;
        float fov = 45.0f;
        re4_lie_camera(&cam, &close, &target, &fov, 1);
        if (cam.y < 200.0f || cam.z > close.z || target.z < 300.0f || fabsf(fov - kFov) > 0.1f) {
            re4_log("  lying: the camera at rise %.2f: %.0f %.0f %.0f", (double) gPitch, (double) cam.x, (double) cam.y, (double) cam.z);
            bad = 6;
        }
    }
    gOn = false;
    gCamW = 0.0f;
    re4_log("  lying: the gun %.2f degrees and the left hand %.0f mm off, hips %.0f, head %.0f, right hand %.0f high, most %.0f mm a "
            "frame; up again after %d frames (head %.0f): %d", (double) gProbeOff, (double) gProbeHand, (double) hips, (double) head,
            (double) rh, (double) jump, out, (double) up, bad);
    if (!bad && (gProbeOff > 2.0f || gProbeHand > 60.0f || hips > 250.0f || head > 700.0f || jump > 450.0f || out != kBlend)) {
        bad = 5;
    }
    return bad;
}

}  // extern "C"
