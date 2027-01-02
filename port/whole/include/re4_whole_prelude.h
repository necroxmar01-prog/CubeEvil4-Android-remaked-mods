/* Forced include for every game unit of the whole-program port build. */

/* The platform C library is declared before any game header. Game headers
 * redeclare a few C functions themselves (memcpy in joy.h, sprintf in xml.h);
 * after the system declaration those redeclarations are compatible.
 * math_sub.h defines its own inline fabsf, so libm's is renamed here exactly
 * as include/dolphin/types.h does it. */
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>
#define fabsf fabsf_libm
#include <math.h>
#undef fabsf

/* newlib's character class table (include/newlib_local.h, prodg/ctype.h,
 * t_movie): Android's C library declares a pointer of the same name
 * (`const char* _ctype_`), so the game's table is renamed here, after the
 * system declaration (runtime/newlib_ctype.c defines it). */
#define _ctype_ re4_newlib_ctype_

/* Symbol names of operator new / new[] for asm labels (whole_prepare.py
 * SIZE_T_SYMBOLS): the Itanium name depends on the width of size_t. */
/* the Itanium letter of u32 for asm labels (whole_prepare.py GCC295_SYMBOLS) */
#if __SIZEOF_LONG__ == 4
#define RE4_ASM_U32 "m"
#else
#define RE4_ASM_U32 "j"
#endif
#if __SIZEOF_SIZE_T__ == 4
#define RE4_ASM_NEW "_Znwj"
#define RE4_ASM_NEW_ARRAY "_Znaj"
#else
#define RE4_ASM_NEW "_Znwm"
#define RE4_ASM_NEW_ARRAY "_Znam"
#endif

/* Fixed work areas and pool slots on 64 bit (milestone 12, whole_prepare.py
 * lp64_sizes, port/whole/lp64_sizes.json): the GameCube size on ILP32, on LP64
 * the size the classes and the works laid over the areas need there. The value
 * carries the enumerator re4_lp64_size (0) on both widths: the checks in
 * port/tools/m12 see a reviewed size in the syntax tree, also inside other
 * macros (no token names); `+ 0` keeps the value and its type. */
enum { re4_lp64_size = 0 };
#if __SIZEOF_POINTER__ == 4
#define RE4_LP64_SIZE(gc, lp64) ((gc) + re4_lp64_size)
#else
#define RE4_LP64_SIZE(gc, lp64) ((lp64) + re4_lp64_size)
#endif

/* A GameCube byte offset into a structure whose members move on LP64
 * (`(u8*) p + 0x378`, milestone 12, patch 0073): the member's offset, on ILP32
 * checked at compile time against the GameCube value the code had. */
#define RE4_OFS(T, member, gc)                                                              \
    ((void) sizeof(char[(sizeof(void*) != 4 || __builtin_offsetof(T, member) == (gc)) ? 1 : -1]), \
     __builtin_offsetof(T, member))

/* A signed 32-bit value the game turns into a pointer (milestone 12,
 * whole_prepare.py lp64_int_casts, port/whole/lp64_int_casts.json): read as
 * unsigned, so the pointer gets the ILP32 bit pattern; the game's addresses
 * have bit 31 set, which a signed value would extend to 0xFFFFFFFF8xxxxxxx on
 * LP64 (primInit on the Retroid, 17.10.2026). The same value on ILP32. */
#define RE4_ADDR32(x) ((unsigned int) (x))

#ifdef __cplusplus
/* Where the own work of a class derived from B begins (its first member, of type T),
 * for views that reach past B (patch 0074): on LP64 the compiler puts it into B's tail
 * padding (cEm: 0x49C, sizeof 0x4A0; cEsp: 0x10C, sizeof 0x110), so sizeof(B) is not
 * it. On ILP32 checked at compile time against the GameCube value, like RE4_OFS. */
template <class B, class T> struct Re4OwnWork : B {
    T re4_first;
};
#define RE4_OWN(B, T, gc)                                                                         \
    ((void) sizeof(char[(sizeof(void*) != 4 || __builtin_offsetof(Re4OwnWork<B, T>, re4_first) == (gc)) ? 1 : -1]), \
     __builtin_offsetof(Re4OwnWork<B, T>, re4_first))
