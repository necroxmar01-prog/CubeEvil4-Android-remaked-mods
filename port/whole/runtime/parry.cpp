// Knife parry (the app menu's Controls page, "Knife parry"; wish of DevJunior, 08.11.2026, in the spirit of the
// 2023 remake). Compiled with the game's flags into libre4_main. Off (the default): nothing here changes the game.
//
// The knife key (L; or, in the knife stance, the slash key A) pressed opens a short window (kWindow game frames).
// A blow that would land in it is turned aside: EmAtkHitCk2 (em_sub.cpp, every enemy's attack sphere against
// Leon; patch 0900) asks re4_parry_hit first and misses then, and so does every blow for kGuard frames after it
// (the rest of that swing). Leon answers with his own knife slash: the knife routine's slash step (r_no_1 0xB,
// r_no_2 2, as the routine sets it on the fire key), the knife key kept down until his stance is up; the slash
// hits the attacker as any knife slash does (he is at arm's length), so it staggers him by the game's own rules.
// Grabs and the like (SetPlDamage, PlSetDamage called straight) are not attack spheres and are not parried; but a
// Ganado's hold (em10: the front choke NeckHang, the hold from behind Backhold, the dynamite hold Bombhold; patch
// 0917; wish of DevJunior, 12.11.2026, the remake's knife escape) breaks with the knife key within kGrabWindow game
// frames of the grab: the Ganado goes at once into the game's own break-free move, as after a won button mash (Leon
// kicks or elbows him off, the Ganado takes the damage of that move and goes down). Later in the hold only the
// game's mash frees him.
// The clash rings as metal: the villagers' own "weapon knocked away" SE, 0x3F of the attacker's block (em10
// gives every axe, sickle and knife it throws setSeDamage(8, 0x3F, em->id): the clink when Leon shoots it out
// of the air), else their armour hit 0xD (em10 / em25 / em2c / em2d / em32 when a hit strikes armour); the
// attacker being the villager (em10's ids, those of Dmg_tbl_em10) nearest the blow, the sound at his position
// as the game plays its own (0.99.4-mods 6b5329d played only 0xD, at the blow, and stayed silent on the device:
// the plain villagers' block has no armour hit).
#include "types.h"
#include "global.h"
#include "main.h"
#include "joy.h"
#include "player.h"
#include "em.h"
#include "snd.h"
#include "pl_body.h"
#include "pl_sub.h"
#include "pl_wep.h"
#include "motion.h"
#include "game.h"
#include "em_sub.h"
#include "em10.h"
#include "emwep.h"
#include "camera.h"
#include "cam_ctrl.h"
#include "atari.h"
#include "math_sub_decl.h"
#include "rnd.h"
#include "act_btn.h"

#include <math.h>
#include <stdlib.h>

extern cPlayer* pPL;
extern "C" int re4_parry_on(void);  // runtime/aim_options.cpp
extern "C" void re4_achv_mod(int what, const void* em);  // runtime/achievements.cpp
extern "C" void re4_log(const char* fmt, ...);
extern "C" void re4_knife_tap_input(void* pl);  // runtime/melee.cpp: a tap of the knife key slashes (patch 0922)
extern "C" void re4_knife_parry_mark(void);
extern "C" void* re4_csaw_motion(int i);
extern "C" void re4_release_breath(void* pl);  // runtime/breath.cpp
extern "C" void re4_impact(const Vec* at, void* victim);
extern "C" void re4_breath_one(void* em, int frames);
extern "C" void re4_elite_open(void* em);  // runtime/challenge_foes.cpp
extern "C" void* re4_csaw_pair(int push, float* x, float* z, float* ang, float* heading, unsigned* end,
                                float* apart);  // runtime/finisher.cpp
extern "C" void* re4_csaw_enemy(int push, void** seq, unsigned* last);  // runtime/finisher.cpp: the Ganado's half
extern "C" int re4_fists_striking(void);  // runtime/fists.cpp: Leon in a blow of the fists' combo  // runtime/melee.cpp: the mod's chainsaw clash (0 the block, 1 the push)

