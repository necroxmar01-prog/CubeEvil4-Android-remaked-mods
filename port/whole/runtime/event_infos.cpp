// The models the port hangs on a cutscene's figure beside the event's own (patches 0906, 0946, 1042: a skin's head, face or whole
// figure), told from the event's (patch 1070). Compiled with the game's flags into libre4_main.
//
// The events name a figure's models by their number in its list: Evt_R10BS20_Func (the lake, the rope) hides 2 and 6, r11bs00 (Leon
// infected) draws its veins over 6, 7 and 8. With the skin's face and head hung between them every number behind was two further on:
// 6 was the skin's head, hidden at the lake (DevJunior, 13.12.2026: only the eyes and the hair show; 01.01.2027: "cabezas invisibles y
// brazos blancos saliendo de la skin"). Now the numbers count the event's own alone; a hung model shows and hides with the one it
// stands for. Leon's own pieces 0xA and 0x10 of a mod's archive are never hidden that way: the disc hides them where his body does
// without, a skin has its neck, harness or sleeves there.
#include "types.h"
#include "global.h"
#include "model.h"
#include "player.h"

extern "C" void re4_log(const char* fmt, ...);
extern "C" int re4_player_modded(void);  // runtime/dvd.cpp

namespace {

struct Hung {
    cModelInfo* info;
    cModelInfo* of;
};
Hung gHung[64];
unsigned gNext;

}  // namespace

// `info` hung by the port for the event's `of`
void re4_info_hang(void* info, void* of)
{
    if (!info) {
        return;
    }
    Hung* h = 0;
    for (Hung& e : gHung) {
        if (!e.info || e.info == info) {
            h = &e;
            break;
        }
    }
    if (!h) {
        h = &gHung[gNext++ % 64];
    }
    h->info = (cModelInfo*) info;
    h->of = (cModelInfo*) of;
}

// model.cpp cModInfoMgr::create: the place is another model's now
void re4_info_fresh(void* info)
{
    for (Hung& e : gHung) {
        if (e.info == info) {
            e.info = e.of = 0;
        } else if (e.of == info) {
            e.of = 0;
        }
    }
}

int re4_info_hung(void* info)
{
    for (const Hung& e : gHung) {
        if (e.info && e.info == info) {
            return 1;
        }
    }
    return 0;
}

// model.cpp ModelInfoSetTrans, after the game's own: 1 show, else hide
void re4_info_trans(void* p, int show)
{
    cModelInfo* info = (cModelInfo*) p;
    for (Hung& e : gHung) {
        if (e.info && e.of == info) {
            e.info->be_flag = show == 1 ? e.info->be_flag | 8 : e.info->be_flag & ~8;
        }
    }
    if (show != 1 && pG && pG->pl_type == 0 && pG->pPlayer && re4_player_modded() &&
        ((void*) info->model_addr == PL_ARC_PTR(pG->pPlayer, 0xA) || (void*) info->model_addr == PL_ARC_PTR(pG->pPlayer, 0x10))) {
        info->be_flag |= 8;
        static int said;
        if (said++ < 8) {
            re4_log("Event: a piece of the skin the cutscene would hide (archive part %s) stays",
                    (void*) info->model_addr == PL_ARC_PTR(pG->pPlayer, 0xA) ? "0xa" : "0x10");
        }
    }
}
