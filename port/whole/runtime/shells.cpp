// The shotgun loaded shell by shell (DevJunior, 23.12.2026: "recarga muy rápido a veces para las balas que gasta y no deja
// apreciar la animación de recarga nueva, quisiera que recargue de 1 x1 para verla mejor y con las mejoras aumente
// relativamente"). Compiled with the game's flags into libre4_main.
//
// The tactical reload (runtime/locomotion.cpp, port/tools/shotgun_tactical.py) puts two shells in, whatever the gun lacks,
// and the game fills it at one frame. Leon and the gun are in the same pose as each of the two goes in: from the second
// one the motion goes back to the first and the hand fetches another, once a shell; for a single one the way between them
// is left out. A shell counts as it goes in: broken off (a hit, the run, the knife) those are in and no others (patch
// 1013). The shot's key, or the aim's without aiming, ends it after the shell in the hand. The better the gun's reload
// level, the quicker each shell. The disc's recording of a whole reload has two shells in it: here each shell plays the
// quickest level's up to its first one.
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "pl_wep.h"
#include "motion.h"
#include "item.h"
#include "snd.h"

#include <string.h>

extern GLOBAL_WK* pG;
extern cPlayer* pPL;

extern "C" void re4_log(const char* fmt, ...);
extern "C" void* re4_move_tactical_reload(int level);  // runtime/locomotion.cpp: Leon's motion of it, 0 none

namespace {

// frames of the motion per reload level: the two shells in, the pump heard, the gun free for him to go on, the aim takes over;
// and how long one shell takes (frames of the game, 30 a second)
// (DevJunior, 01.01.2027: "al final suena que utiliza el soporte corredizo para preparar las nuevas balas pero dante corta esa
// animación") RE6's motion works the pump from frame 58 to 71 (51 to 63, 34 to 44): he went on before it, at 54 / 46 / 32, and its
// sound came after him. Now he goes on as it slides home, and it is heard as it is pulled, like the shot's
struct Level {
    f32 first, last, pump, settled, end, each;
};
const Level kLevel[3] = {{28.0f, 45.0f, 60.0f, 69.0f, 73.0f, 19.5f},
                         {23.0f, 39.0f, 53.0f, 61.0f, 64.0f, 15.6f},
                         {15.0f, 26.0f, 36.0f, 42.0f, 44.0f, 11.4f}};
const f32 kPace = 1.105f;     // of the rest (as free_move.cpp reloadPace)
const f32 kHurry = 1.6f;      // of the end, once he wants to shoot
const f32 kSoundIn = 20.0f;   // frames into the recording its first shell is in
const f32 kSoundOut = 7.0f;   // and that sound is over
const int kSounds = 8;

bool gOn;
int gLv, gNeed, gIn;          // shells to go in, those in
int gStage;                   // 0 to the first, 1 to the next ones, 2 the end
bool gStop;                   // no more after this one
bool gPumped;                 // the pump was heard
int gHeard;                   // shells whose sound has begun
struct Sound {
    u32 id;                   // 0 free
    f32 left;                 // frames until it is cut
} gSound[kSounds];
int gTest = -1;               // the runtime test: shells asked for (no inventory there)
int gTestIn;

// Shells the gun takes now, as cItemMgr::reload would load; 0 also with endless ammunition (nothing is loaded then)
int wanted()
{
    if (gTest >= 0) {
        return gTest;
    }
    cItem* w = ItemMgr.weapon();
    if (!w) {
        return 0;
    }
    const u16 id = ItemMgr.weaponId();
    const int room = WeaponId2ChargeNum(id, w->getBulletLevel() + 1);
    const int have = w->bullet & 0x1FFF;
    const int stock = ItemMgr.num(WeaponId2BulletId(id, w->getBulletType()));
    if (room == 0x8000 || have >= room) {
        return 0;
    }
    return room - have < stock ? room - have : stock;
}

bool loadOne()
{
    if (gTest >= 0) {
        gTestIn++;
        return true;
    }
    cItem* w = ItemMgr.weapon();
    if (!w || wanted() <= 0) {
        return false;
    }
    cItem* box = ItemMgr.minimumSearch(WeaponId2BulletId(ItemMgr.weaponId(), w->getBulletType()));
    if (!box) {
        return false;
    }
    if (box->num <= 1) {
        ItemMgr.combine(w, box, 1);  // the last one of its box: the game takes the box away
    } else {
        box->num--;
        w->bullet = (w->bullet & 0xE000) | (((w->bullet & 0x1FFF) + 1) & 0x1FFF);
    }
    return true;
}

// The motion goes on `by` frames further (or back), in the same pose
void jump(cModel* m, f32 by)
{
    MOTION_INFO& w = m->Motion;
    if (!w.pMot) {
        return;
    }
    f32 to = w.Seq_frame + by;
    to = to < 0.0f ? 0.0f : to;
    const f32 pace = w.Seq_speed;
    MotionSetCore(m, &w, w.pMot, 0, 0, w.Mot_attr, (int) to);
    w.Seq_speed = pace;
    w.Seq_frame = to;
    w.Seq.Frame = w.Seq_old.Frame = (u16) (to * 64.0f);
}

void quiet(bool now)
{
    for (Sound& s : gSound) {
        if (s.id && (now || (s.left -= 1.0f) <= 0.0f)) {
            SndStop(s.id, 0);
            s.id = 0;
        }
    }
}

f32 leadPace()
{
    const f32 p = kLevel[gLv].first / kSoundIn;  // the sound needs its time before the first shell
    return p < kPace ? p : kPace;
}

}  // namespace