extern "C" int re4_plays_as_leon(void);  // runtime/cheats.cpp: Leon, or HUNK in the story (his skeleton and motions)
namespace {

const int kWindow = 10;  // game frames after the key's press in which a blow is parried (a third of a second)
const int kGuard = 24;   // game frames after a parry in which no blow lands
const int kSlash = 10;   // game frames the slash may wait for his knife stance
const int kGrabWindow = 30;  // game frames after a grab in which the knife key breaks it (one second)

int gWindow = 0;
int gGuard = 0;
const int kBuffer = 15;  // game frames a press during his hit reaction waits for its end (half a second)
int gBuffered = 0;
// frames since the knife key was last pressed (the chainsaw's window: kSawWindow; device report 16.11.2026: "the
// window for the clash should be bigger")
const int kSawWindow = 20;
int gPressAge = 1000;
int gSlash = 0;
int gParries = 0;
const void* gGrabEm = 0;  // the enemy whose hold started last (patch 0917)
int gGrabFrames = 0;      // game frames of that hold so far
int gEscapes = 0;
// The chainsaw parried (device report 15.11.2026: "when I parry the chainsaw there is no clash"): its swing's hit
// (em10CsawHitCk) goes through EmAtkHitCk2 too, so the parry used to turn it aside like any blow and the saw's catch,
// where the clash happens, never came. Now a parried saw swing connects; its catch becomes the clash.
const int kSawFrames = 20;  // game frames the parried saw may take to catch
void* gSawEm = 0;
int gSawFrames = 0;
int gSawLife = 0;           // Leon's life before the saw's hit (em10CsawHitCk sets it to 1)

bool villager(int id);

// Leon can parry: free, or in a blow of the fists' combo (device report 04.12.2026, "a veces no sale el parry": the
// knife key during a blow went to the combo's next blow only, and the Ganado's swing landed)
void parryPrompt(cPlayer* pl);  // below: the prompt as in the remake

bool canParry(const cPlayer* pl)
{
    return pl && (pl->r_no_0 == 0 || re4_fists_striking());
}

bool villagerId(int id)
{
    return villager(id);
}

// The villagers' family (em10, em_dm_val.cpp's Dmg_tbl_em10 ids): SE 0xD of their block is the armour hit.
bool villager(int id)
{
    return (id >= 0x10 && id <= 0x20) || id == 0x22 || id == 0x25 || id == 0x3A;
}

// The enemy whose blow was turned aside: the nearest active one to the blow (runtime/melee.cpp's parry answer hits
// him; the mod's parry moves do not swing the blade at him as the knife's slash does)
cEm* gAttacker;

// (Mods, 1.12.2026, DevJunior: "even if I aim fast and shoot I can parry fast, stun and then melee", the 2023 game's
// flow) The knife key while a gun is up (aiming, its shot, the gun going down) takes the knife at once: the knife
// routine's start (0xB, 0), as the game's rocket launcher does on the knife key; until then the gun's own steps let
// go of it only once the shot or the lowering were done. A reload (r_no_2 4) is not cut short. And a parried
// attacker of the villagers' family is stunned once the answer's slash is through (kStunAfter frames): the head
// shot's stagger (R0 2 / R1 1 Dm_Head), which offers the game's kick / suplex prompt.
const int kStunAfter = 12;
cEm* gStunEm;
int gStunTimer;

bool gunUp(const cPlayer* pl)
{
    if (pl->r_no_0 != 0 || pG->weapon_no == 0xD || !re4_plays_as_leon()) {
        return false;  // the rocket launcher does it itself
    }
    if (pl->r_no_1 == 6) {
        return pl->r_no_2 != 4;
    }
    return pl->r_no_1 == 0 && pl->r_no_2 == 2;  // wepDown: the gun going down
}

// The gun out of sight and the knife in the hand at once (DevJunior, 02.12.2026, a picture: the knife and the rifle in
// his hands together): the knife routine hides the gun only on its draw's frame 4 (pl_knife.cpp knife_r3_ready10),
// which the quick knife and the parry's slash, cut in at once, may never play; its end shows the gun again.
void knifeOut(cPlayer* pl)
{
    const int w = pG->weapon_no;
    const bool hand = w == 0x13 || w == 0x16 || w == 0x17 || w == 0x19 || w == 0x1F || w == 0x20;
    if (pl->Wep && (hand ? pl->Wep->m_pWepHand : pl->Wep->m_pWep)) {
        setWepTrans(pl, 0);  // (its own switch: these show the second object)
    }
    if (pl->Body) {
        pl->Body->setKnife(true);
    }
}

// The knife in his hand in Leon's own movements (routine 0) without the knife's routine (0xB): left there by a blow, a grab or
// another routine that cut the knife's off (DevJunior, 31.12.2026, a picture: the blade standing out of the shotgun he aims).
// The launcher's routine shows it by itself (0xD)
bool strayKnife(const cPlayer* pl)
{
    return pl->r_no_0 == 0 && pl->r_no_1 != 0xB && pG->weapon_no != 0xD && pl->Body && VALID_PTR(pl->Body->m_pKnife) &&
           pl->Body->m_pKnife->mat[0][0] != 0.0f;
}

void quickKnife(cPlayer* pl, const char* why)
{
    pl->r_no_0 = 0;
    pl->r_no_1 = 0xB;
    pl->r_no_2 = 0;
    pl->r_no_3 = 0;
    knifeOut(pl);
    static int said;
    if (said < 3) {
        said++;
        re4_log("parry: the knife at once from the gun (%s)", why);
    }
}

bool villagerId(int id);

void stunStep()
{
    if (gStunTimer <= 0 || --gStunTimer > 0) {
        return;
    }
    cEm* em = gStunEm;
    gStunEm = 0;
    bool live = false;
    for (cEm* m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
        live = live || m == em;
    }
    if (!live || !em || em->hp <= 0 || !villagerId(em->id)) {
        return;
    }
    // walking, attacking or in the small hit reaction: stunned; held, falling, dying, an event's: left alone
    if (!(em->r_no_0 == 1 && em->r_no_1 < 0x33) && !(em->r_no_0 == 2 && em->r_no_1 == 0)) {
        re4_log("parry: the parried villager is busy (routine %d / 0x%x): not stunned", em->r_no_0, em->r_no_1);
        return;
    }
    re4_elite_open(em);
    em->dmg.m_PosFrom = pPL->pos;
    em->setRno(2, 1, 0, 0);
    re4_log("parry: the villager (id 0x%x) stunned: the melee prompt is his", (unsigned) em->id);
}

void noteAttacker(Vec* pos)
{
    gAttacker = 0;
    f32 bestD = 1500.0f * 1500.0f;
    for (cEm* m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
        const f32 dx = m->pos.x - pos->x;
        const f32 dz = m->pos.z - pos->z;
        const f32 d = dx * dx + dz * dz;
        // enemies only (0x10..0x3F): Leon himself (id 0) is in the list too and stands nearest to the blow (device
        // report 19.11.2026: "on a parry the camera and Leon turn right instead of toward the attack"; the log: the
        // answer "hit the attacker, enemy id 0x0, 0 away"), Ashley (1) and the merchant as well
        if (d < bestD && m->hp > 0 && m != (cEm*) pPL && m->id >= 0x10 && m->id < 0x40) {
            bestD = d;
            gAttacker = m;
        }
    }
}

// The metal clash at the blow: the armour hit of the nearest villager within reach (none: silent).
void clash(Vec* pos)
{
    cEm* best = 0;
    f32 bestD = 2500.0f * 2500.0f;
    for (cEm* m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
        if (!villager(m->id)) {
            continue;
        }
        const f32 dx = m->pos.x - pos->x;
        const f32 dz = m->pos.z - pos->z;
        const f32 d = dx * dx + dz * dz;
        if (d < bestD) {
            bestD = d;
            best = m;
        }
    }
    if (best) {
        const u32 se = SndCall(8, 0x3F, &best->pos, best->id, 0, best);
        if (se == 0) {
            SndCall(8, 0xD, &best->pos, best->id, 0, best);
        }
        re4_log("parry: clash SE %s (enemy id 0x%x)", se ? "0x3F" : "0xD", (unsigned) best->id);
    } else {
        re4_log("parry: no villager near the blow, no clash SE");
    }
}

}  // namespace

extern "C" {

// mod_preload.cpp, each frame of a room: a knife left in his hand put away after two frames, the gun shown again
void re4_knife_guard(void)
{
    static int frames, said;
    if (!pPL || !re4_plays_as_leon() || !strayKnife(pPL)) {
        frames = 0;
        return;
    }
    if (++frames < 3) {
        return;
    }
    frames = 0;
    pPL->Body->setKnife(false);
    const int w = pG->weapon_no;
    const bool hand = w == 0x13 || w == 0x16 || w == 0x17 || w == 0x19 || w == 0x1F || w == 0x20;
    if (pPL->Wep && (hand ? pPL->Wep->m_pWepHand : pPL->Wep->m_pWep)) {
        setWepTrans(pPL, 1);
    }
    if (said++ < 8) {
        re4_log("knife: left in his hand (routine 0 / %d, weapon %d): put away", (int) pPL->r_no_1, w);
    }
}

// runtime/quick_shot.cpp: the one its bullet hit reels, as a parried one
void re4_stun_villager(void* em)
{
    gStunEm = (cEm*) em;
    gStunTimer = 3;
}

// Patch 0900's hook (re4_player_input, cPlayer::keyConfig, before the routines read the keys).
void re4_parry_input(cPlayer* pl)
{
    re4_knife_tap_input(pl);
    if (!pl || !re4_parry_on() || pG->pl_type == 1) {
        gWindow = gGuard = gSlash = gBuffered = 0;
        return;
    }
    if (gWindow > 0) {
        gWindow--;
    }
    if (gSawFrames > 0 && --gSawFrames == 0) {
        gSawEm = 0;
    }
    if (gGuard > 0) {
        gGuard--;
    }
    const bool knifeKey = (Key.trg & 0x800) || (Joy[0].trg & 0x40);
    const bool slashKey = pl->r_no_1 == 0xB && (Key.trg & 0x80);
    if (gPressAge < 1000) {
        gPressAge++;
    }
    // (Mods, 19.11.2026, DevJunior: "when I want to parry after the blows it reacts slowly") a press during his hit
    // reaction (routine 1) is kept kBuffer frames: the window opens as soon as he is back on his feet, not only on a
    // new press
    if (gBuffered > 0) {
        gBuffered--;
    }
    if (pl->r_no_0 == 1 && knifeKey) {
        gBuffered = kBuffer;
    }
    stunStep();
    parryPrompt(pl);
    if (knifeKey && gunUp(pl)) {
        quickKnife(pl, "the knife key");
    }
    if (canParry(pl) && (knifeKey || slashKey || gBuffered > 0)) {
        if (!knifeKey && !slashKey) {
            re4_log("parry: the press during the hit reaction opens the window now");
        }
        gWindow = kWindow;
        gPressAge = 0;
        gBuffered = 0;
    }
    if (gSlash > 0) {
        gSlash--;
        if (pl->r_no_0 != 0) {
            gSlash = 0;  // hurt or in an event after all
        } else if (gunUp(pl)) {
            quickKnife(pl, "a parried blow");
            Key.on |= 0x800;  // the knife key held until his stance is up
            Joy[0].on |= 0x40;
        } else if (pl->r_no_1 == 0xB) {
            if (pl->r_no_2 != 2) {
                pl->r_no_2 = 2;  // the slash, as pl_knife's stance step sets it on the fire key
                pl->r_no_3 = 0;
                knifeOut(pl);  // the draw (where the gun goes) may be skipped
                re4_knife_parry_mark();  // a mod's parry answers it (runtime/melee.cpp, patch 0922)
            }
            gSlash = 0;
        } else {
            Key.on |= 0x800;  // the knife key held until his stance is up
            Joy[0].on |= 0x40;
        }
    }
}

}  // extern "C"

