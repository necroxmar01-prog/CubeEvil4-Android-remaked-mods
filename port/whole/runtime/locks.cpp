// The doors' padlocks and chains under the melee (DevJunior, 22.12.2026: "el combo básico del hacha/cuchillo quiero que sea
// manejable porque no le doy a los candados, y los ataques melee básicos también puedan romper candados").
//
// The game's doors (emdoor.cpp, id 0x41) take the knife (0x10) only on the boxes of a lock or a chain (hit[11..15]): the
// lock hangs at the door's edge, 1160 from its hinge, and the combo's and the fists' blows went to the panes beside it or
// met the door first, where the knife does nothing.
//  - re4_lock_near: the lock or chain nearest in front of Leon on his side of the door; the blows' steering turns him to
//    it and steps closer when no foe stands there (melee.cpp comboWatch, fists.cpp).
//  - re4_lock_strike: a blow's hit frame; the lock in reach gets the knife's hurt on its own box, and the door's own check
//    does the rest (sound, sparks, bend, the fall, the saved flag). A blow hurts it once (the door's damage timer).
//  - A normal lock (3 or 4 knife blows in the game) goes at the third blow, one combo; a strong one (15; r20c, r320)
//    loses three a blow.
#include "global.h"
#include "math_sub.h"
#include "em.h"
#include "em10.h"
#include "emdoor.h"
#include "player.h"

#include <math.h>

extern "C" void re4_log(const char* format, ...);

namespace {

const int kDoorId = 0x41;
const f32 kHigh = 1500.0f;     // mm between Leon's feet and the door's at most
const f32 kPast = 60.0f;       // mm Leon may stand past the lock's own plane (he leans on the door)
int gSaid;

f32 wrap(f32 a)
{
    while (a > PI) {
        a -= 2.0f * PI;
    }
    while (a < -PI) {
        a += 2.0f * PI;
    }
    return a;
}

struct Lock {
    cEmDoor* door;
    int box;  // of FREE_EMDOOR::hit: 11 the right lock, 12 the left, 13..15 the chain's
    Vec at;
    f32 d;    // from Leon, flat
};

// The nearest lock or chain within `reach` of Leon and `cone` of `aim`
bool find(cPlayer* pl, f32 aim, f32 reach, f32 cone, Lock* out)
{
    out->door = 0;
    out->d = reach;
    for (cEm* e = EmMgr.getActiveWork(); e; e = EmMgr.getNext(e)) {
        if (e->id != kDoorId || e->hp <= 0 || fabsf(e->pos.y - pl->pos.y) > kHigh) {
            continue;
        }
        cEmDoor* door = (cEmDoor*) e;
        FREE_EMDOOR* w = EMDOOR_WK(door);
        // the way the front of the door faces (its local z); the left lock and the chain hang there, the right one behind
        const f32 fx = sinf(door->ang.y), fz = cosf(door->ang.y);
        for (int box = 11; box <= 15; box++) {
            if (box == 11 ? !w->pLockR : box == 12 ? !w->pLockL : !w->pChain || w->Chain_hp[box - 13] <= 0) {
                continue;
            }
            const Vec at = box == 11 ? w->pLockR->pos : box == 12 ? w->pLockL->pos : w->pChain->pos;
            const f32 dx = at.x - pl->pos.x, dz = at.z - pl->pos.z;
            const f32 before = -(dx * fx + dz * fz) * (box == 11 ? -1.0f : 1.0f);
            const f32 d = sqrtf(dx * dx + dz * dz);
            if (before < -kPast || d >= out->d || fabsf(wrap(atan2f(dx, dz) - aim)) > cone) {
                continue;
            }
            out->door = door;
            out->box = box;
            out->at = at;
            out->d = d;
        }
    }
    return out->door != 0;
}

}  // namespace

extern "C" {

// 1 and its place when a lock hangs within `reach` before Leon (`aim` the way he or the stick points)
int re4_lock_near(void* p, float aim, float reach, float cone, Vec* at)
{
    Lock l;
    if (!p || !find((cPlayer*) p, aim, reach, cone, &l)) {
        return 0;
    }
    *at = l.at;
    return 1;
}

// A melee blow's hit frame: the lock within `reach` before Leon is struck; 1 when it was
int re4_lock_strike(void* p, float reach)
{
    cPlayer* pl = (cPlayer*) p;
    Lock l;
    if (!pl || !find(pl, pl->ang.y, reach, 1.05f, &l)) {
        return 0;
    }
    FREE_EMDOOR* w = EMDOOR_WK(l.door);
    YARARE_INFO* box = &w->hit[l.box];
    cDmgInfo& dmg = l.door->dmg;
    if (dmg.m_Flag & 1) {
        // hurt this frame already: the blade's own line met the lock (its hurt counts), or the door beside it
        if (dmg.m_pDamageYarare >= &w->hit[11] && dmg.m_pDamageYarare <= &w->hit[15]) {
            return 0;
        }
    } else if (dmg.m_Timer) {
        return 0;  // this blow struck it a frame ago
    }
    if (l.box <= 12) {
        int& hp = l.box == 11 ? w->Lock_R_hp : w->Lock_L_hp;
        if (w->Be_flg & 2) {
            hp -= 2;  // (and one by the door's own check)
        } else if (hp > 3) {
            hp = 3;
        }
    }
    dmg.set(0, 10, 0x10, &pl->pos, l.d * l.d, box);
    if (gSaid < 16) {
        gSaid++;
        re4_log("locks: a blow on a door's %s (box %d, %.0f away)", l.box <= 12 ? "padlock" : "chain", l.box, (double) l.d);
    }
    return 1;
}

}  // extern "C"
