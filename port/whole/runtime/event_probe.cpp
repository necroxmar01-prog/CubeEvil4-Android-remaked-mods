// A cutscene probe for the skins (DevJunior, 13.12.2026, report and video: with "Leon Remake Lite (optimized)" the
// face is invisible in the lake's cutscenes r10bs20/r10bs21, only the eyes and the hair show; in play the face is
// there). Compiled with the game's flags into libre4_main.
//
// While an event runs and the player's file is a mod's, a few times per event (frames 30, 120, 210 and 300 of it) it
// logs every model info hung on Leon (the event's body pl0000 and the player's model) as this frame drew it, after the figures' ordering table (trans.cpp Render,
// patch 0240's mark): which part of the player archive it draws (or "event"), its flags, the diagonal of its own
// matrix, its colour, alpha factor and blend mode, whether a shape animation runs, and the box of the positions the
// frame skinned (pPosBuf, model units). A part whose box collapsed to a point, a flag 8 (translucent pass only) or a
// scale 0 shows why it is not seen. The game reads nothing of it; the disc's files log nothing.
#include "types.h"
#include "global.h"
#include "model.h"
#include "player.h"
#include "event.h"

#include <string.h>

extern "C" int re4_player_modded(void);  // runtime/dvd.cpp
extern "C" void re4_log(const char* fmt, ...);
extern "C" int re4_valid_port_ptr(const void* p);
extern "C" int re4_mod_place_holds(const void* p, unsigned long size);  // runtime/mod_place.cpp

namespace {

// (13.12.2026, the first report: "info 0: a bad pointer" for every info) re4_valid_port_ptr knows the game libraries
// only; the model infos, their data and the frame's positions lie in MEM1 or in the mods' place (as core_bridge.cpp)
bool live(const void* p, unsigned long size = 4)
{
    const unsigned long a = (unsigned long) p;
    if ((a & 3) != 0) {
        return false;
    }
    return (a >= 0x80000000ul && a + size <= 0x83000000ul) || re4_mod_place_holds(p, size) ||
           (re4_valid_port_ptr(p) && re4_valid_port_ptr((const char*) p + size - 1));
}

// the player archive's part the info draws, -1 none of them
int archivePart(const void* model)
{
    if (!pG->pPlayer || !model) {
        return -1;
    }
    for (int k = 0; k < 0x88; k++) {
        if (pG->pPlayer->ofs[k] != 0 && PL_ARC_PTR(pG->pPlayer, k) == model) {
            return k;
        }
    }
    return -1;
}

void dump(const char* event, unsigned frame, cModel* m, const char* who)
{
    int no = 0;
    for (cModelInfo* info = m->pModelInfo; info != 0 && no < 48; info = info->pList, no++) {
        if (!live(info, sizeof(cModelInfo))) {
            re4_log("event probe %s @%u %s: info %d: a bad pointer, stop", event, frame, who, no);
            return;
        }
        cModelData* d = info->model_addr;
        const int part = archivePart(d);
        float lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};
        const s16* pos = (const s16*) info->pPosBuf[pG->DblBufIdx & 1];
        unsigned nVtx = live(d, sizeof(cModelData)) ? d->nVtx : 0;
        const bool skinned = nVtx != 0 && pos != 0 && live(pos, nVtx * 6ul) &&
                             !(d->weight_palette_num <= 1 && d->weight_ext_num <= 0xFF && !(info->be_flag & 2) &&
                               d->nParts == 1);
        if (skinned) {
            const float sc = 1.0f / (float) (1 << d->shift);
            for (unsigned v = 0; v < nVtx; v++) {
                for (int a = 0; a < 3; a++) {
                    const float c = pos[v * 3 + a] * sc;
                    if (v == 0 || c < lo[a]) {
                        lo[a] = c;
                    }
                    if (v == 0 || c > hi[a]) {
                        hi[a] = c;
                    }
                }
            }
        }
        char what[16];
        if (part >= 0) {
            snprintf(what, sizeof(what), "pl 0x%02x", part);
        } else {
            snprintf(what, sizeof(what), "event");
        }
        re4_log("event probe %s @%u %s: info %d %s: %u vertices, flags 0x%x, scale %.2f %.2f %.2f, colour "
                "%02x%02x%02x%02x, alpha %.2f, blend %u, shape %s, positions at %p, skinned box %s(%.0f %.0f %.0f .. %.0f "
                "%.0f %.0f)",
                event, frame, who, no, what, nVtx, (unsigned) info->be_flag, info->mat[0][0], info->mat[1][1],
                info->mat[2][2], info->color[0], info->color[1], info->color[2], info->color[3],
                info->invisible_factor, (unsigned) info->blend_mode, info->pShape ? "running" : "none", (const void*) pos,
                skinned ? "" : "not skinned ", lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
    }
    re4_log("event probe %s @%u %s: model alpha %.2f, alpha_omit %u, flags 0x%x, ot %d", event, frame, who,
            m->invisible_factor, (unsigned) m->alpha_omit, (unsigned) m->be_flag, (int) m->ot_type);
}

}  // namespace

// trans.cpp Render (patch 0240), once the figures are drawn: every frame
extern "C" void re4_event_probe(void)
{
    static char last[0x30];
    static unsigned frame;
    if (!pG || !pPL || !StaFlagChk(pG, STA_EVENT) || !re4_player_modded()) {
        return;
    }
    const char* name = EvtMgr.GetNowExeEvtNamePtr();
    if (!name || !name[0]) {
        return;
    }
    if (strncmp(name, last, sizeof(last)) != 0) {
        strncpy(last, name, sizeof(last) - 1);
        frame = 0;
    }
    frame++;
    if (frame == 30 || frame == 120 || frame == 210 || frame == 300) {
        // (13.12.2026, the second report: the player's own model hung still in r10bs20, its boxes the same at frames
        // 30 and 120) a cutscene draws Leon as its own body (event.cpp ExePacket_SetOm: "pl0000", an obj18 with the
        // event's parts on it); the player's model stays behind
        Event* evt = 0;
        void* body = 0;
        u8 type = 0;
        if (EvtMgr.IsAliveEvt(name, &evt, 0) && evt != 0 && live(evt, 4) &&
            evt->GetMod(&body, (char*) "pl0000", &type, 0) == 1 && body != 0 && live(body, sizeof(cModel))) {
            dump(last, frame, (cModel*) body, "event pl0000");
        } else {
            re4_log("event probe %s @%u: no event body pl0000", last, frame);
        }
        dump(last, frame, (cModel*) pPL, "player");
    }
}