namespace {

// The parry's prompt as in the remake (DevJunior, 05.12.2026: "falta el aviso de parry como en el remake en el
// gameplay"): while a Ganado within kPromptReach swings a weapon at Leon (axe, shield, sickle, scythe, claw, chainsaw:
// em10 routines 0x26..0x2D, 0x2F, 0x31) and Leon can parry, the action button shows "L" with the game's "guard"
// text (ACT_GUARD, DISP_L, as r226's knife fight). It runs nothing (no function; DISP_L never fires in checkButton): the
// knife key stays the parry's. The same prompt in a Ganado's hold while the knife still breaks it (re4_grab_escape).
const f32 kPromptReach = 2600.0f;

bool swingsAt(const cEm* m)
{
    if (m->id == 0x22) {  // a plaga dog's jump (em22 JumpAtk, patch 1039), from as far as he jumps
        return m->hp > 0 && m->r_no_0 == 1 && m->r_no_1 == 0xD && m->l_pl < 4600.0f * 4600.0f;
    }
    if (!villager(m->id) || m->hp <= 0 || m->r_no_0 != 1 || m->l_pl > kPromptReach * kPromptReach) {
        return false;
    }
    const int r = m->r_no_1;
    return (r >= 0x26 && r <= 0x2D && r != 0x28) || r == 0x2F || r == 0x31;
}

// (DevJunior, 06.12.2026: "el botón de esquivar es demasiado grande … aparece todo el tiempo incluso en tiempo bala y no
// deja hacer el ataque Melee"; "el botón de parry … como un cuchillo pequeño en la interfaz de la vida … que se ilumine
// intenso cuando sea el momento justo") no more action button: the prompt took the button's place (the kick's and the
// finishers' prompts did not show) and read "dodge" with L. Instead the knife's mark in the life ring (patch 0974,
// re4_parry_glow): gGlow is set here each frame, 2 while a Ganado swings at Leon, 3 in the moment a press parries: his
// blow's hit frames (the sequence's Free bits 0/1, as em10 sweeps em10AtkCk on them) begin within kGlowLead game
// frames, or run already.
const int kGlowLead = 9;  // a press up to this many frames before the hit frames still holds the window (kWindow 10)
int gGlow = 0;
int gGrabGlow = 0;        // game frames the knife still breaks a hold (re4_grab_escape)

// game frames until m's hit frames (0: they run), -1: none ahead in its sequence
int framesToHit(const cEm* m)
{
    const SEQUENCE_DATA* seq = m->Motion.pSeq_top;
    if (m->Motion.Seq_old.Free & 3) {
        return 0;
    }
    if (!seq || m->Motion.Seq_frame < 0.0f) {
        return -1;
    }
    const int now = (int) m->Motion.Seq_frame, n = m->Motion.Seq_frame_num;
    const f32 speed = m->Motion.Seq_speed > 0.05f ? m->Motion.Seq_speed : 1.0f;
    for (int i = now + 1; i < n && i <= now + 60; i++) {
        if (seq[i].Free & 3) {
            return (int) (((f32) i - m->Motion.Seq_frame) / speed + 0.5f);
        }
    }
    return -1;
}

void parryPrompt(cPlayer* pl)
{
    gGlow = 0;
    if (!pl || !re4_plays_as_leon()) {
        return;
    }
    gGlow = 1;
    if (gGrabGlow > 0) {
        gGrabGlow--;
        gGlow = 3;
        return;
    }
    if (!canParry(pl) || pl->dmg.isDamage()) {
        return;
    }
    for (cEm* m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
        if (swingsAt(m)) {
            const int t = framesToHit(m);
            const int g = t >= 0 && t <= kGlowLead ? 3 : 2;
            if (g > gGlow) {
                gGlow = g;
            }
            static int told;
            if (g == 3 && told < 3) {
                told++;
                re4_log("parry: the knife's mark lights up (Ganado id 0x%x, routine 0x%x, %d frames to the hit)",
                        (unsigned) m->id, (unsigned) m->r_no_1, t);
            }
        }
    }
}

// The chainsaw Ganado whose swing is cutting now (C_SawAtk 0x2F / C_SawCriAtk 0x31 on its saw's hit frames, the
// sequence's Free 1 that em10CsawHitCk asks), else 0. Found among all the enemies, not by the blow's place: the saw's
// hit sphere lies up to 1.5 m from its holder (device report 15.11.2026: the parry still turned the saw aside). Only
// the chainsaw holders reach those two routines (em10.cpp: Wep_type 4); the weapon kind is not asked (device report
// 16.11.2026: Dr. Salvador, id 0x15 Wep_type 4, still turned aside: the check asked 0xC, not the chainsaw).
cEm* sawSwinging()
{
    for (cEm* m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
        if (villager(m->id) && m->hp > 0 && m->r_no_0 == 1 && (m->r_no_1 == 0x2F || m->r_no_1 == 0x31) &&
            EM10_WK(m)->pWeapon && (m->Motion.Seq_old.Free & 1)) {
            return m;
        }
    }
    return 0;
}

}  // namespace

extern "C" {

// Patch 0900 (EmAtkHitCk2, em_sub.cpp, after an enemy's attack sphere at pos found Leon): 1 = this blow misses.
// Patch 0935 (em2b.cpp em2b_R1_Catch, El Gigante reaching for Leon; wish of DevJunior, 19.11.2026: "dodge when the
// giant is about to grab you"): 1 while the giant's dash escape prompt (L+R) may show: Leon on his feet (his move
// routine, not hurt), the player Leon, within kGiantReach of the giant
int re4_giant_dodge(void* p)
{
    const f32 kGiantReach = 7000.0f;
    cEm* em = (cEm*) p;
    if (!em || !pPL || !re4_plays_as_leon() || pPL->r_no_0 != 0 || pPL->dmg.isDamage() || em->r_no_1 != 0x11 ||
        em->l_pl > kGiantReach * kGiantReach) {
        return 0;
    }
    static void* said;
    if (said != em) {
        said = em;
        re4_log("parry: El Gigante reaches for Leon: L+R dodges (%.0f mm away)", (double) sqrtf(em->l_pl));
    }
    return 1;
}

// Patch 0974 (cockpit.cpp BulletInfo::move, each frame the life ring shows): the knife parry's mark, 0 hidden (the
// parry off, Ashley), 1 faint, 2 a Ganado swings at Leon, 3 the moment a press of the knife key parries
int re4_parry_glow(void)
{
    if (!re4_parry_on() || !re4_plays_as_leon() || !pPL) {
        return 0;
    }
    return gGlow;
}

int re4_parry_hit(Vec* pos)
{
    if (!re4_parry_on()) {
        return 0;
    }
    // a parried chainsaw (the window open, or the guard of a parry just before): the saw connects and its catch
    // becomes the clash, every time
    // (the saw's window is wider than a blow's: a press up to kSawWindow frames before its hit)
    if ((gWindow > 0 || gGuard > 0 || gSawFrames > 0 || gPressAge <= kSawWindow) && pPL && pPL->r_no_0 == 0 &&
        re4_plays_as_leon()) {
        if (cEm* saw = sawSwinging()) {
            if (gSawEm != saw) {
                gSawLife = pG->pl_life;
                re4_log("parry: the chainsaw's swing parried (window %d, guard %d): its catch becomes the clash",
                        gWindow, gGuard);
            }
            gSawEm = saw;
            gSawFrames = kSawFrames;
            gWindow = 0;
            gPressAge = 1000;
            return 0;
        }
    }
    if (gGuard > 0) {
        return 1;
    }
    if (gWindow > 0 && canParry(pPL)) {
        if (pos) {
            noteAttacker(pos);
        }
        gWindow = 0;
        gGuard = kGuard;
        gSlash = kSlash;
        gParries++;
        re4_achv_mod(2, 0);
        if (gAttacker && re4_plays_as_leon()) {
            gStunEm = gAttacker;
            gStunTimer = kStunAfter;
        }
        re4_log("parry: a blow turned aside (%d so far%s)", gParries, pPL->r_no_0 ? ", during a fists' blow" : "");
        if (pos) {
            clash(pos);
        }
        return 1;
    }
    return 0;
}

}  // extern "C"