extern "C" {

// Patch 1013 (wep07.cpp moveReload, objWep.cpp endReload): 1 while the shells go in one by one: no loading all at once,
// no recording of a whole reload, no pump's sound of its own
int re4_shells_own(void)
{
    return gOn ? 1 : 0;
}

// Shells in by now of a reload that goes on (free_move.cpp: the aim's key may end it)
int re4_shells_in(void)
{
    return gOn ? gIn : 0;
}

// free_move.cpp re4_reload_quick_end: -1 not here, 1 the reload without aiming may end, 0 not yet
int re4_shells_done(void)
{
    if (!gOn) {
        return -1;
    }
    return gStage == 2 && pPL && pPL->Motion.Seq_frame >= kLevel[gLv].settled ? 1 : 0;
}

// free_move.cpp reloadPace, every frame after his routine; `now`: he reloads (routine 0/6/4). The pace of his motion and
// the gun's, 0: the usual
float re4_shells_step(void* player, void* weapon, int now)
{
    cPlayer* pl = (cPlayer*) player;
    cObjWep* gun = (cObjWep*) weapon;
    if (!now || !pl || !gun) {
        if (gOn) {
            gOn = false;
            quiet(true);
            re4_log("shells: %d of %d went in%s", gIn, gNeed, gStage == 2 ? "" : ", broken off");
        }
        return 0.0f;
    }
    if (!gOn) {
        const int lv = pG->weapon_lv_reload > 2 ? 0 : pG->weapon_lv_reload;
        void* mot = re4_move_tactical_reload(lv);
        if (!mot || (void*) pl->Motion.pMot != mot || pl->Motion.Seq_frame > 4.0f || pl->r_no_3 != 1) {
            return 0.0f;
        }
        gNeed = wanted();
        if (gNeed <= 0) {
            return 0.0f;
        }
        gOn = true;
        gLv = lv;
        gIn = gStage = gHeard = 0;
        gStop = gPumped = false;
        quiet(true);
        if (gun->m_StopSeId) {
            SndStop(gun->m_StopSeId, 0);
            gun->m_StopSeId = 0;
        }
        static int said;
        if (said < 6) {
            said++;
            re4_log("shells: %d to go in one by one (reload level %d)", gNeed, lv);
        }
    }
    const Level& l = kLevel[gLv];
    const f32 way = l.last - l.first;
    if (gIn > 0 && !gStop && gTest < 0 && joyFireTrg()) {
        gStop = true;
    }
    f32 f = pl->Motion.Seq_frame;
    if (gStage < 2 && f >= (gStage == 0 ? l.first : l.last)) {
        const bool loaded = loadOne();
        gIn += loaded ? 1 : 0;
        const bool more = loaded && gIn < gNeed && !gStop;
        const f32 by = gStage == 0 ? (more ? 0.0f : way) : (more ? -way : 0.0f);
        if (by != 0.0f) {
            jump(pl, by);
            jump(gun, by);
            f += by;
        }
        gStage = more ? 1 : 2;
    }
    const f32 each = way / l.each;
    // the sounds: each begins so long before its shell that it is heard as it goes in
    quiet(false);
    if (gStage < 2) {
        const f32 next = gStage == 0 ? (l.first - f) / leadPace() : (l.last - f) / each;
        while (gHeard < gNeed && !(gStop && gHeard > gIn) && next + (f32) (gHeard - gIn) * l.each <= kSoundIn) {
            const f32 in = next + (f32) (gHeard - gIn) * l.each;
            for (Sound& s : gSound) {
                if (!s.id) {
                    s.id = gTest >= 0 ? 0 : SndCall(2, 0x21, &gun->getPartsPtr(0)->world, 0, 0, 0);
                    s.left = in + kSoundOut;
                    break;
                }
            }
            gHeard++;
        }
    }
    if (gStage == 2 && !gPumped && f >= l.pump) {
        gPumped = true;
        if (gTest < 0) {
            SndCall(2, 2, &gun->getPartsPtr(0)->world, 0, 0, 0);
        }
    }
    if (gStage == 2 && f >= l.end && pl->r_no_3 == 1 && gTest < 0 && joyKamae()) {
        pl->setRno(0, 6, 1, 0);  // the rest of the motion is the aim standing still
        gun->Motion.Seq_speed = 1.0f;
        return 0.0f;
    }
    return gStage == 0 ? leadPace() : gStage == 1 ? each : gStop ? kHurry : kPace;
}

// The runtime test: `need` shells into the gun (`pl` in the reload at its first frame, the gun beside him): the frames it
// took, those that went in in *in, the greatest jump of the gun's part 0 between two frames (sine of its turn) in *most, how far
// its pump had gone back (mm) when he may go on in *back and how far it still was then in *open
int re4_shells_test(void* player, void* weapon, int level, int need, int* in, float* most, float* back, float* open)
{
    cPlayer* pl = (cPlayer*) player;
    cObjWep* gun = (cObjWep*) weapon;
    gTest = need;
    gTestIn = 0;
    gOn = false;
    pG->weapon_lv_reload = level;
    int n = 0;
    f32 last = 0.0f, rest = 0.0f;
    bool done = false;
    *most = *back = *open = 0.0f;
    for (; n < 600; n++) {
        const f32 pace = re4_shells_step(pl, gun, 1);
        if (pace <= 0.0f || (gStage == 2 && pl->Motion.Seq_frame >= kLevel[gLv].end)) {
            break;
        }
        pl->Motion.Seq_speed = gun->Motion.Seq_speed = pace;
        MotionSequenceCtrl(&pl->Motion);
        gun->motionMove();
        const f32 at = gun->getPartsPtr(0)->l_mat[0][2];
        const f32 d = at > last ? at - last : last - at;
        *most = n && d > *most ? d : *most;
        last = at;
        const f32 pump = gun->getPartsPtr(1)->l_mat[0][3];
        rest = n ? rest : pump;
        const f32 way = pump > rest ? pump - rest : rest - pump;
        if (!done) {
            *back = way > *back ? way : *back;
            *open = way;
            done = re4_shells_done() == 1;
        }
    }
    *in = gTestIn;
    re4_shells_step(0, 0, 0);
    gTest = -1;
    return n;
}

}  // extern "C"
