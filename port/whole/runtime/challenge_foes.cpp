// "Enemy challenge", the second part (DevJunior, 25.12.2026: the warning, "castigo a la repetición", "élites", "reacción a los remates";
// "en normal también añadas algo de ello para que sea un reto ligero"). Compiled with the game's flags into libre4_main; the levels and
// the attack turns are challenge.cpp's (0 original, 1 normal, 2 hard, 3 nightmare).
//
// Warning: a villager who begins a blow or a grab where the picture does not show him, or from Leon's side or back, calls out (patch
// 1037, the game's own "behind you" voice) and a red mark at the picture's edge says from where.
// After a finisher: as Leon's move on one ends (not his way out of a grab), the nearest others run at him. Those beside him wait
// kMargin frames, so nobody strikes on the first one.
// The same dodge again and again: the villagers read it. For kRead frames they hold a blow longer in the air (react.cpp); one with bare
// hands grabs him as he comes up from it. Another dodge, a parry or a pause makes them forget.
// Elites: few in a room, the same ones each time (their number in the room's list decides), a gold mark over the head. More life; the
// first stun slides off them; Leon's fists and feet from the front are blocked. A parry, a blow from the side or the back or the
// tackle goes through (only the parry opens them for a while).
#include "types.h"
#include "global.h"
#include "main.h"
#include "ctrl.h"
#include "em.h"
#include "em10.h"
#include "player.h"
#include "pl_wep.h"
#include "math_sub_decl.h"
#include "snd.h"
#include "trans.h"
#include "trans_ot.h"
#include "gx.h"
#include "re4_runtime.h"

#include <math.h>
#include <string.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" void re4_add_frame_hook(void (*hook)(unsigned frame));
extern "C" int re4_challenge_level(void);             // challenge.cpp
extern "C" int re4_turn_free(int left);
extern "C" void re4_breath_cut(void* em, int frames);  // breath.cpp
extern "C" int re4_hud_off_now(void);
extern "C" int re4_recording_mode(void);
extern "C" void re4_hud_quads_begin(f32 vw, f32 vh, int quads);
extern "C" void re4_hud_quad(f32 x0, f32 y0, f32 x1, f32 y1, u8 r, u8 g, u8 b, u8 a);
extern "C" void re4_hud_quads_end(void);
extern cPlayer* pPL;
extern GLOBAL_WK* pG;