namespace {

// The chainsaw clash (wish of DevJunior, 13.11.2026: "the clash when you parry the chainsaw man, as in the remake";
// patch 0924). The game's own struggle when the saw catches Leon (em10 C_SawHit, R1 0x30: the button mash PlGacha,
// more than 30 presses or the end of the saw's motion break him free, the Ganado staggers back with 0xFE; a failed
// mash kills him) becomes the clash when the knife key's parry window is open as the saw connects: Leon holds the
// saw off with his knife (the mod's chc0_jack_pl_2nd_wp5300 1200, melee.dat entry 24: its block, held from kHold
// while he mashes, then its push), no blood, no death timer, the metal clash sound instead of the cutting one. The
// overhead swing (C_SawCriAtk, otherwise the one-shot decapitation C_SawCriHit) goes into the same clash when parried.
// Without the mod's motions Leon struggles with the game's own 0x101 / 0x102, still without dying.
// the block's frame he holds while the mash goes on: the knife at his head's height, where the Ganado's saw comes
// in the game's own catch motion (0xFB, at Leon's neck; 16.11.2026: "the animation is not right": at frame 60 he
// held it above his head, over the saw)
const f32 kHold = 95.0f;
const int kClashSe = 12;     // frames between the metal clash sounds
// the push that frees him (the mod's 1202, 80 frames): from its frame 12 (the knife still against the saw, a moment
// before the shove), at 1.3 times its speed, done at its frame 62 (he stands again; the rest is idling). Device video
// 16.11.2026: "Leon takes long to push the enemy away and recover": he played on through the block's 95 frames left
// (the push only at its frame 140) while the Ganado was already thrown back.
const u16 kPushFrom = 12;
const f32 kPushSpeed = 1.3f;
const f32 kPushEnd = 62.0f;
cEm* gClashEm;               // the chainsaw Ganado in the clash
int gClashSe;
bool gClashCut;              // the cutting sound stopped
// (DevJunior, 05.12.2026: "tampoco la del choque de sierras con el doctor Salvador", the enemy's side found in his
// 03_Enemigos_y_Ganados: chc0_grapple_2nd_wp5300 1200 / 1202) the Ganado plays the remake's clash too: the block
// (finish.dat kind 8) from the clash's first frame, held at Leon's hold frame scaled to its length while the mash goes
// on, the push (kind 9) in place of his stagger back 0xFE (patch 0924, re4_csaw_push_motion)
bool gClashEnemy;            // his block set
f32 gClashHold;              // its frame held

// (DevJunior's video, 05.12.2026: "se atraviesan") the pair's distance in the clash: the game's catch puts Leon 853 mm
// in front of the Ganado (the saw at his neck); the remake's block motions lean both forward, their heads met. From
// the clash's first frame both step apart (half each, through their catch offsets, closed at the catch's own rate) to
// kClashGap between their feet; RE4_CLASH_GAP=mm on the PC.
const f32 kClashGap = 1150.0f;
// (DevJunior, 06.12.2026, second video: "la animación de pelea con la motosierra no coincide, se atraviesan … y se quedan
// trabados antinaturalmente") with the pair from the pack (finish.dat kinds 8 / 9: Leon's and the Ganado's halves of the
// same clip) Leon plays its own half, not melee.dat's, and both stand where the pair has them (gPair); while the mash
// goes on they do not freeze on one frame but rock around it (kSway frames each way, a kSwayRate beat), both on the
// same beat
// The pair (the remake's chc0_jack_pl / chc0_grapple_2nd_wp5300 1200, both halves one clip, 190 game frames): the
// Ganado comes in from 1.6 m (frames 0..20), the knife holds the saw with their hips 1.11..1.19 m apart (source metres,
// 1440 mm in the pair's 1244 mm a metre) from frame 20 to 135, he is thrown back from 140 (2.8 m at the end), Leon
// stands again by 175. The game's catch comes when the saw already touches him: both start on kLockFrom, placed
// kLockGap apart the way the pair has them (its frame 0's place, the distance of the lock), play the lock as it is,
// rock round kLockEnd if the mash lasts longer, and when he breaks free go on into the pair's own throw (kPairThrow)
// together, Leon done at kPairDone. Frames as parts of Leon's half (pair packs of other lengths).
void* gClashBlock;           // Leon's block motion in this clash (the pair's or melee.dat's), 0 the game's
bool gPair;                  // the pair's own halves and places
f32 gPoseW;                  // his arms' hold on the saw (re4_csaw_clash_pose)
f32 gPairEnd;                // Leon's half's last frame
bool gThrowFix;              // the Ganado's throw set by the game (frame 0): to be put on Leon's frame
f32 gSway;                   // the rocking's phase
const f32 kSway = 4.0f;
const f32 kSwayRate = 0.28f;
// (DevJunior, 23.12.2026: "la sierra requiere un ligero ajuste hacia arriba, ya que esta atravesando el cuchillo de Leon")
// the lock rocks round frame 70, the knife still held over his head: from 85 on the clip lowers it to his chin, the blade
// on it went through his face
const f32 kLockFrom = 20.0f / 190.0f, kLockEnd = 70.0f / 190.0f, kPairThrow = 138.0f / 190.0f,
          kPairDone = 175.0f / 190.0f;
// (DevJunior, 23.12.2026: "despues de la pelea con Leon se bugea y las animaciones no se ven bien") after the shove Leon stayed
// bent double for a second: up again from kRiseFrom on at kRiseSpeed; the Ganado stood frozen in the throw's last pose, then
// charged out of it with the saw up in one step: from kThrownTo on he straightens up as he does in the game's own break
// free (0xFE from kRecover on), open to a shot meanwhile (re4_csaw_thrown)
const f32 kRiseFrom = 150.0f / 190.0f, kRiseSpeed = 1.7f;
const f32 kThrownTo = 170.0f / 190.0f;
const u16 kRecover = 36;
cEm* gThrown;                // the Ganado flying back in the pair's throw
int gThrownStep;             // 1 getting up
const f32 kLockGap = 1370.0f;  // (1440 until 22.12.2026: his left hand did not reach the saw's front handle)

f32 clashGap()
{
    static f32 gap = -1.0f;
    if (gap < 0.0f) {
        const char* v = getenv("RE4_CLASH_GAP");
        gap = v && *v ? (f32) atof(v) : kClashGap;
        if (gap < 600.0f || gap > 2500.0f) {
            gap = kClashGap;
        }
    }
    return gap;
}

// Both apart to clashGap(): what is left of their catch offsets taken into account
void clashSpread(cPlayer* pl, cEm* em)
{
    Vec pp, ep, d;
    PSVECAdd(&pl->pos, &pl->Catch_pos_adj, &pp);
    PSVECAdd(&em->pos, &em->Catch_pos_adj, &ep);
    PSVECSubtract(&pp, &ep, &d);
    d.y = 0.0f;
    const f32 mag = PSVECMag(&d);
    if (mag < 1.0f) {
        return;
    }
    PSVECScale(&d, &d, (clashGap() - mag) / mag * 0.5f);
    PSVECAdd(&pl->Catch_pos_adj, &d, &pl->Catch_pos_adj);
    PSVECSubtract(&em->Catch_pos_adj, &d, &em->Catch_pos_adj);
    re4_log("parry: the clash's pair from %.0f to %.0f mm apart", (double) mag, (double) clashGap());
}

// Both where the clash's pair has them (finish.dat's x, z, ang, heading; EmCatchPLSet type 2: each closes half the
// gap through his catch offset, the Ganado turned as the pair has him, as re4_grab_turn), without SetPlDamage (Leon
// is in his routine already)
void clashPlace(cPlayer* pl, cEm* em, f32 x, f32 z, f32 ang, f32 heading)
{
    f32 r = em->ang.y;
    r = LIMIT_ANGLE(r + Muku(&em->pos, &pl->pos, r, PI));
    em->Catch_dir = Muku2(em->ang.y, r, PI);
    r = pl->ang.y + Muku(&pl->pos, &em->pos, pl->ang.y, PI);
    r = LIMIT_ANGLE(r + ang);
    pl->Catch_dir = Muku2(pl->ang.y, r, PI);
    Mtx m;
    PSMTXRotRad(m, 'y', LIMIT_ANGLE(pl->ang.y + pl->Catch_dir));
    TransMatrix(m, &pl->pos);
    Vec p = {x, 0.0f, z}, d;
    PSMTXMultVec(m, &p, &p);
    PSVECSubtract(&p, &em->pos, &d);
    d.y = 0.0f;
    PSVECScale(&d, &d, 0.5f);
    PSVECScale(&d, &pl->Catch_pos_adj, -1.0f);
    em->Catch_pos_adj = d;
    em->Catch_dir = LIMIT_ANGLE(em->Catch_dir + heading - PI + ang);
    em->Catch_at_adj = em->pos;
    pl->Catch_at_adj = pl->pos;
    re4_log("parry: the clash's pair places them: the Ganado %.0f, %.0f mm in front, turned %.0f degrees", (double) x,
            (double) z, (double) (ang * 57.29578f));
}

void endClash(cPlayer* pl)
{
    pl->Body->setKnife(false);
    setWepTrans(pl, 1);
    EndPlDamage();
    pl->dmg.set(0, 30);
    if (gClashEm && gClashEm->hp > 0) {
        re4_breath_one(gClashEm, 100);  // Dr. Salvador winded: he comes on, but not with the saw at once
    }
    re4_release_breath(pl);
    gClashEm = 0;
}

// Leon's routine of the clash (in place of plem10_C_SawHit): r_no_2 0 start, 1 the block, 2 / 3 the push
void plCsawClash(cPlayer* pl)
{
    StaFlagOn(pG, STA_PL_CATCHED);
    pl->dmg.set(0, 10);
    pl->subArc = pl->pEmCatch->subArc;
    pl->dmg.set(0, 2);
    cEm* em = pl->pEmCatch;
    switch (pl->r_no_2) {
    case 0: {
        f32 x, z, ang, heading;
        unsigned end = 0;
        f32 apart = 0.0f;  // CubeEvil4 Studio's "apart" for csaw-block (Combat, pairs), on the lock's distance
        void* pair = re4_csaw_pair(0, &x, &z, &ang, &heading, &end, &apart);
        gPair = pair != 0 && end > 20;
        gPairEnd = (f32) end;
        gClashBlock = gPair ? pair : re4_csaw_motion(0);
        gSway = 0.0f;
        gThrowFix = false;
        MotionSetCore(pl, &pl->Motion, gClashBlock ? gClashBlock : PL_ARC_PTR(pl->subArc, 0x101), 0, 5, 1,
                      gPair ? (u16) (kLockFrom * gPairEnd) : 0);
        if (gPair) {
            const f32 d = sqrtf(x * x + z * z);  // the pair's frame-0 place, at the lock's distance
            const f32 gap = kLockGap + apart > 600.0f ? kLockGap + apart : 600.0f;
            if (d > 1.0f) {
                x *= gap / d;
                z *= gap / d;
            }
        }
        setWepTrans(pl, 0);
        pl->Body->setKnife(true);
        pl->atari.set(400.0f, 700.0f, 10);
        if (gPair) {
            clashPlace(pl, em, x, z, ang, heading);
        } else {
            clashSpread(pl, em);
        }
        pl->r_no_2++;
    }
    case 1:
        {
            // the knife against the saw while he mashes: the pair's lock as it plays, then rocking round its end (or,
            // with melee.dat's block, round kHold), not frozen
            const f32 hold = gPair ? kLockEnd * gPairEnd - kSway : kHold;
            if (gClashBlock && pl->Motion.Seq_frame >= hold) {
                gSway += kSwayRate;
                pl->Motion.Seq_speed = 0.0f;
                pl->Motion.Seq_frame = hold + kSway * sinf(gSway);
            }
        }
        EmCatchMotionMove(pl, 0.3f, 0.2f);
        if (em->r_no_0 != 1 || em->r_no_1 != 0x30) {
            endClash(pl);
            break;
        }
        if (em->r_no_2 >= 2) {
            pl->r_no_2 = 2;
        }
        break;
    case 2: {
        void* push = 0;
        if (gPair) {
            // on into the pair's own throw (a 5-frame blend from the lock), the Ganado on the same frame
            MotionSetCore(pl, &pl->Motion, gClashBlock, 0, 5, 1, (u16) (kPairThrow * gPairEnd));
            // (DevJunior, 06.12.2026: "se traba": the rocking left his pace at 0, so he stood in the lock's pose for
            // good and the clash never ended) at full pace again
            pl->Motion.Seq_speed = 1.0f;
            gThrowFix = true;
        } else if ((push = re4_csaw_motion(1)) != 0) {
            MotionSetCore(pl, &pl->Motion, push, 0, 4, 1, kPushFrom);  // the shove at once, with the Ganado's
            pl->Motion.Seq_speed = kPushSpeed;
        } else if (gClashBlock) {
            pl->Motion.Seq_speed = 1.0f;  // on into the block motion's own push
        } else {
            MotionSetCore(pl, &pl->Motion, PL_ARC_PTR(pl->subArc, 0x102), 0, 5, 1, 0);
        }
        re4_log("parry: Leon broke free of the chainsaw clash");
        re4_impact(&pl->pos, em);  // the others round them thrown back
        pl->r_no_2++;
    }
    case 3:
        if (pl->Motion.Seq_speed <= 0.0f) {
            pl->Motion.Seq_speed = 1.0f;  // never stuck in the push
        }
        if (gThrowFix && em->r_no_2 >= 3) {
            // the game set his throw (patch 0924, re4_csaw_push_motion: the pair's half) from frame 0: on Leon's frame
            if (em->Motion.Seq_frame < pl->Motion.Seq_frame - 2.0f) {
                em->Motion.Seq_frame = pl->Motion.Seq_frame;
            }
            gThrowFix = false;
        }
        if (gPair && pl->Motion.Seq_frame >= kRiseFrom * gPairEnd) {
            pl->Motion.Seq_speed = kRiseSpeed;
        }
        if (MotionMove(pl, 0) || (!gPair && re4_csaw_motion(1) && pl->Motion.Seq_frame >= kPushEnd) ||
            (gPair && pl->Motion.Seq_frame >= kPairDone * gPairEnd)) {
            endClash(pl);
        }
        break;
    }
    pl->Catch_at_adj = pl->pos;
    pl->subArc = pl->subArc2;
}

}  // namespace

