// What the player looks at, for the app's touch controls (DevJunior, 28.12.2026: "el diseño de botones para interfaz de
// inventario y cinemáticas es poco intuitivo, como también salir de los binoculares y menú de compra"): the buttons of play
// ("RUN", "HIT") stood there too, and what leaves the binoculars, the shop and the case is B, which said "RUN". The app shows
// a few buttons with the names they have here (CoreTouch.SCENES). Compiled with the game's flags into libre4_main; the
// number travels in Re4CoreSnapshot.screen, bits 12 to 15 (core_bridge.cpp).
#include "types.h"
#include "global.h"
#include "event.h"
#include "cam_ctrl.h"
#include "mes.h"
#include "sscrn.h"
#include "sce_sys.h"
#include "re4_core.h"

extern GLOBAL_WK* pG;
extern MessageControl cMes;  // game/mes.cpp

extern "C" int re4_game_menu_open(void);  // runtime/state_trace.cpp
extern "C" int re4_movie_playing(void);   // runtime/movie_status.cpp
extern "C" int re4_room_gone(void);       // runtime/core_bridge.cpp
extern "C" int re4_key_bar_shows(void);   // runtime/key_bar.cpp
extern "C" int re4probe_touch_scene(void);

namespace {

// A cutscene runs: 2 START ends it (event.cpp EventMgr::Run), 1 it does not listen; 0 none (a room's script alone). A script may
// listen itself (sce_sys.cpp scenarioCheckEventCancel; the look through the blinds in r100: DevJunior, 28.12.2026, "no puedo
// saltar la escena de la persiana": it had no button)
int cutscene()
{
    int found = 0;
    if (SceSys.event_cancel_enable == 1) {
        return 2;
    }
    if (re4_room_gone()) {
        return 0;
    }
    for (u32 i = 0; i < EvtMgr.nArray; i++) {
        Event* e = EvtMgr.fastAt(i);
        if (e && e->isAlive() && !e->FlgCkStatus(EvtStfEndSleep) && !e->FlgCkStatus(EvtStfEventEnd)) {
            if (!e->FlgCkStatus(EvtStfEvtCancelFalse) && !e->FlgCkStatus(EvtStfDiedemoSet)) {
                return 2;
            }
            found = 1;
        }
    }
    return found;
}

bool messageShown()
{
    for (int i = 0; i < 16; i++) {
        if (i != 1 && (cMes.GetMesStatus(i) & 1u)) {  // (1: the action button's label, act_btn.cpp)
            return true;
        }
    }
    return false;
}

int subScreen(int open, int tab)
{
    if (open & SS_OPEN_SHOP) {
        return RE4_TOUCH_SHOP;
    }
    if (open & SS_OPEN_TERM) {
        return RE4_TOUCH_RADIO;
    }
    if (open & (SS_OPEN_FILE | SS_OPEN_CAP)) {
        return RE4_TOUCH_LIST;
    }
    if (open & SS_OPEN_MAP) {
        return RE4_TOUCH_MAP;
    }
    // the tabs (ss_main.cpp sscrnMainMenu): 0 key items, 1 the case, 2 the map, 3 the files, 4 the way out
    return tab == 1 || (open & SS_OPEN_PZZL) ? RE4_TOUCH_CASE : tab == 2 ? RE4_TOUCH_MAP : RE4_TOUCH_LIST;
}

}  // namespace

extern "C" int re4_touch_scene(void)
{
    GLOBAL_WK* g = pG;
    if (!g) {
        return RE4_TOUCH_PLAY;
    }
    if (re4_movie_playing()) {
        return RE4_TOUCH_SCENE;
    }
    if (g->Rno0 == 6) {
        return RE4_TOUCH_ASK;  // the options START opens
    }
    if (g->Rno0 != 3 || StaFlagChk(g, STA_TITLE)) {
        return RE4_TOUCH_PLAY;  // the title has its own (TouchControls.setTitle), loading none
    }
    if (StaFlagChk(g, STA_SUB_SCRN)) {
        return subScreen(SubScreenWk.open_flag, SubScreenWk.menu_no);
    }
    if (SysFlagChk(g, SYS_TYPEWRITER) || SysFlagChk(g, SYS_CARD_ACCESS) || StaFlagChk(g, STA_CARD_ACCESS)) {
        return RE4_TOUCH_CARD;
    }
    if (re4_key_bar_shows()) {
        return RE4_TOUCH_LIST;
    }
    if (StaFlagChk(g, STA_EVENT)) {
        const int cut = cutscene();
        if (cut == 0 && messageShown()) {
            return RE4_TOUCH_ASK;  // a script's text or question (a cutscene's are its subtitles)
        }
        return cut == 2 ? RE4_TOUCH_SCENE : RE4_TOUCH_SCENE_KEPT;
    }
    if (re4_game_menu_open() == 1) {
        return RE4_TOUCH_ASK;
    }
    // (rooms set the flag for the look of a scene too: the camera is what the player turns, HoldBinocular's 0xC)
    return StaFlagChk(g, STA_BINOCULAR) && CamCtrl.r0 == 0xC ? RE4_TOUCH_BINOCULARS : RE4_TOUCH_PLAY;
}

// (the runtime test) bits: what was answered wrong
extern "C" int re4probe_touch_scene(void)
{
    int bad = 0;
    bad |= subScreen(SS_OPEN_SHOP, 1) != RE4_TOUCH_SHOP ? 1 : 0;
    bad |= subScreen(SS_OPEN_NORMAL, 1) != RE4_TOUCH_CASE || subScreen(SS_OPEN_NORMAL, 2) != RE4_TOUCH_MAP ? 2 : 0;
    bad |= subScreen(SS_OPEN_NORMAL, 0) != RE4_TOUCH_LIST || subScreen(SS_OPEN_NORMAL, 3) != RE4_TOUCH_LIST ? 4 : 0;
    bad |= subScreen(SS_OPEN_MAP, 2) != RE4_TOUCH_MAP || subScreen(SS_OPEN_PZZL, 0) != RE4_TOUCH_CASE ? 8 : 0;
    bad |= subScreen(SS_OPEN_TERM, 1) != RE4_TOUCH_RADIO || subScreen(SS_OPEN_FILE, 1) != RE4_TOUCH_LIST ? 16 : 0;
    // the flags of play, on a state of our own
    GLOBAL_WK* const was = pG;
    static GLOBAL_WK mine;
    pG = &mine;
    mine.Rno0 = 3;
    const u8 camera = CamCtrl.r0;
    CamCtrl.r0 = 0xC;
    StaFlagOn(pG, STA_BINOCULAR);
    const int bino = re4_touch_scene();
    bad |= bino != RE4_TOUCH_BINOCULARS && bino != RE4_TOUCH_ASK ? 32 : 0;  // (no room here: the test for menus says one)
    StaFlagOn(pG, STA_EVENT);
    const int scene = re4_touch_scene();
    bad |= scene != RE4_TOUCH_SCENE_KEPT && scene != RE4_TOUCH_ASK ? 64 : 0;
    const u8 cancel = SceSys.event_cancel_enable;
    SceSys.event_cancel_enable = 1;
    bad |= re4_touch_scene() != RE4_TOUCH_SCENE ? 128 : 0;
    SceSys.event_cancel_enable = cancel;
    StaFlagOff(pG, STA_EVENT);
    StaFlagOff(pG, STA_BINOCULAR);
    CamCtrl.r0 = camera;
    mine.Rno0 = 1;
    bad |= re4_touch_scene() != RE4_TOUCH_PLAY ? 128 : 0;
    pG = was;
    return bad;
}
