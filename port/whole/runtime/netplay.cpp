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
//  - Everything else that can be hit (crates, barrels, doors, windows, animals, bosses): each device plays its own, and a
//    hit counts on both.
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

#include "net_link.h"

extern "C" void re4_log(const char* fmt, ...);
extern "C" void* re4_mod_place_alloc(unsigned long size, const char* what);  // runtime/mod_place.cpp
extern "C" void re4_formats_part_loaded(const char* name, int nest, int index, const void* part, unsigned addr);
extern "C" void re4_add_frame_hook(void (*hook)(unsigned));  // runtime/pad.cpp
extern "C" void re4_partner_shot_sound(int weapon);  // runtime/ashley_gun.cpp

namespace {

const int kParts = 160;            // of one figure
const int kNumbers = 255;          // the room's list (0xFF: not in it)
const u32 kWepMax = 0x200000u;     // as RE4_MOD_WEP_MAX

// ---- a figure's pose ---------------------------------------------------------------------------------------------

struct Pose {
    float pos[3];
    float ang[3];
    int parts;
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
    for (int i = 0; i < p.parts; i += 8) {
        int bits = 0;
        for (int k = 0; k < 8 && i + k < p.parts; k++) bits |= p.moved[i + k] ? 1 << k : 0;
        o.u8_(bits);
    }
    for (int i = 0; i < p.parts; i++) {
        const float s = p.q[i][3] < 0.0f ? -kTurn : kTurn;
        for (int k = 0; k < 3; k++) o.s16_((int) lroundf(p.q[i][k] * s));
        for (int k = 0; p.moved[i] && k < 3; k++) o.s16_((int) lroundf(p.t[i][k] * kPlace));
    }
}

bool readPose(In& in, Pose& p)
{
    for (int k = 0; k < 3; k++) p.pos[k] = in.f();
    for (int k = 0; k < 3; k++) p.ang[k] = (float) in.s16_() / kAngle;
    p.parts = in.u8_();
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
        for (int k = 0; k < 3; k++) p.t[i][k] = p.moved[i] ? (float) in.s16_() / kPlace : 0.0f;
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

bool poseOf(cModel* m, Pose& out)
{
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

void wearPose(cModel* m, const Pose& p)
{
    m->pos.x = p.pos[0], m->pos.y = p.pos[1], m->pos.z = p.pos[2];
    m->ang.x = p.ang[0], m->ang.y = p.ang[1], m->ang.z = p.ang[2];
    m->matCalc();
    int n = 0;
    for (cParts* k = m->pList; k && n < p.parts; k = k->pList, n++) {
        float rest[3];
        matrixOf(p.q[n], k->l_mat);
        restOf(m, k, rest);
        for (int i = 0; i < 3; i++) {
            k->l_mat[i][3] = p.moved[n] ? p.t[n][i] : rest[i];
        }
        ScaleMatrix(k->l_mat, &k->scale);
        k->motParts.flags &= ~0x40000000u;  // (the game's own waist and neck turn: in the pose already)
    }
    m->partsWorldCalc();
    m->Motion.Pos_world = m->pos;
}

// Between two poses as they came: from the one shown when the newer came to that one, over the time the last one took.
struct Shown {
    Pose from, to, now;
    int at, length, since;  // game frames
    bool any;

    void start() { any = false; since = 0; }

    void come(const Pose& p)
    {
        const float dx = p.pos[0] - now.pos[0], dy = p.pos[1] - now.pos[1], dz = p.pos[2] - now.pos[2];
        const bool leap = !any || p.parts != now.parts || dx * dx + dy * dy + dz * dz > 3000.0f * 3000.0f;
        from = leap ? p : now;
        to = p;
        if (leap) now = p;
        length = since < 1 ? 1 : since > 8 ? 8 : since;
        at = since = 0;
        any = true;
    }

    void step()
    {
        since++;
        if (!any || at >= length) {
            return;
        }
        at++;
        if (at >= length) {
            now = to;
            return;
        }
        const float f = (float) at / (float) length;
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

// ---- what is known of the other device ---------------------------------------------------------------------------

enum Msg { kMsgLeon = 1, kMsgFoes = 2, kMsgHit = 3, kMsgDead = 4, kMsgWay = 5, kMsgTake = 6 };

enum { kTellPlays = 1, kTellBusy = 2, kTellMore = 4 };  // (more: his room has the two players' extra villagers)

struct Other {
    u8 flags;
    u16 room;
    u32 way;        // his count of changes of the room
    u32 roomTime;   // frames he has been in it
    u8 weapon, weaponType, plType;
    s16 life, lifeMax;
    u32 shots;
    int silent;     // frames since his last word
    bool any;
    Shown body;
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
};

std::atomic<Re4NetLink*> gCurrent(0);  // as the menu chose last (any thread; also while the game stands still under it)
std::atomic<bool> gBoth(false);  // gShared, for the menu
std::atomic<int> gHisRoom(0);
std::atomic<bool> gHooked(false);

Re4NetLink* gLink;               // gCurrent as this frame uses it
int gLinkIs;                     // what gLink was opened as
unsigned gSession;
Other gOther;
Foe gFoes[kNumbers];
Shown* gFoeBody;                 // [kNumbers], the mods' place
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
    int wait;
} gTo;

bool inGame() { return pG && pPL && pG->Rno0 == 3; }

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

bool isFoe(const cEm* em) { return em->id >= 0x10 && em->id <= 0x20 && em->emset_no != 0xFF; }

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

Body gLeon, gGun;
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
        gLeon.failed = 300;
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
    // lit and drawn as the player's own figure (pl_leon.cpp, event.cpp ExePacket_SetOm)
    const cBoundingBox& b = o->pModelInfo->bound;
    Vec size = b.size, ofs;
    PSVECSubtract(&b.offset, &o->pList->pos, &ofs);
    o->LightInfo.init2(2, 1, &ofs, &size, 1);
    o->be_flag |= 0x10 | 0x05000000 | 0x02000000;
    o->pFsdTbl = pl_fs_tbl;
    o->TevScaleGroup = pPL->TevScaleGroup;
    o->atari.off();
    o->setNoClip(1);
    o->setNoSuspend(1);
    o->setTrans(0);
    gLeon.obj = o;
    gLeon.model = (void*) o->pModelInfo->model_addr;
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
    return no < 4 || (u32) (no - 4) >= count || count > 0x400 || arc->ofs[no] == 0 ? 0 : PL_ARC_PTR(arc, no);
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

void showOther()
{
    const bool show = plays() && gOther.any && gOther.body.any && gOther.room == G_ROOM_ID && gOther.silent < 90 &&
                      gOther.plType == pG->pl_type;
    if (!show) {
        if (inGame()) {
            if (stands(gLeon)) gLeon.obj->setTrans(0);
            if (stands(gGun)) gGun.obj->setTrans(0);
        }
        return;
    }
    gOther.body.step();
    if (!stands(gLeon)) {
        if (gLeon.failed > 0) {
            gLeon.failed--;
            return;
        }
        if (gRoomTime < 30) {
            return;
        }
        forget(gLeon);
        makeLeon();
        if (!stands(gLeon)) {
            return;
        }
    }
    cObj* o = gLeon.obj;
    wearPose(o, gOther.body.now);
    // (his own Leon wears another number of parts than ours: a skin with more of them; the common ones move)
    o->setTrans(1);
    makeGun(gOther.weapon, gOther.weaponType);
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
    if (gOther.shots != gShotsSeen) {
        const u32 more = gOther.shots - gShotsSeen;
        gShotsSeen = gOther.shots;
        const float near2 = flat2(pPL->pos, gOther.body.now.pos);
        if (more < 8 && near2 < 25000.0f * 25000.0f) {
            re4_partner_shot_sound(gOther.weapon);
        }
    }
}

// ---- telling -----------------------------------------------------------------------------------------------------

Pose gPose;  // (large: not on the game's stack)
u8 gOut[kNetMaxData];

void tellLeon()
{
    Out o(gOut, sizeof gOut);
    const bool body = inGame() && pPL->pList && poseOf(pPL, gPose);
    o.u8_(kMsgLeon);
    o.u8_((plays() ? kTellPlays : 0) | (inGame() && StaFlagChk(pG, STA_PL_CATCHED) ? kTellBusy : 0) |
          (inGame() && gMoreIn == G_ROOM_ID ? kTellMore : 0));
    o.u16_(inGame() ? G_ROOM_ID : 0);
    o.u32_(gWay);
    o.u32_(gRoomTime);
    o.u8_(pG ? pG->weapon_no : 0);
    o.u8_(pG ? pG->weapon_type : 0);
    o.u8_(pG ? pG->pl_type : 0);
    o.s16_(pG ? pG->pl_life : 0);
    o.s16_(pG ? pG->pl_life_max : 0);
    o.u32_(pG ? pG->c_shot_cnt : 0);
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
    return em->r_no_0 != 1 || em->dmg.isDamage() ||
           (StaFlagChk(pG, STA_PL_CATCHED) && em->l_pl < 1500.0f * 1500.0f);
}

bool parasite(cEm* em) { return EM10_WK(em)->pCore || EM10_WK(em)->pParasite; }

void tellFoes()
{
    Out o(gOut, 1300);
    o.u8_(kMsgFoes);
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
            if (before > 3) {
                re4_net_send(gLink, gOut, before);
                o = Out(gOut, sizeof gOut);
                o.u8_(kMsgFoes);
                o.u16_(G_ROOM_ID);
                o.max = 1300;
                i--;
                continue;
            }
            return;
        }
    }
    if (o.n > 3) {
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
    gOther.silent = 0;
    gOther.any = true;
    if (body) {
        gOther.body.come(p);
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
        if (!readPose(in, p) || no >= kNumbers || id < 0x10 || id > 0x20) {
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
        gFoeBody[no].come(p);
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
    const bool foe = id >= 0x10 && id <= 0x20 && no != 0xFF;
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

void message(const u8* b, int n)
{
    In in(b, n);
    const int msg = in.u8_();
    switch (msg) {
    case kMsgLeon: hearLeon(in); break;
    case kMsgFoes: hearFoes(in); break;
    case kMsgHit: hearHit(in); break;
    case kMsgDead:
    case kMsgTake: hearNumber(in, msg); break;
    case kMsgWay: hearWay(in); break;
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
            f.lived = true;  // once is enough
            f.mine = foeOf(no) == 0;
            f.silent = 0;
        }
    }
}

void status()
{
    gBoth = gShared;
    gHisRoom = gOther.any ? gOther.room & 0xFFF : 0;
}

void frame(unsigned)
{
    Re4NetLink* const current = gCurrent.load();
    if (current != gLink) {
        gLink = current;
        gLinkIs = !gLink ? 0 : re4_net_host(gLink) ? 1 : 2;
        gSession = 0;
        gOther = Other();
        gTo.any = false;
        newRoom();
        if (gLink) {
            if (!gFoeBody) {
                gFoeBody = (Shown*) re4_mod_place_alloc(sizeof(Shown) * kNumbers, "the other player's villagers");
                newRoom();
            }
        }
    }
    if (!gLink) {
        status();
        if (gLeon.obj && inGame()) showOther();  // off: out of sight
        return;
    }
    gFrame++;
    const unsigned session = re4_net_session(gLink);
    if (session != gSession) {
        gSession = session;
        gOther = Other();
        gTo.any = false;
        gWayTold = false;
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
    }
    status();
}

}  // namespace

extern "C" {

// Before the frame's figures are drawn (runtime/cpu_skip.cpp re4_cpu_skip_decide, main.cpp before Trans): every figure has
// its pose of this frame. The other Leon takes his; ours and the villagers played here are told.
void re4_net_drawn(void)
{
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
    const Foe& f = gFoes[no];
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

// Patch 0195's room start: the room's objects go with the old room
void re4_net_room(void)
{
    forget(gLeon);
    forget(gGun);
    gGunNo = gGunType = -1;
    gGunWait = 0;
    gRoom = 0;
}

// The app's menu (re4_core_cheat_action): 30 off, 31 host, 32 join, 34 and 35 the same over the internet, 33 the state: bits 0..3 Re4NetState, 4 host, 5 both
// play in the same room, 8..15 the delay in ms, 16..27 the other one's room. Any thread.
int re4_net_command(int what)
{
    if (what != 33) {
        const char* only = getenv("RE4_NET_PEER");  // (tests: "1", this device alone)
        Re4NetLink* const l = what == 31 || what == 32 ? re4_net_open(what == 31, kNetPort, only && *only ? 0x7F000001u : 0u)
                              : what == 34 || what == 35 ? re4_net_open_far(what == 34, 0, 0) : 0;
        re4_net_close(gCurrent.exchange(l));
        gBoth = false;
        if (l && !gHooked.exchange(true)) {
            re4_add_frame_hook(frame);
        }
        return 1;
    }
    Re4NetLink* const l = gCurrent.load();
    const int s = re4_net_state(l);
    const int ms = re4_net_delay_ms(l);
    return s | (re4_net_host(l) ? 0x10 : 0) | (gBoth.load() ? 0x20 : 0) | (ms < 0 ? 0 : ms > 255 ? 255 : ms) << 8 |
           (s == kNetTogether ? gHisRoom.load() : 0) << 16;
}

// The codes of the way over the internet (net_link.h): `peer` a text with the other one's code, or "" to ask only. This
// device's code in `out` (kNetCode bytes; "" not known yet); 0: `peer` held no code that can be used. Any thread.
int re4_net_codes(const char* peer, char* out)
{
    Re4NetLink* const l = gCurrent.load();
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
    buf[18] = 255;  // more parts than there is room for
    In many(buf, o.n);
    if (readPose(many, b)) bad |= 16;
    const uint32_t nan = 0x7FC00000u;
    memcpy(buf, &nan, 4);
    buf[18] = 5;
    In no(buf, o.n);
    if (readPose(no, b)) bad |= 32;
    static Shown s;
    s.start();
    s.come(a);
    s.step();
    s.step();
    b = a;
    b.pos[0] += 100.0f;
    s.come(b);
    s.step();
    if (fabsf(s.now.pos[0] - a.pos[0] - 50.0f) > 0.1f) bad |= 64;
    s.step();
    if (fabsf(s.now.pos[0] - b.pos[0]) > 0.01f) bad |= 128;
    // any bytes at all (outside a room): nothing but a refusal
    unsigned seed = 1;
    for (int n = 0; n < 20000; n++) {
        const int size = 1 + (int) ((seed = seed * 1103515245u + 12345u) >> 16) % (int) sizeof buf;
        for (int i = 0; i < size && (n % 8 == 0 || i < 40); i++) buf[i] = (u8) ((seed = seed * 1103515245u + 12345u) >> 16);
        buf[0] = (u8) (1 + n % 7);
        message(buf, size);
        if (gOther.any && gOther.body.any && (gOther.body.now.parts < 1 || gOther.body.now.parts > kParts)) bad |= 256;
        gOther.body.step();
    }
    gOther = Other();
    gTo.any = false;
    return bad;
}

}  // extern "C"