#endif

/* Entry `no` of an archive with a table (PL_ARC_PTR, patch 0134): u32 count, u32 REL offset, two
 * zero words, then the entries' offsets; the game indexes from the start, so entry k is index
 * k + 4. Some code reads indexes past the table, into the tags behind it ("EFF\0", "BIN\0" ...):
 * Hunk's machine gun (wep29, 48 entries) takes its neck motions from indexes 0x34..0x39, both
 * releases (Leon's TMP, wep11, has them). The GameCube reads those tags big-endian, as offsets of
 * about 1 GB: the pointer lies outside its memory and VALID_PTR2 drops it (cPlNeck::init, the
 * head stays still). The converted archive holds host-order offsets, but the tags are bytes; read
 * little-endian they are offsets of a few MB, a pointer into memory, read as a motion: Mercenaries
 * with Hunk crashed in HermiteInterpolation (tester report 26.10.2026). An index past the count
 * of a table-shaped header reads its word as the GameCube does. Logged once per place
 * (runtime/formats/formats_arc.cpp). */
#ifdef __cplusplus
extern "C" {
#endif
void re4_arc_past_table(unsigned int base, unsigned int no, unsigned int count, unsigned int word);
/* The story's player character (runtime/cheats.cpp, patch 0195): an entry of the player archive that
 * its table lacks (past the table, or an empty tag: the entry shares the next one's offset) is Leon's
 * while a stand-in plays the story, as are his props at 0x70..0x7C while it holds one of his weapons
 * (Krauser keeps his own there); `v` the offset otherwise. */
void* re4_arc_stand_in(const void* arc, unsigned int no, unsigned int v);
/* 1 while a stand-in plays the story with its own entries of the Ganado archives read (runtime/cheats.cpp
 * loadStandInSet: its moves on a Ganado and the Ganado's answers, from its Mercenaries copy): every index
 * 0xFB..0x2BD of an archive of 0x2BA entries asks re4_arc_stand_in, whose own entries the game takes. */
extern int re4_story_ganado;
/* The top of the game's memory (runtime/mod_place.cpp): 0x82FFFFFF as on the GameCube, the end of the place for the
 * mods' character archives once one is read there. port/tools/whole_prepare.py writes it for the constant in the
 * game's checks of "a pointer into game memory" (VALID_PTR, `> 0x82FFFFFF`, `- 0x80000000 > 0x02FFFFFF`). */
extern unsigned int re4_game_top;
/* Patch 0211 (em10.cpp em10_R1_ShotRocket): the model (tpl 0) or texture (tpl 1) of the rocket a Ganado fires: the
 * player archive's index 0x70 / 0x71 as in the original, Leon's where Ada's, Krauser's or Wesker's has none there
 * (runtime/cheats.cpp; declared here, in no game file, so em10.cpp keeps its line numbers). */
void* re4_ganado_rocket(int tpl);
/* Patch 0904 (em10.cpp, Leon's moves on a stunned Ganado; runtime/melee.cpp, declared here so em10.cpp keeps its
 * line numbers): the motion of the move `kind` (0 on a standing enemy, 1 on a kneeling one, 2 the neck break, 3 / 4
 * the enemy's motion and sequence in it), `game` the game's own, taken unless a mod's or HUNK's stands in; and 1
 * when Leon breaks the neck of a standing stunned Ganado instead of kicking (`special`: it has a parasite or core). */
void* re4_melee_motion(int kind, void* game);
int re4_melee_neck(int special);
/* Patch 0904: the Ganado whose stun or kneel prompt Leon answers (runtime/melee.cpp: finishers once he is worn down) */
void re4_melee_target(void* em);
/* The routine of Leon's move on a kneeling stunned Ganado: `game` (plem10Kick), or the axe strike's (patch 0904). */
void* re4_melee_kneel(void* game);
/* Patch 0904: re4_melee_neck gives 2 for the axe execution of a standing stunned Ganado (it kneels, then the axe
 * strike); this is Leon's routine for it. */
void* re4_melee_execute(void);
/* Patch 0928 (em10.cpp DownWakeWait; runtime/finisher.cpp): the prompt of a finisher on a Ganado on the floor. */
void re4_ground_prompt(void* em);
/* Patch 1023 (runtime/vest.cpp): the armour's levels: a level left to buy, its price, what the merchant pays back, a level bought, the
 * first one given, the Buy list asks for texts, the texts, the share of a blow that is left. */
int re4_vest_stock(void);
int re4_vest_price(int id, int price);
int re4_vest_back(int price);
int re4_vest_upgrade(int id);
void re4_vest_new(void* item);
void re4_vest_shop(int on);
unsigned short* re4_vest_text(int no, int type, int count, int lang);
float re4_vest_rate(void);
/* The cheat page's armour (vest.cpp): given at a level, his body due when a sub screen closes; patch 1024 (pl_sub.cpp): he has one. */
int re4_vest_give(int level);
int re4_vest_changed(void);
int re4_vest_worn(void);
/* Patch 1022 (em10.cpp em10SetWaitMotion / WalkMotion / DashMotion; runtime/react.cpp): the remake's stand (`what` 0), walk (1) or
 * run (2) of a mod pack in place of the motion and sequence the game chose. */
void re4_ganado_gait(void* em, int what, void** mot, void** seq);
/* Patch 1021 (em10.cpp DownWakeWait; runtime/crawl.cpp): 1 or 2 when the one lying there sets off crawling or leaps now. */
int re4_crawl_voice(void* em);
/* Patch 1021 (merchant.cpp makeSellingList; runtime/merchant_ammo.cpp): 1 = the bulletproof vest is for sale before its chapter. */
int re4_merchant_vest(int id, int left);
int re4_merchant_ammo_on(void);
int re4_ammo_price(int box_price, int num, int box); /* patch 1072 */
int re4_key_bar_takes(int type, int attr); /* patch 1073 */
void re4_key_bar_task(void);
int re4_ammo_back(int price, int box);
/* Patch 0928 (em10.cpp Dm_NeckBreak): 1 when the armed finisher is one on the floor (the body does not follow Leon). */
int re4_finish_on_floor(void);
/* Patch 0931 (em10.cpp em10_R0_Move, em10FindCk; runtime/finisher.cpp): the stealth kill's prompt behind a Ganado who
 * has not found Leon, and 1 when Leon, walking behind him, is not heard (the near and footstep rules of the sight check
 * left out). */
void re4_stealth_prompt(void* em);
/* Patch 0971 (em10.cpp em10_R0_Move; runtime/dodge.cpp): the Ganados' kick prompt's action (em10KickAction, with
 * patch 0904's melee moves), for the bullet time's melee prompt after a perfect dodge. */
void re4_ganado_kick_action(void* action);
int re4_stealth_unheard(void* em);
/* Patch 0931 (em10SomebodyDamageNowCk): 1 when `hurt` is the stealth kill's Ganado and `watcher` does not see him. */
int re4_stealth_quiet(void* hurt, void* watcher);
/* Patch 0935 (em2b.cpp em2b_R1_Catch; runtime/parry.cpp): 1 when Leon may dodge El Gigante's grab (L+R prompt). */
int re4_giant_dodge(void* em);
/* Patch 0927 (em10.cpp C_SawHit; runtime/parry.cpp): 1 = the chainsaw clash's own camera is set this frame. */
int re4_csaw_clash_cam(void* em);
/* Patch 0926 (em_dm_val.cpp GetWepDmVal; runtime/ashley_gun.cpp): an enemy Ashley's shot hit takes her pistol's
 * firepower level instead of Leon's. */
int re4_ashley_power_level(const void* em, unsigned wep, int lv);
/* Patch 0925 (em10.cpp Dm_Small; runtime/react.cpp): the flinch chosen by the hit zone; a mod's remake reaction of the
 * same zone may take its place (motion, sequence, mirroring). */
void re4_react_motion(void* em, int type, void** m0, void** m1, int* flag);
/* Patch 0966 (em10.cpp Dm_Head; runtime/react.cpp): after the game's head stagger, the remake's of the zone head_front
 * (`front`) or head_back may take its place. */
void re4_react_head(void* em, int front, int flag);
/* Patch 0967 (cam_qfps.cpp CameraQuasiFPS::move; runtime/follow_cam.cpp): the shoulder camera's offset of this frame
 * (a QFPS_OFFSET) into the remake's follow camera while walking and standing (`site` 2 / 3). */
void re4_follow_cam(void* ofs, int site, int init);
/* Patch 1026 (the same function, round hitCheck; runtime/lying.cpp): the camera while he lies, over the ground and steady. */
void re4_lie_cam_ground(void* frame, void* ofs, int init);
void re4_lie_cam_steady(void* ofs, void* point, int init);
void re4_lie_cam_still(void* frame, void* ofs, void* point, int init);
/* Patch 1027 (sce_at.cpp sceAtSetItem; runtime/item_aura.cpp): an item laid out without a light gets one. */
int re4_item_aura_all(void);
// patch 1028 (scroll.cpp), runtime/scene_motion.cpp: a room's scenery list begins; one of its objects and its flags
void re4_scene_motion_room(void);
void re4_scene_motion_object(void* obj, unsigned number, unsigned flags);
/* Patch 0924 (em10.cpp chainsaw C_SawHit / br_C_SawCriAtk; runtime/parry.cpp): the knife parry's clash with the
 * chainsaw: the window open, Leon's clash routine in place of the saw's catch, the clash's rules each frame. */
int re4_csaw_parry_open(void);
void* re4_csaw_clash_routine(void* em, void* orig);
void re4_csaw_clash_frame(void* em);
/* Patch 0978 (em10.cpp C_SawHit, after its catch's motion; runtime/parry.cpp): the clash's arms onto the blades */
void re4_csaw_clash_pose(void* em);
/* Patch 1000 (em10.cpp): a mod's Dr. Salvador in every room (runtime/salvador_skin.cpp) */
void re4_salvador_skin(void* em);
int re4_salvador_skinned(void* em);
// patch 1002 (mods; runtime/finisher.cpp): the grabs of a pack
struct cPlayer;
void re4_grab_back(void* em, void (*leonRoutine)(cPlayer*));
void re4_grab_fail(void* em);
void* re4_grab_fail_leon(void* pl, void* mot);
int re4_grab_dead(void* pl); /* patch 1030 */
int re4_grab_failed(void* em);
// patch 1003 (mods; runtime/finisher.cpp): the grab of one lying on the floor
int re4_grab_floor(void* em);
int re4_grab_drain(void* em, int damage);
// patch 1004 (mods; runtime/react.cpp): a kicked Ganado against a wall; 1 = his routine was changed
int re4_wall_crash(void* em);
void re4_wall_knee(void* em); /* patch 1069 */
int re4_wall_open(void* em);
/* patch 1070 (runtime/event_infos.cpp): the models the port hangs on a cutscene's figure */
int re4_krauser_timer_still(void);  // runtime/krauser_timer.cpp, patch 1071
int re4_krauser_timer_show(int want);
int re4_krauser_timer_turn(int shown);
void re4_info_hang(void* info, void* of);
void re4_info_fresh(void* info);
int re4_info_hung(void* info);
void re4_info_trans(void* info, int show);
/* Patch 0978 (em10.cpp Dm_Small, before its motion moves; runtime/react.cpp): the knee's stun held longer */
void re4_knee_stun(void* em, int knee);
/* Patch 0973 (Sscrn/ss_pzzl.cpp PieceSelect::move): the case's auto sort, runtime/case_sort.cpp */
int re4_case_sort(void* player);
void* re4_csaw_push_motion(void* em, void* orig, void** seq);
/* Patch 1006 (em10.cpp): the frame the clash's throw begins on (runtime/parry.cpp); one lying who is struck (runtime/breath.cpp) */
int re4_csaw_push_start(void* em);
int re4_csaw_thrown(void* em, int end);
int re4_lie_sight(int draw, int noCalc);
int re4_down_hit(void* em);
int re4_finish_life(void* em);
int re4_finish_rises(void* em);
int re4_finish_head(void* em); /* patch 1067 */
int re4_finish_bursts(void* em); /* patch 1068 */
int re4_finish_no_stump(void* em);
void re4_stun_note(void* em);
int re4_tool_keep(void* em); /* patch 1009 */
/* Patches 1019 / 1020 (runtime/mod_items.cpp): the mods' item models and the merchant's backpack */
int re4_mod_item_model(int item, int kind, void** bin, void** tpl);
unsigned* re4_mod_item_piece(int item);
void* re4_backpack_price(int item);
int re4_backpack_stock(void);
unsigned short* re4_backpack_text(int no, int type, int count, int lang);
int re4_backpack_changed(void);
int re4_backpack_case(int size);
int re4_backpack_model(void* model, int where, void** bin, void** tpl);
void re4_backpack_wear(void* model, int where);
/* Patch 1007 (event.cpp ExePacket_SetOm; runtime/salvador_skin.cpp): a cutscene's chainsaw man drawn as the skin */
void re4_salvador_event(const char* name, void** bin, void** tpl);
/* Patch 0923 (pl_wep.cpp cPlayer::weaponInit; runtime/locomotion.cpp): the weapon's module filled the player's motion
 * table; a mod's remake movements take the stand, walk, run and back step. */
void re4_move_table(void* pl);
/* Patch 0922 (pl_knife.cpp knife_r3_fire00; runtime/melee.cpp): 1 when Leon's knife slash plays a mod's hatchet combo
 * (it set the motion), 0 the game's three-way slash. */
int re4_knife_slash(void* pl);
/* Patch 0921 (em10.cpp Dm_NeckBreak; runtime/finisher.cpp): 1 when a finisher is armed and has put Leon in its place
 * with its own routine (EmCatchPLSet), 0 leaves the neck break's catch. */
int re4_finish_catch(void* em);
/* Patch 0916 (embox.cpp emBoxActEvtCk; runtime/melee.cpp): 1 when the action button makes Leon strike the box he
 * faces (the app's "Box strike", the knife's reach), and the prompt's routine for it. */
int re4_box_strike(void* em);
void* re4_box_strike_func(void);
/* Patch 0917 (em10.cpp NeckHang / Backhold / Bombhold; runtime/parry.cpp): a Ganado's hold on Leon starts, and 1 when
 * the knife key breaks it now (the app's "Knife parry", within a second of the grab). */
void re4_grab_start(void* em);
int re4_grab_escape(void* em);
/* Patch 0918 (pl_wep.cpp SearchLockEm, lockInit, lockNext; runtime/lock_on.cpp): the player's lock-on target for the
 * app's "Auto aim" (a Vec* position, the cEm* locked now; 0 none) and the lock's frames. */
void* re4_lock_search(void* pos, void* now);
int re4_lock_frames(int game);
/* Patch 0932 (pl_wep.cpp PlSetLockPitch, PlWepAutoTrack; runtime/lock_on.cpp): the auto aim's start measured from
 * Leon's chest (a Vec*); 1 while the lock's target can be followed. */
void* re4_lock_aim_origin(void* player);
int re4_lock_alive(void* player);
/* Patch 1058 (game.cpp; runtime/core_bridge.cpp): 0 the old room's memory goes, 1 the new room's enemies have theirs. */
void re4_room_memory(int there);
/* Patch 1059 (trans.cpp commonScreenMatSub; runtime/far_pose.cpp): 1 a far enemy (a cModel*, its first cModelInfo*) keeps
 * the frame before's pose; each part's buffers there: copied (kept 1) or noted once made (0). */
int re4_far_pose(void* model, void* first);
void re4_far_pose_part(void* part, int kept);
/* Patch 1060 (light.cpp cLightMgr::setEnv; runtime/fog_ease.cpp): the frames the fog takes to a new area's, the disc's passed in. */
int re4_fog_frames(int frames);
/* patch 1061, read.cpp: the module in a character's archive is his (runtime/os_link.cpp) */
void re4_player_module(int type, void* rel);
/* patch 1063, objWep.cpp: the weapon in the left hand (runtime/quick_shot.cpp) */
void re4_quick_mount(void* weapon);
/* patch 1062, pad.cpp: two players: a cutscene ends when both want it (runtime/netplay.cpp) */
void re4_net_scene_key(void);
/* Patch 1057 (pl_wep.cpp cPlWep::lockMove; runtime/lock_on.cpp): the auto aim's snap and follow, every aiming frame. */
void re4_lock_move(void* player);
/* Patch 0993 (cam_ctrl.cpp CameraControl::getCameraDirection, the aim's start; runtime/lock_on.cpp): the turn the
 * aim's start gives Leon (the camera's look angle passed in), none with the auto aim on a target (patch 1057). */
float re4_lock_aim_turn(float camera);
/* Patch 0995 (cam_qfps.cpp CameraQuasiFPS::move; runtime/follow_cam.cpp): the dodge's camera smoothing put back. */
void re4_follow_cam_after(void);
/* Patch 0996 (trans.cpp commonModelTrans; runtime/remake_leon.cpp): 1 = the player drawn as the remake's Leon on his
 * own skeleton (a pack's leon/remake.dat), the game's parts not drawn. */
int re4_remake_leon_draw(void* model, void* view, int flag);
/* Patch 0997 (shadow.cpp shadowModelTrans / shadowModelTrans2): 1 = this model is the player drawn as the remake's Leon
 * (the game's second draw of him with the received shadows is left out). */
int re4_remake_leon_shown(void* model);
/* Patch 0919 (pl_class.cpp cPlayer::moveEyeNormal; runtime/blink.cpp): the eyelid part's angle, scaled by a skin's
 * head (its model byte 0x29, tenths) while the player's file is a mod's. */
float re4_blink_angle(float set);
/* Patch 0905 (title.cpp titleWait; runtime/aim_options.cpp, declared here so title.cpp keeps its line numbers): 1
 * when the app's "Skip intro logos" is on: the title starts at its main menu at once, as when it was shown before. */
int re4_skip_intro(void);
/* Patch 0212 (the gore checks of em10, em25, em2c, em2d, em31, em32, emwep, obj16, r100, r101, r103): the country
 * they see, pSys->eff_country, but the US release's 1 with the Japanese discs and the Korean translation built on
 * them (runtime/game_language.cpp; declared here so the game files keep their line numbers). */
int re4_gore_country(void);
/* Patch 0213 (esp0e, esp45, espgen01): 1 when something lies more than 1 m in front of a glow's light at its screen
 * position (sx, sy; viewZ the light's view-space z): the glow goes off as when its whole ring is hidden
 * (runtime/glow_check.cpp). */
int re4_glow_center_hidden(float sx, float sy, float viewZ);
/* Patch 0214, the app's picture format "Native" (runtime/picture.cpp; declared here so the game files keep their
 * line numbers): re4_view_aspect the aspect of the camera's projection being built (camera.cpp, view.cpp), the
 * screen's wider one while the player plays, else the game's 4:3 (1.3333334f exactly); re4_view_mtx_aspect that of
 * a projection matrix, re4_view_camera_aspect that of pG->Camera's (for what projects with that camera);
 * re4_view_load(type) returns type and notes the camera's projection a picture loads first; re4_view_flat_edge the
 * left (right 0) or right edge of a flat layer `width` wide (mes.cpp) that keeps its shape in a wide picture. */
float re4_view_aspect(void);
float re4_view_mtx_aspect(const float (*m)[4]);
float re4_view_camera_aspect(void);
int re4_view_load(int type);
float re4_view_flat_edge(float width, int right);
/* Patch 0215 (id_sys.cpp, runtime/picture.cpp): the screen matrix an id unit is drawn with, IDSystem::m_scrn_mat or,
 * for the units of the life gauge, that matrix moved into the bottom right corner of the part of the picture the
 * screen shows (re4_core_set_hud_layout). */
float (*re4_hud_scrn(const void* unit))[4];
#ifdef __cplusplus
}
#endif
/* the knife's motions of a player archive (pl_knife.cpp) */
static inline int re4_arc_knife(unsigned int no)
{
    return no == 0x23u || no == 0x24u || no - 0x81u <= 6u;
}
static inline void* re4_arc_entry(const void* table, const void* arc, unsigned int no)
{
    const unsigned int* ofs = (const unsigned int*) table;
    unsigned int base = (unsigned int) (size_t) arc;
    unsigned int v = ofs[no];
    if (no >= 4 && ofs[0] < 0x1000 && ofs[2] == 0 && ofs[3] == 0) {
        if (re4_story_ganado && ofs[0] == 0x2BAu && no - 0xFBu <= 0x2BDu - 0xFBu) {
            return re4_arc_stand_in(arc, no, v);
        }
        if (no - 4 >= ofs[0]) {
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
            v = __builtin_bswap32(v);
            re4_arc_past_table(base, no, ofs[0], v);
#endif
            return re4_arc_stand_in(arc, no, v);
        }
        if (ofs[ofs[0] + no] == 0 || no - 0x70u <= 0xCu || re4_arc_knife(no)) {
            return re4_arc_stand_in(arc, no, v);
        }
    }
    return (void*) (size_t) (unsigned int) (v + base);
}