extern "C" {

// Patch 0924 (em10.cpp em10_R1_br_C_SawCriAtk): 1 when the knife key's parry window is open (the overhead swing then
// takes the clash, R1 0x30, instead of the decapitation)
int re4_csaw_parry_open(void)
{
    return re4_parry_on() && re4_plays_as_leon() && pPL &&
           ((gSawEm && gSawFrames > 0) || ((gWindow > 0 || gPressAge <= kSawWindow) && pPL->r_no_0 == 0));
}

// Patch 0924 (em10_R1_C_SawHit, its first frame): Leon's routine for the catch: the clash's when parried, else `orig`
void* re4_csaw_clash_routine(void* em, void* orig)
{
    if (!re4_csaw_parry_open()) {
        gClashEm = 0;
        return orig;
    }
    if (gSawEm == em && gSawFrames > 0 && gSawLife > 1) {
        pG->pl_life = gSawLife;  // the saw's hit left him at 1: the clash takes no life
    }
    gSawEm = 0;
    gSawFrames = 0;
    gWindow = 0;
    gParries++;
    re4_achv_mod(3, 0);
    gClashEm = (cEm*) em;
    gClashSe = 0;
    gClashCut = false;
    gClashEnemy = false;
    re4_log("parry: the chainsaw parried: the clash (%d parries so far)", gParries);
    return (void*) plCsawClash;
}

// Patch 0924 (em10_R1_C_SawHit, its struggle step, each frame): in the clash the mash with its button icon, no death
// timer, no blood on the saw, the metal clash instead of the cutting sound
void re4_csaw_clash_frame(void* p)
{
    cEm* em = (cEm*) p;
    if (em != gClashEm) {
        return;
    }
    FREE_EM10* w = EM10_WK(em);
    // the game's mash: its button icon (ActBtn DISP_GACHA) and the presses counted (m_GachaCtr; C_SawHit itself never
    // calls it, so in the GameCube game the struggle shows no icon and the mash never frees him: the saw always kills).
    // More than 30 (1.5x on the easy levels) break him free.
    PlGachaMove();
    w->Timer = 2;   // the death comes when Timer and Timer2 have run out
    w->Timer3 = 2;  // the blood on the saw every other frame when it runs out
    if (!gClashCut) {
        gClashCut = true;
        SndStop(w->TmpU32, 0);
        w->TmpU32 = 0;
    }
    if (!gClashEnemy) {
        gClashEnemy = true;
        gPoseW = 0.0f;
        void* seq = 0;
        unsigned last = 0;
        void* block = re4_csaw_enemy(0, &seq, &last);
        // (06.12.2026, DevJunior: "se bugea en sus animaciones y responde algo más lento que yo") his routine comes
        // before Leon's first clash frame: the pair is looked up here too (it was the last clash's or none: the first
        // clash started him on frame 0, the approach, 20 frames behind Leon)
        {
            f32 x, z, ang, heading, apart;
            unsigned end = 0;
            gPair = re4_csaw_pair(0, &x, &z, &ang, &heading, &end, &apart) != 0 && end > 20;
            gPairEnd = (f32) end;
        }
        if (block && seq && last > 1) {
            // the pair's half on Leon's frames (both halves start together), else scaled to its length
            MotionSetCore(em, &em->Motion, block, seq, 5, 1, gPair ? (u16) (kLockFrom * gPairEnd) : 0);
            gClashHold = gPair ? kLockEnd * gPairEnd - kSway : kHold * (f32) last / 190.0f;  // Leon's block: 191 frames
            re4_log("parry: the chainsaw Ganado plays the remake's block (%u frames, held at %.0f)", last,
                    (double) gClashHold);
        } else {
            gClashHold = -1.0f;
        }
    }
    if (gPair && gClashHold > 0.0f && pPL && pPL->pEmCatch == em && pPL->r_no_2 == 1) {
        // the pair's halves are one clip: his frame is Leon's (Leon's routine plays, rocks and holds it)
        em->Motion.Seq_speed = 0.0f;
        em->Motion.Seq_frame = pPL->Motion.Seq_frame;
    } else if (gClashHold > 0.0f && em->Motion.Seq_frame >= gClashHold) {
        em->Motion.Seq_speed = 0.0f;  // his saw against the knife while Leon mashes, rocking on Leon's beat
        em->Motion.Seq_frame = gClashHold + kSway * (gPair ? 1.0f : gClashHold / kHold) * sinf(gSway);
    }
    if (gClashSe-- <= 0) {
        gClashSe = kClashSe;
        SndCall(8, 0x3F, &em->pos, em->id, 0, em);
    }
}

}  // extern "C"