namespace {

const int kLevels = 4;
f32 wrap(f32 a)
{
    while (a > PI) a -= 2.0f * PI;
    while (a < -PI) a += 2.0f * PI;
    return a;
}

bool ganado(const cEm* m)
{
    return m && m->id >= 0x10 && m->id <= 0x20 && m->id != 0x18 && m->hp > 0 && (m->be_flag & 1);
}

// where he is from where Leon looks (radians), and how far
f32 bearing(const cEm* m, f32* far2)
{
    const f32 dx = m->pos.x - pPL->pos.x, dz = m->pos.z - pPL->pos.z;
    *far2 = dx * dx + dz * dz;
    return wrap(atan2f(dx, dz) - pPL->ang.y);
}

// ---- the warning ----

const f32 kSide = 1.05f;  // radians from where Leon looks: beyond it a blow comes from the side
const int kWarn = 26;     // frames the mark stands

struct Foe {
    cEm* em;
    unsigned seen;
    u8 routine;      // r_no_1 of the frame before (0xFF: none)
    s16 warn;        // frames the mark still stands
    bool voice;      // his call is due (patch 1037)
    bool elite;
    bool guard;      // blows from the front are blocked
    bool tough;      // the first stun still slides off
    s16 open;        // frames he stays open
    s16 slide;       // the stun ends in so many frames
};
Foe gFoe[48];
unsigned gFrame;
u16 gRoom = 0xFFFF;

Foe* foeOf(const cEm* em)
{
    for (Foe& f : gFoe) {
        if (f.em == em) {
            return &f;
        }
    }
    return 0;
}

bool starts(int routine)
{
    return (routine >= 0x20 && routine <= 0x2D) || routine == 0x2F || routine == 0x31 || routine == 0x33 || routine == 0x39;
}

// The picture's edge a foe stands beyond: x -1 left, 1 right, 0 behind. From the camera's look and the way to him
int edgeOf(f32 lookX, f32 lookZ, f32 toX, f32 toZ)
{
    const f32 l = sqrtf(lookX * lookX + lookZ * lookZ) * sqrtf(toX * toX + toZ * toZ);
    if (l < 1.0f) {
        return 0;
    }
    const f32 ahead = (lookX * toX + lookZ * toZ) / l, right = (lookZ * toX - lookX * toZ) / l;
    return ahead < -0.8f ? 0 : right > 0.0f ? -1 : 1;  // (the game's x runs to the left of its z)
}

bool inPicture(cEm* em)
{
    Vec at = em->pos, scr;
    at.y += 1200.0f;
    return GetScreenPos(&at, &scr) && scr.x > 30.0f && scr.x < 482.0f && scr.y > 0.0f && scr.y < 448.0f;
}

// ---- after a finisher ----

const int kRushers[kLevels] = {0, 1, 2, 4};
const int kMargin[kLevels] = {0, 45, 30, 20};
const f32 kBeside = 2800.0f, kRushFar = 9000.0f;
int gBusy;       // frames of Leon's move with an enemy so far
bool gNoRush;    // it was his way out of a grab

void rush(int lv)
{
    struct Near {
        cEm* em;
        f32 d2;
    } best[4] = {};
    int n = 0;
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        if (!ganado(m)) {
            continue;
        }
        f32 d2;
        bearing(m, &d2);
        FREE_EM10* w = EM10_WK(m);
        if (d2 < kBeside * kBeside) {
            re4_breath_cut(m, kMargin[lv]);
            if ((s16) w->Atk_wait < kMargin[lv]) {
                w->Atk_wait = (s16) kMargin[lv];
            }
            continue;
        }
        const bool walks = m->r_no_0 == 1 && (m->r_no_1 == 0x10 || m->r_no_1 == 0x1B || m->r_no_1 == 0x16);
        if (!walks || d2 > kRushFar * kRushFar || !(w->Be_flg & 1) || (w->Be_flg & (0x80 | 0x08000000)) || w->Goto_mode != 0 ||
            w->pShield || w->Wep_type == 4 || w->pCore || w->pParasite || fabsf(m->pos.y - pPL->pos.y) > 600.0f) {
            continue;
        }
        int at = n < kRushers[lv] ? n++ : -1;
        if (at < 0) {
            int worst = 0;
            for (int i = 1; i < n; i++) worst = best[i].d2 > best[worst].d2 ? i : worst;
            at = best[worst].d2 > d2 ? worst : -1;
        }
        if (at >= 0) {
            best[at].em = m, best[at].d2 = d2;
        }
    }
    for (int i = 0; i < n; i++) {
        re4_breath_cut(best[i].em, 0);
        EM10_WK(best[i].em)->Atk_wait = 0;
        best[i].em->setRno(1, 0x11, 0, 0);
    }
    static int said;
    if (n && said < 12) {
        said++;
        re4_log("challenge: after the finisher %d run at him, the ones beside him wait %d frames", n, kMargin[lv]);
    }
}

// ---- the same dodge again and again ----

const int kSame[kLevels] = {0, 4, 3, 2};     // so many alike in a row: they read it
const int kLonger[kLevels] = {0, 5, 8, 11};  // frames a blow hangs longer in the air
const int kRead = 150, kForget = 240;

struct Habit {
    int kind, count, read;
    unsigned at;

    // true: read now
    bool dodge(int lv, int k, unsigned now)
    {
        count = k == kind && now - at < (unsigned) kForget ? count + 1 : 1;
        read = k == kind ? read : 0;
        kind = k, at = now;
        if (lv > 0 && count >= kSame[lv]) {
            read = kRead;
            return true;
        }
        return false;
    }
    void forget() { count = 0, read = 0, kind = -1; }
};
Habit gHabit = {-1, 0, 0, 0};
int gGrabIn;  // frames until he is up again and one may grab him; 0 none