/* C equivalents of the Gekko instructions of the replaced inline asm. */
#include "re4_ppc.h"

/* acosf / asinf of the game code (whole_prepare.py ARC_CALL: every call outside src/lib): an
 * argument at most RE4_ARC_SLACK beyond +-1 counts as +-1. The game takes the angle between
 * two unit vectors as acosf of their dot product. On the GameCube PSVECNormalize (frsqrte and
 * one Newton step) makes unit vectors a little short, so the product stays within +-1; the port
 * normalizes with 1/sqrtf (C_VECNormalize), its unit vectors can be a last bit long, and
 * acosf(1.0000001) is NaN: the wall step of the insects (em2d, em2c: sinf(acosf(...)) * 700
 * added to the position) put them at NaN on about 30 % of slanted surfaces, where every
 * quadrilateral area counts them inside (tester report 22.10.2026, r21d: the pistons crushed
 * Leon at once, also after each continue). Further out stays NaN, as on the GameCube. The
 * first clamp and every tenfold count are logged (runtime/log.cpp). */
#define RE4_ARC_SLACK 1e-5f
#ifdef __cplusplus
extern "C" {
#endif
void re4_arc_clamped(float x);
#ifdef __cplusplus
}
#endif
static inline float re4_arc_arg(float x)
{
    if (x > 1.0f && x <= 1.0f + RE4_ARC_SLACK) {
        re4_arc_clamped(x);
        return 1.0f;
    }
    if (x < -1.0f && x >= -1.0f - RE4_ARC_SLACK) {
        re4_arc_clamped(x);
        return -1.0f;
    }
    return x;
}
static inline float re4_acosf(float x)
{
    return acosf(re4_arc_arg(x));
}
static inline float re4_asinf(float x)
{
    return asinf(re4_arc_arg(x));
}

