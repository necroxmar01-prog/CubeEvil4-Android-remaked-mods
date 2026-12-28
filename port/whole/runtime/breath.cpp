// After Leon frees himself (DevJunior, 22.12.2026: "no se esperan en las liberaciones, tal vez un efecto aturdidor ayudaria
// para solamente atrasarnos"). Compiled with the game's flags into libre4_main.
//
// The Ganados round him struck or caught him again on the frame his escape ended. Now, as he breaks out of a grab (finisher.cpp,
// kinds 5, 6, 13) or of the chainsaw's clash (parry.cpp), those within kNear flinch where they stand (the game's own flinch,
// without hurt) and everyone within kRound holds his next attack back for kWait frames: the game's own wait between attacks
// (FREE_EM10::Atk_wait), kept from running out. Only while he is within kHold of Leon: with that wait running the game stands a Ganado
// further off than 2 m still where he is (em10BackCk: Stay; nearer he steps back), so all of them within 6 m stood like statues
// through a finisher and two seconds after it (DevJunior, 24.12.2026, video 130999: "se pierden las animaciones").
#include "types.h"
#include "global.h"
#include "math_sub.h"
#include "em.h"
#include "em10.h"
#include "player.h"
#include "quake.h"

#include <math.h>

#include "re4_runtime.h"

extern "C" void re4_log(const char* fmt, ...);
extern "C" int re4_finish_live(void);  // finisher.cpp
extern "C" void re4_add_play_hook(void (*hook)(unsigned frame));  // core_bridge.cpp: not while a room is torn down
extern "C" int re4_ganado_level_strike(const void* em);  // react.cpp
extern "C" int re4_net_plays(cEm* em);                    // netplay.cpp

extern cPlayer* pPL;

namespace {

const f32 kNear = 2300.0f, kRound = 6000.0f;  // mm
const f32 kHold = 2800.0f;                    // who is further off comes on (an attack needs 2 m)
const int kWait = 60;                         // two seconds
// the impact (re4_impact): those within kThrown are knocked off their feet, those within kStagger reel
const f32 kThrown = 1900.0f, kStagger = 3200.0f;
unsigned gFrame, gImpactAt;                   // the frame hook's count; the last impact's
struct Held {
    cEm* em;
    int left;
};
Held gHeld[24];

bool ganado(const cEm* m)
{
    return m->id >= 0x10 && m->id <= 0x20 && m->id != 0x18 && m->hp > 0 && (m->be_flag & 1);
}

bool close(const cEm* m)
{
    if (!pPL) {
        return true;
    }
    const f32 dx = m->pos.x - pPL->pos.x, dz = m->pos.z - pPL->pos.z;
    return dx * dx + dz * dz < kHold * kHold;
}

void frame(unsigned)
{
    gFrame++;
    for (Held& h : gHeld) {
        if (!h.em) {
            continue;
        }
        if (!ganado(h.em) || --h.left <= 0) {
            h.em = 0;
            continue;
        }
        FREE_EM10* w = EM10_WK(h.em);
        if ((s16) w->Atk_wait < 5 && close(h.em)) {
            w->Atk_wait = 5;
        }
    }
}

void hook()
{
    static bool hooked;
    if (!hooked) {
        hooked = true;
        re4_add_play_hook(frame);
    }
}

// The game's own flinch, without hurt: only one on his feet in his walk or about to strike (routines 0x10..0x17, his weapon's
// swings from 0x20), no parasite, no shield, no chainsaw, nobody on a ladder or climbing
// `striking`: also one in the middle of his swing
bool reel(cEm* m, const Vec& from, bool striking = false)
{
    FREE_EM10* w = EM10_WK(m);
    const bool up = m->r_no_0 == 1 && ((m->r_no_1 >= 0x10 && m->r_no_1 <= 0x17) || m->r_no_1 == 0x1B || (striking && re4_ganado_level_strike(m)));
    if (!up || w->pCore || w->pParasite || w->pShield || w->Wep_type == 4 || (w->Be_flg & 0x80) || m->dmg.isDamage()) {
        return false;
    }
    static YARARE_INFO chest;
    chest.parts_no = 2;
    m->dmg.m_pDamageYarare = &chest;
    m->dmg.m_PosFrom = from;
    m->setRno(2, 0, 0, 0);
    return true;
}

}  // namespace