// back, to the side, a roll or a dive, the rest (dodge.cpp's kinds)
int classOf(int kind)
{
    switch (kind) {
    case 0: case 1: case 2: case 9: return 0;
    case 3: case 4: case 10: case 11: case 17: case 18: return 1;
    case 6: case 7: case 12: case 13: case 14: case 15: case 16: case 21: case 22: case 23: return 2;
    }
    return 3;
}

void grabHim()
{
    if (pPL->r_no_0 == 1 || pPL->dmg.isDamage() || (s16) pG->pl_life <= 0 || StaFlagChk(pG, STA_PL_CATCHED) ||
        StaFlagChk(pG, STA_PL_EM_ACTION) || StaFlagChk(pG, STA_EVENT)) {
        return;
    }
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        if (!ganado(m) || m->r_no_0 != 1 || !(m->r_no_1 == 0x10 || m->r_no_1 == 0x11 || m->r_no_1 == 0x1B || m->r_no_1 == 0x16)) {
            continue;
        }
        FREE_EM10* w = EM10_WK(m);
        f32 d2;
        bearing(m, &d2);
        const bool jump = d2 > 4000000.0f && d2 < 12250000.0f, near = d2 < 1210000.0f;
        if ((!jump && !near) || w->pWeapon || w->pShield || w->pCore || w->pParasite || !(w->Be_flg & 1) ||
            (w->Be_flg & (0x80 | 0x08000000)) || w->Pl_rot > 0.7853982f || m->type == 2 || m->type == 10 || m->type == 13 ||
            m->type == 0x18 || fabsf(m->pos.y - pPL->pos.y) > 300.0f) {
            continue;
        }
        w->Atk_wait = 0;
        m->setRno(1, jump ? 0x39 : 0x33, 0, 0);
        re4_log("challenge: the same dodge again: one grabs him as he comes up");
        return;
    }
}

// ---- the elites ----

const u32 kOneIn[kLevels] = {0, 14, 9, 6};
const int kAtOnce[kLevels] = {0, 1, 2, 3};
const f32 kLife[kLevels] = {1.0f, 1.35f, 1.6f, 1.9f};
const f32 kFront = 1.05f;      // radians from where he looks: blows from there are blocked
const int kOpen = 200, kSlide = 7;

u32 lot(u32 room, u32 no, u32 id)
{
    u32 h = 2166136261u;
    const u32 v[3] = {room, no, id};
    for (u32 x : v) {
        h = (h ^ (x & 0xFF)) * 16777619u;
        h = (h ^ (x >> 8)) * 16777619u;
    }
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    return h ^ (h >> 13);
}

bool plain(const cEm* m)
{
    const FREE_EM10* w = EM10_WK(m);
    return m->emset_no != 0xFF && m->type != 2 && m->type != 10 && m->type != 13 && m->type != 0x16 && m->type != 0x18 &&
           w->Wep_type != 4 && !w->pShield && !w->pCore && !w->pParasite && !(w->Be_flg & 0x80) && m->hp_max > 0;
}

void makeElite(Foe& f, int lv)
{
    f.elite = f.guard = f.tough = true;
    cEm* m = f.em;
    const f32 most = (f32) m->hp_max * kLife[lv], now = (f32) m->hp * kLife[lv];
    m->hp_max = (s16) (most > 30000.0f ? 30000.0f : most);
    m->hp = (s16) (now > 30000.0f ? 30000.0f : now);
    re4_log("challenge: an elite (number %d, id 0x%x, life %d)", (int) m->emset_no, (unsigned) m->id, (int) m->hp);
}

// whether his guard stands between Leon and him now
bool guards(const Foe& f)
{
    const cEm* m = f.em;
    if (!f.elite || !f.guard || f.open > 0 || m->hp <= 0 || m->r_no_0 != 1 || m->r_no_1 < 0x10 || m->r_no_1 > 0x1B) {
        return false;
    }
    return fabsf(wrap(atan2f(pPL->pos.x - m->pos.x, pPL->pos.z - m->pos.z) - m->ang.y)) < kFront;
}

// ---- every frame ----