/* GameCube inline asm (register pinning, PPC instructions, section
 * directives) has no meaning on ARM or x86 and is dropped. Defined after the
 * system headers, which use __asm__ for symbol redirection. Symbol aliases
 * (`decl asm("name")`) are rewritten to __asm by whole_prepare.py and kept. */
#define asm(...)
#define __asm__(...)

/* C++ declares const-correct overloads of the C search functions; the game
 * assigns their results to char* as C allows. Route the calls to wrappers with
 * the C signatures. */
inline char* re4_strstr(const char* s, const char* n) { return (char*)strstr(s, n); }
inline char* re4_strchr(const char* s, int c) { return (char*)strchr(s, c); }
inline char* re4_strrchr(const char* s, int c) { return (char*)strrchr(s, c); }
inline char* re4_strpbrk(const char* s, const char* a) { return (char*)strpbrk(s, a); }
inline void* re4_memchr(const void* s, int c, size_t n) { return (void*)memchr(s, c, n); }
#define strstr re4_strstr
#define strchr re4_strchr
#define strrchr re4_strrchr
#define strpbrk re4_strpbrk
#define memchr re4_memchr

#ifdef __cplusplus
/* Pointer members of fixed-form structures (fixed_form.json): RE4_P32(T). */
#include "re4_ptr32.h"