extern "C" {

void re4_breath_one(void* p, int frames)
{
    hook();
    cEm* em = (cEm*) p;
    Held* slot = 0;
    for (Held& h : gHeld) {
        if (h.em == em) {
            h.left = h.left > frames ? h.left : frames;
            return;
        }
        if (!slot && !h.em) {
            slot = &h;
        }
    }
    if (slot && em) {
        slot->em = em;
        slot->left = frames;
    }
}

// challenge_foes.cpp: he holds back at most so many frames more (0: not at all)
void re4_breath_cut(void* p, int frames)
{
    for (Held& h : gHeld) {
        if (h.em == (cEm*) p && h.left > frames) {
            h.left = frames;
            h.em = frames > 0 ? h.em : 0;
        }
    }
}

// Every frame of a finisher or an escape (DevJunior, 23.12.2026, 07:22: "para que los enemigos no ataquen cuando hago animaciones de
// ... combate con los enemigos en cuestión"): nobody but the one it is with begins an attack. In a grab and in the chainsaw's clash the
// game holds them back itself (em10.cpp, STA_PL_CATCHED)
void re4_breath_others(void* p, void* victim)
{
    const cPlayer* pl = (const cPlayer*) p;
    for (cEm* m = EmMgr.getActiveWork(); pl && m; m = EmMgr.getNext(m)) {
        if (m == (cEm*) victim || !ganado(m)) {
            continue;
        }
        FREE_EM10* w = EM10_WK(m);
        if (close(m) && (s16) w->Atk_wait < 5) {
            w->Atk_wait = 5;
        }
    }
}

// Patch 1033 (em10.cpp cEm10::move, Leon in his damage routine or held): 1 for a Ganado who may walk on meanwhile
int re4_breath_walks(void* p)
{
    return re4_finish_live() && !close((const cEm*) p);
}

void re4_release_breath(void* p)
{
    cPlayer* pl = (cPlayer*) p;
    if (!pl) {
        return;
    }
    const bool shoved = gImpactAt && gFrame - gImpactAt < 150;  // the impact of the same escape did that already
    int waits = 0, flinch = 0;
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        if (!ganado(m) || fabsf(m->pos.y - pl->pos.y) > 1500.0f) {
            continue;
        }
        const f32 dx = m->pos.x - pl->pos.x, dz = m->pos.z - pl->pos.z, d2 = dx * dx + dz * dz;
        if (d2 > kRound * kRound) {
            continue;
        }
        re4_breath_one(m, kWait);
        waits++;
        if (!shoved && d2 < kNear * kNear && reel(m, pl->pos)) {
            flinch++;
        }
    }
    static int said;
    if (said < 12) {
        said++;
        re4_log("breath: Leon is free: %d Ganados hold back for %d frames, %d of them flinch", waits, kWait, flinch);
    }
}

// runtime/netplay.cpp re4_net_stagger: the Ganados this device plays within `radius` of `at` reel and hold their next blow back
int re4_breath_stagger(const Vec* at, f32 radius)
{
    static Vec from;  // (dmg keeps it)
    from = *at;
    int n = 0;
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        const f32 dx = m->pos.x - at->x, dz = m->pos.z - at->z;
        if (!ganado(m) || fabsf(m->pos.y - at->y) > 1200.0f || dx * dx + dz * dz > radius * radius || !re4_net_plays(m)) {
            continue;
        }
        re4_breath_one(m, kWait);
        n += reel(m, from, true) ? 1 : 0;
    }
    return n;
}