void frame(unsigned)
{
    gFrame++;
    const int lv = re4_challenge_level();
    if (!pG || !pPL || pG->Rno0 != 3 || StaFlagChk(pG, STA_EVENT)) {
        gBusy = 0;
        gGrabIn = 0;
        return;
    }
    if (gRoom != pG->room_id) {
        gRoom = pG->room_id;
        memset(gFoe, 0, sizeof(gFoe));
        gBusy = 0, gGrabIn = 0;
        gHabit.forget();
    }
    int elites = 0;
    for (Foe& f : gFoe) {
        elites += f.em && f.elite && f.em->hp > 0;
    }
    for (cEm* m = EmMgr.getActiveWork(); m; m = EmMgr.getNext(m)) {
        if (!ganado(m)) {
            continue;
        }
        Foe* f = foeOf(m);
        if (!f || gFrame - f->seen > 30u) {  // a new one (or another in the same place)
            for (int i = 0; !f && i < 48; i++) {
                f = !gFoe[i].em || gFrame - gFoe[i].seen > 30u ? &gFoe[i] : 0;
            }
            if (!f) {
                continue;
            }
            memset(f, 0, sizeof(*f));
            f->em = m;
            f->routine = 0xFF;
            if (lv > 0 && pG->pl_type != 1 && elites < kAtOnce[lv] && plain(m) && lot(pG->room_id, m->emset_no, m->id) % kOneIn[lv] == 0) {
                makeElite(*f, lv);
                elites++;
            }
        }
        f->seen = gFrame;
        f->warn -= f->warn > 0;
        f->open -= f->open > 0;
        const u8 now = m->r_no_0 == 1 ? m->r_no_1 : 0xFF;
        if (lv > 0 && now != f->routine && starts(now)) {
            f32 d2;
            const f32 b = bearing(m, &d2);
            if (d2 < 25000000.0f && (fabsf(b) > kSide || !inPicture(m))) {
                f->warn = kWarn;
                f->voice = true;
            }
        }
        f->routine = now;
        if (f->warn > 0 && m->r_no_0 != 1) {
            f->warn = 0;  // struck down, parried
        }
        if (f->slide > 0 && --f->slide == 0 && m->r_no_0 == 2 && m->r_no_1 <= 1) {
            m->setRno(1, 0x10, 0, 0);
            re4_log("challenge: the first stun slides off an elite");
        }
    }
    if (StaFlagChk(pG, STA_PL_EM_ACTION)) {
        gBusy++;
    } else {
        if (gBusy >= 45 && lv > 0 && !gNoRush && !StaFlagChk(pG, STA_PL_CATCHED)) {
            rush(lv);
        }
        gBusy = 0;
        gNoRush = false;
    }
    gHabit.read -= gHabit.read > 0;
    if (gGrabIn > 0 && --gGrabIn == 0) {
        grabHim();
    }
}

// ---- the marks ----

struct Mark {
    f32 x, y;
    u8 kind;  // 0 an elite's, 1 the same with his guard open, 2..4 a warning on the left, on the right, below
    u8 alpha;
};
struct Marks {
    f32 vw, vh;
    int n;
    Mark m[16];
};
const int kRows = 7;

void drawMarks(void* data)
{
    const Marks& s = *(const Marks*) data;
    re4_hud_quads_begin(s.vw, s.vh, s.n * kRows);
    for (int i = 0; i < s.n; i++) {
        const Mark& m = s.m[i];
        for (int r = 0; r < kRows; r++) {
            const f32 k = (f32) (r < 4 ? r + 1 : kRows - r) / 4.0f;  // a lozenge of rows, the middle one the widest
            if (m.kind < 2) {
                const f32 y = m.y + (f32) r * 1.6f - 5.6f, w = 5.0f * k;
                if (m.kind == 0) {
                    re4_hud_quad(m.x - w, y, m.x + w, y + 1.6f, 240, 190, 50, m.alpha);
                } else {
                    re4_hud_quad(m.x - w, y, m.x + w, y + 1.6f, 120, 120, 120, m.alpha);
                }
            } else if (m.kind == 4) {  // below: wide and flat, its point down
                const f32 y = m.y + (f32) r * 2.0f, w = 46.0f * (f32) (kRows - r) / (f32) kRows;
                re4_hud_quad(m.x - w, y, m.x + w, y + 2.0f, 225, 35, 25, m.alpha);
            } else {  // at a side: tall, its point to the outside
                const f32 w = 2.6f, h = 52.0f * (f32) (kRows - r) / (f32) kRows;
                const f32 x = m.kind == 2 ? m.x - (f32) r * w : m.x + (f32) r * w;
                re4_hud_quad(x - w * 0.5f, m.y - h, x + w * 0.5f, m.y + h, 225, 35, 25, m.alpha);
            }
        }
    }
    re4_hud_quads_end();
}

}  // namespace