/* Two bytes of a big-endian halfword as an array view (u8 v[2] in a union
 * with the halfword, patch 0016): index 0 is the high byte, 1 the low byte,
 * as the original code expects, whatever the host byte order. */
struct Re4BeBytes2 {
    unsigned char v[2];
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    unsigned char& operator[](int i) { return v[1 - i]; }
    const unsigned char& operator[](int i) const { return v[1 - i]; }
#else
    unsigned char& operator[](int i) { return v[i]; }
    const unsigned char& operator[](int i) const { return v[i]; }
#endif
};

/* Big-endian views (port/whole/byte_views.json, applied by whole_prepare.py):
 * the game reads and writes several small fields at once through a cast word
 * pointer (`*(u32*) &col = 0xFF`, colours, tags, AX address pairs). On the
 * GameCube the first field is the most significant part of the word; on ARM
 * and x86 the least. RE4_BE(T, E, p) is the word T over the fields of E bytes
 * at p, each field in host order, the first field most significant, as on the
 * GameCube. RE4_BE_AT(T, p, i) reads part i (counted from the most
 * significant end, as on the GameCube) of the host-order scalar at p. */
template <int N> struct Re4Uint;
template <> struct Re4Uint<1> { typedef unsigned char T; };
template <> struct Re4Uint<2> { typedef unsigned short T; };
template <> struct Re4Uint<4> { typedef unsigned int T; };
template <> struct Re4Uint<8> { typedef unsigned long long T; };