// The impact of an enemy slammed to the floor or thrown off (DevJunior, 23.12.2026: "al hacer ejecuciones que tengan un azote ... no
// hacen que se alejen los enemigos como si fuera un impacto, también pasa cuando me libero de agarres"; "como tal el remake aleja a los
// enemigos cuando haces un contra ataque cuando te agarran o algo por el estilo menos por el melee común"). finisher.cpp calls it on the
// frame of it, at `at`: the others close by are knocked off their feet away from it with the hurt of the game's kick (as
// finisher.cpp pushOthers), those a little further reel, and all hold their next attack back. Not Leon's blows and kicks
void re4_impact(const Vec* at, void* victim)
{
    hook();
    gImpactAt = gFrame ? gFrame : 1;
    int thrown = 0, reeled = 0;
    static Vec from;  // (dmg keeps its own; the reel's too)
    from = *at;
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        if (m == (cEm*) victim || m->id < 0x10 || m->id >= 0x40 || m->hp <= 0 || !(m->be_flag & 1) ||
            fabsf(m->pos.y - at->y) > 1200.0f) {
            continue;
        }
        const f32 dx = m->pos.x - at->x, dz = m->pos.z - at->z, d2 = dx * dx + dz * dz;
        if (d2 < kRound * kRound && ganado(m)) {
            re4_breath_one(m, kWait + 30);
        }
        if (d2 < kThrown * kThrown && !(m->dmg.m_Flag & 1)) {
            m->dmg.set(0, 10, 0x14, &from, d2, &m->hitInfo);
            thrown++;
        } else if (d2 < kStagger * kStagger && ganado(m) && reel(m, from)) {
            reeled++;
        }
    }
    QuakeExec(0, 0, 6, 5.0f, 2);
    static int said;
    if (said < 12) {
        said++;
        re4_log("breath: the impact: %d thrown back, %d reel", thrown, reeled);
    }
}

// Patch 1006 (em10.cpp em10_R1_Dm_Down, each frame): one lying who is struck (the knife, a kick, the stomp; not a shot). The
// game's twitch there (0x4F / 0x50) throws his hips and both legs 40 cm up and folds him (DevJunior, 22.12.2026, video 130265:
// "los zombies aun presentan bugs en las piernas como cuando lo hacias con el hacha"). He stays as he lies, his
// trunk jolts for kJolt frames, then he lies on (DownWakeWait). 1 = done here, 0 the game's
int re4_down_hit(void* p)
{
    const int kJolt = 14;
    cEm* em = (cEm*) p;
    FREE_EM10* w = EM10_WK(em);
    static struct { cEm* em; int at; } jolt[12];
    if (em->r_no_2 == 0) {
        const int wep = em->dmg.m_Wep;
        if ((wep != 0x10 && wep != 0x14) || w->pCore || w->pParasite || !pG || pG->pl_type != 0) {
            return 0;
        }
        for (auto& j : jolt) {
            if (j.em == em || !j.em || !ganado(j.em)) {
                j.em = em;
                j.at = 0;
                em->r_no_2 = 9;
                break;
            }
        }
        if (em->r_no_2 != 9) {
            return 0;
        }
    }
    if (em->r_no_2 != 9) {
        return 0;
    }
    int at = kJolt;
    for (auto& j : jolt) {
        if (j.em == em) {
            at = ++j.at;
            if (at >= kJolt) {
                j.em = 0;
            }
        }
    }
    w->Be_flg |= 0x10 | 0x1000000;
    em->setStatus(EM_STATUS_IK_OFF);
    MotionMove(em, 0);
    if (at >= kJolt) {
        em->setRno(1, 0x1E, 0, 0);
        return 1;
    }
    cParts* waist = em->getPartsPtr(1);
    if (waist) {
        const f32 t = (f32) at / (f32) kJolt;
        Mtx r;
        PSMTXRotRad(r, 'x', 0.16f * sinf(t * PI * 2.0f) * (1.0f - t));
        const Vec o = {waist->l_mat[0][3], waist->l_mat[1][3], waist->l_mat[2][3]};
        waist->l_mat[0][3] = waist->l_mat[1][3] = waist->l_mat[2][3] = 0.0f;
        PSMTXConcat(waist->l_mat, r, waist->l_mat);
        waist->l_mat[0][3] = o.x, waist->l_mat[1][3] = o.y, waist->l_mat[2][3] = o.z;
    }
    return 1;
}

}  // extern "C"