extern "C" {

void re4_challenge_hook(void)
{
    static bool hooked;
    if (!hooked) {
        hooked = true;
        re4_add_frame_hook(frame);
    }
}

// health_bars.cpp re4_health_bars_call, once a frame while the HUD's tables are filled
void re4_challenge_marks(void)
{
    if (re4_challenge_level() <= 0 || !pPL || !pG || re4_hud_off_now() || re4_recording_mode()) {
        return;
    }
    Marks* s = 0;
    f32 vp[6];
    bool side[3] = {};
    const CAMERA_POINT& cam = pG->Camera.param;
    for (const Foe& f : gFoe) {
        if (!f.em || f.seen + 2u < gFrame || (!f.elite && f.warn <= 0) || f.em->hp <= 0) {
            continue;
        }
        if (!s) {
            s = (Marks*) GetPrimBuff(sizeof(Marks));
            if (!s) {
                return;
            }
            GXGetViewportv(vp);
            s->vw = vp[2] > 1.0f ? vp[2] : 512.0f;
            s->vh = vp[3] > 1.0f ? vp[3] : 448.0f;
            s->n = 0;
        }
        if (f.warn > 0) {
            const int e = edgeOf(cam.Target.x - cam.Campos.x, cam.Target.z - cam.Campos.z, f.em->pos.x - pPL->pos.x,
                                 f.em->pos.z - pPL->pos.z);
            const int k = e < 0 ? 0 : e > 0 ? 1 : 2;
            if (!side[k] && s->n < 16) {
                side[k] = true;
                Mark& m = s->m[s->n++];
                m.kind = (u8) (2 + k);
                m.x = k == 0 ? 26.0f : k == 1 ? s->vw - 26.0f : s->vw * 0.5f;
                m.y = k == 2 ? s->vh - 34.0f : s->vh * 0.5f;
                m.alpha = (u8) (f.warn > 8 ? 215 : f.warn * 26);
            }
        }
        Vec head = f.em->pos, scr;
        f32 d2;
        bearing(f.em, &d2);
        if (!f.elite || d2 > 144000000.0f || s->n >= 16) {
            continue;
        }
        if (f.em->nParts > 4) {
            head = f.em->getPartsPtr(4)->world;
        } else {
            head.y += 1600.0f;
        }
        head.y += 380.0f;
        if (!(EM10_WK(f.em)->Be_flg & 1) || !GetScreenPos(&head, &scr)) {
            continue;  // (only one who sees Leon: none through walls)
        }
        Mark& m = s->m[s->n++];
        m.kind = f.guard && f.open <= 0 ? 0 : 1;
        m.x = scr.x - vp[0], m.y = scr.y - vp[1];
        m.alpha = 230;
    }
    if (s && s->n > 0) {
        AddOtDirect(0x13, s, (void (*)()) drawMarks, 0xFFFF, 0x1000, 0, 0.0f);
    }
}

// Patch 1037 (em10.cpp cEm10::move): 1 once when he is to call out
int re4_warn_voice(void* em)
{
    Foe* f = foeOf((const cEm*) em);
    if (!f || !f->voice) {
        return 0;
    }
    f->voice = false;
    return 1;
}

// finisher.cpp: this move was his way out of a grab: nobody runs at him then
void re4_challenge_calm(void) { gNoRush = true; }

// dodge.cpp: a dodge of `kind` begins; he is up again after `up` frames
void re4_challenge_dodge(int kind, int up)
{
    const int c = classOf(kind);
    if (gHabit.dodge(re4_challenge_level(), c, gFrame)) {
        gGrabIn = c == 1 ? 0 : up + 2;
        re4_log("challenge: the same kind of dodge %d times: they read it", gHabit.count);
    }
}

// react.cpp: so many frames longer a blow hangs in the air
int re4_challenge_delay(void)
{
    const int lv = re4_challenge_level();
    return lv > 0 && gHabit.read > 0 ? kLonger[lv] : 0;
}

// finisher.cpp re4_stun_note, every frame one reels before Leon: 1 when it slides off him (no prompt)
int re4_elite_stun(void* em)
{
    Foe* f = foeOf((const cEm*) em);
    if (!f || !f->elite || f->open > 0) {
        return 0;
    }
    if (f->tough) {
        f->tough = false;  // only the first one
        f->slide = kSlide;
    }
    return f->slide > 0 ? 1 : 0;
}

// parry.cpp, fists.cpp's tackle: his guard is open, the stun holds
void re4_elite_open(void* em)
{
    if (gHabit.count) {
        gHabit.forget();
    }
    Foe* f = foeOf((const cEm*) em);
    if (f && f->elite) {
        f->open = (s16) kOpen;
        f->slide = 0;
    }
}

// fists.cpp, round one of Leon's blows: `before` notes who was hurt already, after it the hurt of those who block is
// taken back; how many blocked it
int re4_elite_guard(int before)
{
    static bool hurt[48];
    int blocked = 0;
    for (int i = 0; i < 48; i++) {
        Foe& f = gFoe[i];
        if (!f.em || f.seen + 2u < gFrame || !f.elite) {
            continue;
        }
        if (before) {
            hurt[i] = (f.em->dmg.m_Flag & 1) != 0;
        } else if (!hurt[i] && (f.em->dmg.m_Flag & 1) && guards(f)) {
            f.em->dmg.clear();
            EM10_WK(f.em)->Atk_wait = 0;
            if (SndCall(8, 0x3F, &f.em->pos, f.em->id, 0, f.em) == 0) {
                SndCall(8, 0xD, &f.em->pos, f.em->id, 0, f.em);
            }
            blocked++;
        }
    }
    if (blocked) {
        re4_log("challenge: an elite blocks the blow from the front");
    }
    return blocked;
}

// runtime-test: 0 right
int re4_challenge_foes_test(void)
{
    int bad = 0;
    // the elites over all rooms' numbers: about one in kOneIn, the same each time
    int elites[kLevels] = {}, all = 0;
    for (u32 room = 0x100; room < 0x340; room++) {
        for (u32 no = 0; no < 40; no++, all++) {
            for (int lv = 1; lv < kLevels; lv++) {
                elites[lv] += lot(room, no, 0x10 + no % 5) % kOneIn[lv] == 0;
            }
        }
    }
    for (int lv = 1; lv < kLevels; lv++) {
        const int want = all / (int) kOneIn[lv];
        bad |= elites[lv] < want * 8 / 10 || elites[lv] > want * 12 / 10 ? 1 : 0;
    }
    // the habit: the same dodge kSame times is read, a change or a pause is not
    for (int lv = 0; lv < kLevels; lv++) {
        Habit h = {-1, 0, 0, 0};
        int first = 0;
        for (int i = 1; i <= 6; i++) {
            if (h.dodge(lv, 1, (unsigned) i * 40u) && !first) first = i;
        }
        bad |= first != kSame[lv] ? 2 : 0;
        h.forget();
        for (int i = 0; i < 12; i++) bad |= h.dodge(lv, i % 3, 1000u + (unsigned) i * 40u) ? 4 : 0;
        for (int i = 0; i < 6; i++) bad |= h.dodge(lv, 2, 9000u + (unsigned) i * 300u) ? 8 : 0;
    }
    // the edge: the camera looks along z; x runs to the left
    bad |= edgeOf(0.0f, 1.0f, 100.0f, 0.0f) != -1 || edgeOf(0.0f, 1.0f, -100.0f, 10.0f) != 1 || edgeOf(0.0f, 1.0f, 5.0f, -100.0f) != 0 ? 16 : 0;
    re4_log("challenge: elites of %d: %d normal, %d hard, %d nightmare%s", all, elites[1], elites[2], elites[3], bad ? ": WRONG" : "");
    return bad;
}

}  // extern "C"