template <class T, int E>
struct Re4BeView {
    typedef typename Re4Uint<sizeof(T)>::T U;
    typedef typename Re4Uint<E>::T Field;
    unsigned char* p;
    explicit Re4BeView(const volatile void* q) : p((unsigned char*) q) {}
    U load() const
    {
        U v = 0;
        for (unsigned k = 0; k < sizeof(T) / E; k++) {
            Field f;
            __builtin_memcpy(&f, p + k * E, E);
            v = (U) ((v << (8 * E)) | f);
        }
        return v;
    }
    void store(U v)
    {
        for (int k = (int) (sizeof(T) / E) - 1; k >= 0; k--) {
            Field f = (Field) v;
            __builtin_memcpy(p + k * E, &f, E);
            v = (U) (v >> (8 * E));
        }
    }
    operator T() const
    {
        U u = load();
        T t;
        __builtin_memcpy(&t, &u, sizeof t);
        return t;
    }
    Re4BeView& operator=(T t)
    {
        U u;
        __builtin_memcpy(&u, &t, sizeof u);
        store(u);
        return *this;
    }
    Re4BeView& operator=(const Re4BeView& o) { return *this = (T) o; }
    template <class V> Re4BeView& operator|=(V v) { return *this = (T) ((T) *this | v); }
    template <class V> Re4BeView& operator&=(V v) { return *this = (T) ((T) *this & v); }
    template <class V> Re4BeView& operator^=(V v) { return *this = (T) ((T) *this ^ v); }
    template <class V> Re4BeView& operator+=(V v) { return *this = (T) ((T) *this + v); }
    template <class V> Re4BeView& operator-=(V v) { return *this = (T) ((T) *this - v); }
};
/* a function, not a constructor call: `RE4_BE(...) = v;` at the start of a
 * statement would otherwise declare a reference */
template <class T, int E>
inline Re4BeView<T, E> re4_be(const volatile void* p)
{
    return Re4BeView<T, E>(p);
}
#define RE4_BE(T, E, p) re4_be<T, E>(p)

template <class T, class O>
inline T re4_be_part(const O* obj, int i)
{
    typename Re4Uint<sizeof(O)>::T whole;
    __builtin_memcpy(&whole, obj, sizeof whole);
    typename Re4Uint<sizeof(T)>::T part =
        (typename Re4Uint<sizeof(T)>::T) (whole >> (8 * (sizeof(O) - (i + 1) * sizeof(T))));
    T t;
    __builtin_memcpy(&t, &part, sizeof t);
    return t;
}
#define RE4_BE_AT(T, p, i) re4_be_part<T>((p), (i))
#endif