namespace {

// (DevJunior, 09.12.2026, a video of the clash with Dr. Salvador: "reparar animación … del enfrentamiento en caso de
// forcejeo") the remake's pair, retargeted to a Ganado's build, holds the saw at his waist while Leon's knife blocks
// at his head: the blades never meet. While the lock plays (and blending out over the throw) the Ganado's arms bring
// the saw onto the knife.
// (DevJunior, 22.12.2026, video 130086: "el choque no termina de quedar": the saw pointed at Leon's legs, his left hand
// in the air) The saw does not lie in the right hand: em10WeaponSet hangs it 310 mm off it, turned; its axes had been
// measured from two matrices of different frames. Now all of it is worked out from the weapon's own place in the hand
// (its pos and ang) and the model (em10.drs entries 256 / 258: the blade along +z, its teeth's edge at y -70, x -70, the
// rear grip at z -285, the front handle over z 40): the saw is placed first, its lower edge kEdge.z along it on the
// middle of Leon's knife, pointing at him, rising from a grip kBelow under the Ganado's shoulder; then both hands go
// to its handles
const Vec kEdge = {-70.0f, -70.0f, 555.0f};    // the saw's point on the knife
const Vec kFront = {10.0f, 150.0f, 50.0f};     // the front handle, for the left hand
const f32 kRearZ = 285.0f;                     // the rear grip behind the saw's origin
const f32 kKnifeMid = 170.0f;                  // mm along the knife (Leon's right hand's +z) to its middle
const f32 kBelow = 120.0f;                     // the grip under the shoulder
const f32 kKnifeFrom = 60.0f, kKnifeTo = 300.0f;  // mm along the knife, its blade
const f32 kClear = 32.0f;                      // the saw's edge over the highest of it
const f32 kRiseMost = 0.6f, kRiseLeast = -0.35f;
const f32 kLean = 0.2f;                        // the chest's lean toward Leon (11 degrees)
const int kPoseIn = 6;        // frames in and out

Vec pv(f32 x, f32 y, f32 z)
{
    Vec v = {x, y, z};
    return v;
}
Vec psub(const Vec& a, const Vec& b) { return pv(a.x - b.x, a.y - b.y, a.z - b.z); }
Vec padd(const Vec& a, const Vec& b) { return pv(a.x + b.x, a.y + b.y, a.z + b.z); }
Vec pmul(const Vec& a, f32 k) { return pv(a.x * k, a.y * k, a.z * k); }
f32 pdot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
f32 plen(const Vec& a) { return sqrtf(pdot(a, a)); }
Vec punit(const Vec& a)
{
    const f32 l = plen(a);
    return l > 1e-6f ? pmul(a, 1.0f / l) : pv(0.0f, 0.0f, 1.0f);
}
Vec bindOf(const cParts* p)
{
    return pv(-p->lt_inv_mat[0][3], -p->lt_inv_mat[1][3], -p->lt_inv_mat[2][3]);
}
// the direction `d` (world) in the frame of `c`'s rotation (its matrix's columns, scale taken out)
Vec intoFrame(const cCoord* c, const Vec& d)
{
    Vec col[3];
    for (int k = 0; k < 3; k++) {
        col[k] = punit(pv(c->mat[0][k], c->mat[1][k], c->mat[2][k]));
    }
    return pv(pdot(col[0], d), pdot(col[1], d), pdot(col[2], d));
}
void fromTo(const Vec& a, const Vec& b, Quaternion* q)
{
    const f32 d = pdot(a, b);
    const Vec c = pv(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
    const f32 s = sqrtf((1.0f + (d > -0.9999f ? d : -0.9999f)) * 2.0f);
    q->x = c.x / s;
    q->y = c.y / s;
    q->z = c.z / s;
    q->w = s * 0.5f;
}
void turnPart(cParts* p, const Quaternion& q, f32 w)
{
    Quaternion qa, r;
    C_QUATMtx(&qa, p->l_mat);
    C_QUATSlerp(&qa, (Quaternion*) &q, &r, w);
    Vec t = pv(p->l_mat[0][3], p->l_mat[1][3], p->l_mat[2][3]);
    PSMTXQuat(p->l_mat, &r);
    TransMatrix(p->l_mat, &t);
    ScaleMatrix(p->l_mat, &p->scale);
}

// `p` (of `m`) turned so that the world direction `from` becomes `to` (in its parent's frame), by `w`
void turnWorld(cModel* m, cParts* p, const Vec& from, const Vec& to, f32 w)
{
    if (!p || !p->pParent) {
        return;
    }
    Quaternion d, r, q;
    m->partsWorldCalc();
    fromTo(punit(intoFrame(p->pParent, from)), punit(intoFrame(p->pParent, to)), &d);
    C_QUATMtx(&r, p->l_mat);
    q.w = d.w * r.w - d.x * r.x - d.y * r.y - d.z * r.z;  // d * r
    q.x = d.w * r.x + d.x * r.w + d.y * r.z - d.z * r.y;
    q.y = d.w * r.y - d.x * r.z + d.y * r.w + d.z * r.x;
    q.z = d.w * r.z + d.x * r.y - d.y * r.x + d.z * r.w;
    turnPart(p, q, w);
    m->partsWorldCalc();
}
// a direction of `c`'s frame in the world
Vec outOfFrame(const cCoord* c, const Vec& v)
{
    Vec out = pv(0.0f, 0.0f, 0.0f);
    const f32 k[3] = {v.x, v.y, v.z};
    for (int i = 0; i < 3; i++) {
        out = padd(out, pmul(punit(pv(c->mat[0][i], c->mat[1][i], c->mat[2][i])), k[i]));
    }
    return out;
}

// the arm (upper arm `ui`, forearm `fi`, hand `hi`) of `m` with its hand on `g`, the elbow toward `pole`; m's parts
// computed for this frame first (the game computes them again after)
void armOnto(cModel* m, int ui, int fi, int hi, const Vec& g, const Vec& pole, f32 w)
{
    cParts* u = m->getPartsPtr(ui);
    cParts* f = m->getPartsPtr(fi);
    cParts* h = m->getPartsPtr(hi);
    if (!u || !f || !h || !u->pParent) {
        return;
    }
    const Vec restUF = psub(bindOf(f), bindOf(u)), restFH = psub(bindOf(h), bindOf(f));
    m->partsWorldCalc();
    // (22.12.2026) the lengths as they are drawn: Dr. Salvador is scaled up
    const f32 l1 = plen(psub(f->world, u->world)), l2 = plen(psub(h->world, f->world));
    if (l1 < 1.0f || l2 < 1.0f) {
        return;
    }
    const Vec s = u->world;
    const Vec dv = psub(g, s);
    f32 dist = plen(dv);
    const Vec dir = punit(dv);
    dist = dist > l1 + l2 - 1.0f ? l1 + l2 - 1.0f : dist < 1.0f ? 1.0f : dist;
    const f32 along = (l1 * l1 - l2 * l2 + dist * dist) / (2.0f * dist);
    const f32 hh = l1 * l1 - along * along;
    const Vec pp = punit(psub(pole, pmul(dir, pdot(pole, dir))));
    const Vec e = padd(padd(s, pmul(dir, along)), pmul(pp, hh > 0.0f ? sqrtf(hh) : 0.0f));
    const Vec reach = padd(s, pmul(dir, dist));
    Quaternion qu, qf;
    fromTo(punit(restUF), punit(intoFrame(u->pParent, psub(e, s))), &qu);
    turnPart(u, qu, w);
    m->partsWorldCalc();
    fromTo(punit(restFH), punit(intoFrame(u, psub(reach, e))), &qf);
    turnPart(f, qf, w);
}

}  // namespace

extern "C" {

// Patch 0978 (em10.cpp em10_R1_C_SawHit, after its catch's motion moved): the clash's Ganado's arms bring the saw onto
// Leon's knife while the lock plays, out again over the throw
void re4_csaw_clash_pose(void* p)
{
    cEm* em = (cEm*) p;
    if (!em || em != gClashEm || !gPair || !pPL) {
        gPoseW = 0.0f;
        return;
    }
    const bool lock = pPL->pEmCatch == em && pPL->r_no_2 == 1;
    gPoseW += lock ? 1.0f / kPoseIn : -1.0f / kPoseIn;
    gPoseW = gPoseW < 0.0f ? 0.0f : gPoseW > 1.0f ? 1.0f : gPoseW;
    if (gPoseW <= 0.0f) {
        return;
    }
    const cParts* knifeHand = pPL->getPartsPtr(10);
    cParts* hand = em->getPartsPtr(10);
    cParts* shoulder = em->getPartsPtr(7);
    const cEm* wep = (const cEm*) EM10_WK(em)->pWeapon;
    if (!knifeHand || !hand || !hand->pParent || !shoulder || !wep) {
        return;
    }
    const Vec knife = padd(knifeHand->world, pmul(outOfFrame(knifeHand, pv(0.0f, 0.0f, 1.0f)), kKnifeMid));
    Vec toLeon = psub(pPL->pos, em->pos);
    toLeon.y = 0.0f;
    toLeon = punit(toLeon);
    const Vec up = pv(0.0f, 1.0f, 0.0f);
    const Vec right = pv(-toLeon.z, 0.0f, toLeon.x);  // his right (forward (sin, cos), right (-cos, sin))
    turnWorld(em, em->getPartsPtr(3), up, punit(padd(up, pmul(toLeon, kLean))), gPoseW);
    // the saw's axes in the world: its blade (+z) at Leon, its top (+y) up
    f32 rise = (knife.y - (shoulder->world.y - kBelow)) / (kEdge.z + kRearZ);
    rise = rise < kRiseLeast ? kRiseLeast : rise > kRiseMost ? kRiseMost : rise;
    const Vec sz = padd(pmul(toLeon, sqrtf(1.0f - rise * rise)), pmul(up, rise));
    const Vec sy = punit(psub(up, pmul(sz, pdot(up, sz))));
    const Vec sx = pv(sy.y * sz.z - sy.z * sz.y, sy.z * sz.x - sy.x * sz.z, sy.x * sz.y - sy.y * sz.x);
    // (23.12.2026) the edge over the whole of the knife's blade, not through it: it lies aslant, its middle alone was on it
    const Vec along = outOfFrame(knifeHand, pv(0.0f, 0.0f, 1.0f));
    const f32 slant = pdot(along, sy);
    const f32 lift = kClear + (slant > 0.0f ? slant * (kKnifeTo - kKnifeMid) : slant * (kKnifeFrom - kKnifeMid));
    const Vec rest = padd(knife, pmul(sy, lift));
    const Vec origin = psub(rest, padd(padd(pmul(sx, kEdge.x), pmul(sy, kEdge.y)), pmul(sz, kEdge.z)));
    // the right hand that holds it so: its turn = the saw's times the inverse of the weapon's own in the hand
    Vec ang = wep->ang;
    Mtx rw;
    RotMatrix(rw, &ang);
    Vec h[3];
    for (int k = 0; k < 3; k++) {
        h[k] = padd(padd(pmul(sx, rw[k][0]), pmul(sy, rw[k][1])), pmul(sz, rw[k][2]));
    }
    const Vec grip = psub(origin, padd(padd(pmul(h[0], wep->pos.x), pmul(h[1], wep->pos.y)), pmul(h[2], wep->pos.z)));
    const Vec front = padd(origin, padd(padd(pmul(sx, kFront.x), pmul(sy, kFront.y)), pmul(sz, kFront.z)));
    armOnto(em, 7, 8, 10, grip, padd(right, pmul(up, -0.7f)), gPoseW);
    armOnto(em, 13, 14, 16, front, padd(pmul(right, -1.0f), pmul(up, -0.5f)), gPoseW);
    em->partsWorldCalc();
    Mtx local;
    for (int k = 0; k < 3; k++) {
        const Vec c = intoFrame(hand->pParent, h[k]);
        local[0][k] = c.x;
        local[1][k] = c.y;
        local[2][k] = c.z;
        local[k][3] = 0.0f;
    }
    Quaternion q;
    C_QUATMtx(&q, local);
    turnPart(hand, q, gPoseW);
    static unsigned said;
    if (gPoseW >= 1.0f && said < 6) {
        said++;
        em->partsWorldCalc();
        re4_log("parry: the clash's saw on the knife: rising %.0f degrees, the grip %.0f mm off the right hand, the front "
                "handle %.0f mm off the left", (double) (asinf(rise) * 57.29578f),
                (double) plen(psub(hand->world, grip)),
                (double) (em->getPartsPtr(16) ? plen(psub(em->getPartsPtr(16)->world, front)) : -1.0f));
    }
}

// Patch 0924 (em10_R1_C_SawHit R2 2, Leon broke free): the Ganado's motion as he is thrown back: the remake's push
// (finish.dat kind 9) in the clash, else `orig` (0xFE); *seq its sequence (else the caller's 0xFF)
void* re4_csaw_push_motion(void* p, void* orig, void** seq)
{
    cEm* em = (cEm*) p;
    if (!em || em != gClashEm || gClashHold <= 0.0f) {
        return orig;
    }
    void* s = 0;
    unsigned last = 0;
    if (gPair) {
        // the pair's own throw: his block half goes on (Leon's routine puts it on Leon's frame, kPairThrow)
        void* block = re4_csaw_enemy(0, &s, &last);
        if (block && s) {
            em->Motion.Seq_speed = 1.0f;
            *seq = s;
            gThrown = em;
            gThrownStep = 0;
            re4_log("parry: the chainsaw Ganado is thrown back as in the remake's pair");
            return block;
        }
    }
    void* push = re4_csaw_enemy(1, &s, &last);
    if (!push || !s) {
        return orig;
    }
    em->Motion.Seq_speed = 1.0f;
    *seq = s;
    re4_log("parry: the chainsaw Ganado is pushed back as in the remake (%u frames)", last);
    return push;
}

// Patch 1011 (em10_R1_C_SawHit R2 3, each frame): `end` his thrown motion's end; true once he stands again
int re4_csaw_thrown(void* p, int end)
{
    cEm* em = (cEm*) p;
    if (!em || em != gThrown) {
        return end;
    }
    if (gThrownStep == 0) {
        if (!end && em->Motion.Seq_frame < kThrownTo * gPairEnd) {
            return 0;
        }
        gThrownStep = 1;
        MotionSetCore(em, &em->Motion, PL_ARC_PTR(em->subArc, 0xFE), PL_ARC_PTR(em->subArc, 0xFF), 10,
                      (em->flag & 0x1000000) ? 0x41 : 1, kRecover);
        em->Motion.Seq_speed = 1.0f;
        re4_log("parry: the chainsaw Ganado straightens up after the throw");
        return 0;
    }
    em->dmg.m_Timer = 0;
    if (end) {
        gThrown = 0;
    }
    return end;
}

// Patch 1006 (em10_R1_C_SawHit R2 2): the frame his throw begins on. It began on 0 and jumped to Leon's a frame later: the
// clip's own way in between (he comes in from 1.6 m) was made at once, so he stood in Leon instead of flying back from him,
// his legs crossing over (DevJunior, 22.12.2026, video 130284: "despues del combate de sierras se buguean sus animaciones")
int re4_csaw_push_start(void* p)
{
    return p && p == gClashEm && gPair && gClashHold > 0.0f ? (int) (kPairThrow * gPairEnd) : 0;
}

// Patch 0927 (em10_R1_C_SawHit, in place of its close cut-in camera em10CamMoveCri): 1 = the clash's camera is set.
// The remake's shot of the clash (DevJunior, 05.12.2026, video: "la cámara no es como el remake en ese enfrentamiento";
// the shot of 16.11.2026 stood behind Leon's left shoulder and showed his back, the Ganado's head behind his): from the
// side, a little behind Leon, at the locked blades' height, the two in profile: Leon at the left, the Ganado facing
// him at the right, the knife and the saw between them in the middle; a slight shake with the saw; pulled in front of
// walls as the game's. Built from the two positions (not Leon's matrix: his block motion turns him).
int re4_csaw_clash_cam(void* p)
{
    cEm* em = (cEm*) p;
    if (!em || em != gClashEm || !pPL) {
        return 0;
    }
    FREE_EM10* w = EM10_WK(em);
    CAMERA* c = &pG->Camera;
    Vec f, mid;
    PSVECSubtract(&em->pos, &pPL->pos, &f);
    f.y = 0.0f;
    if (PSVECMag(&f) < 1.0f) {
        f.x = sinf(pPL->ang.y);
        f.z = cosf(pPL->ang.y);
    }
    VECNormalize(&f, &f);
    const Vec right = {-f.z, 0.0f, f.x};  // Leon's right (his matrix's -x)
    PSVECAdd(&pPL->pos, &em->pos, &mid);
    PSVECScale(&mid, &mid, 0.5f);
    mid.y = pPL->pos.y;
    Vec a, b;
    a.x = mid.x + right.x * 2300.0f - f.x * 700.0f;
    a.y = mid.y + 1450.0f;
    a.z = mid.z + right.z * 2300.0f - f.z * 700.0f;
    b.x = mid.x + f.x * 100.0f;
    b.y = mid.y + 1350.0f;
    b.z = mid.z + f.z * 100.0f;
    PosToPos(&c->param.Target, &b, &w->Cam.param.Target, 1.0f);
    PosToPos(&c->param.Campos, &a, &w->Cam.param.Campos, 1.0f);
    Vec j = {fRand1_1() * 6.0f, fRand1_1() * 6.0f, fRand1_1() * 6.0f};
    PSVECAdd(&w->Cam.param.Campos, &j, &w->Cam.param.Campos);
    PSVECAdd(&w->Cam.param.Target, &j, &w->Cam.param.Target);
    Vec d, hit;
    PSVECSubtract(&w->Cam.param.Campos, &w->Cam.param.Target, &d);
    if (PSVECMag(&d) > 10.0f) {
        VECNormalize(&d, &d);
        PSVECScale(&d, &d, 250.0f);
        PSVECAdd(&w->Cam.param.Campos, &d, &w->Cam.param.Campos);
        if (EatMgr.hitCheck(&w->Cam.param.Target, &w->Cam.param.Campos, &hit, 0, 0x8000, 0)) {
            w->Cam.param.Campos = hit;
        }
        PSVECSubtract(&w->Cam.param.Campos, &d, &w->Cam.param.Campos);
    }
    w->Cam.param.Fovy = 50.0f;
    w->Cam.Up.x = 0.0f;
    w->Cam.Up.y = 1.0f;
    w->Cam.Up.z = 0.0f;
    PSVECSubtract(&w->Cam.param.Campos, &w->Cam.param.Target, &d);
    w->Cam.Distance = PSVECMag(&d);
    CameraSetOrientationUp(&w->Cam);
    CamCtrl.SetExtraCamera(&w->Cam);
    return 1;
}

// runtime/melee.cpp: the attacker of the last parried blow while still active and alive, else 0
void* re4_parry_attacker(void)
{
    for (cEm* m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
        if (m == gAttacker) {
            return m->hp > 0 ? m : 0;
        }
    }
    return 0;
}

// Patch 0917 (em10.cpp, the first frame of a Ganado's hold on Leon: NeckHang, Backhold, Bombhold).
void re4_grab_start(void* em)
{
    gGrabEm = em;
    gGrabFrames = 0;
}

// Patch 0917 (the same holds, each frame Leon is held): 1 = the knife key broke the hold now; the enemy's routine then
// goes into its break-free step.
int re4_grab_escape(void* em)
{
    if (!re4_parry_on() || pG->pl_type == 1 || em != gGrabEm) {
        return 0;
    }
    if (gGrabFrames > kGrabWindow) {
        return 0;
    }
    gGrabFrames++;
    gGrabGlow = 2;  // the knife's mark full while the knife still breaks the hold (06.12.2026: no action button)
    if ((Key.trg & 0x800) || (Joy[0].trg & 0x40)) {
        gGrabFrames = kGrabWindow + 1;  // once per hold
        gEscapes++;
        re4_log("parry: a hold broken with the knife (%d so far)", gEscapes);
        return 1;
    }
    return 0;
}

}  // extern "C"
