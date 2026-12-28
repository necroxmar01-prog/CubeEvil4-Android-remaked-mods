// Far enemies (DevJunior, 28.12.2026: "lo de los enemigos lejanos me gusta para una opción para todos para optimizar
// recursos"): the vertices of a far enemy are bent to his bones (src/game/trans.cpp commonScreenMatSub) only in every
// second or third game frame; in between the drawn body keeps its last pose. Everything else runs in every frame: what he
// thinks, his bones, his way over the ground (the vertices are relative to his root), where a bullet hits him. Patch 1059.
// Compiled with the game's flags into libre4_main.
//
// The pose kept is a copy of the frame before's vertices (the other half of the prim buffer, whole until the next frame
// writes it), so only a model drawn in the frame before can keep one. Never in cutscenes, sub screens, through the scope
// or the binoculars; the player and his partner never. "Far" goes by how large he stands in the picture: the distance,
// the view's angle and his size (El Gigante at 20 m is not far).
#include "types.h"
#include "em.h"
#include "global.h"
#include "model.h"
#include "player.h"
#include "re4_core.h"

#include <math.h>
#include <string.h>

extern GLOBAL_WK* pG;
extern cPlayer* pPL;

extern "C" void re4_log(const char* fmt, ...);
extern "C" void re4_add_frame_hook(void (*hook)(unsigned));
extern "C" int re4probe_far_pose(void);

namespace {

const float kFar = 12000.0f, kFarther = 22000.0f;  // mm, for a man in the game's own view of 60 degrees
const float kMan = 1200.0f;                        // his LightInfo.Size as a radius, at most (larger: as much nearer)
const float kTan30 = 0.57735f;

struct Kept {  // the pose of one model part, as skinned or copied last
    const cModelInfo* info;
    const void* data;
    void *pos, *nrm;
    unsigned frame;
};
Kept gKept[256];

volatile int gWanted;  // the app's thread writes
bool gHooked;
unsigned gFrame, gHeld, gMade, gSaidAt;

void nextFrame(unsigned)
{
    gFrame++;
    if (gWanted && gFrame - gSaidAt >= 1800) {
        gSaidAt = gFrame;
        if (gHeld + gMade) {
            re4_log("far enemies: %u of %u enemy poses kept from the frame before (last minute)", gHeld, gHeld + gMade);
        }
        gHeld = gMade = 0;
    }
}

Kept& slot(const cModelInfo* info)
{
    return gKept[((unsigned long) info >> 4 ^ (unsigned long) info >> 12) & 255];
}

bool skinned(const cModel* m, const cModelInfo* info)
{
    const cModelData* d = info->model_addr;
    return !(d->weight_palette_num <= 1 && d->weight_ext_num <= 0xFF && !(info->be_flag & 2) && d->nParts == 1) &&
           !(m->be_flag & 0x4000);
}

// a pose for how many frames
int span(float distance, float size, float fovy)
{
    const float view = fovy > 1.0f && fovy < 170.0f ? tanf(fovy * 0.5f * 3.14159265f / 180.0f) : kTan30;
    const float as = distance * (view / kTan30) / (size > kMan ? size / kMan : 1.0f);
    return as >= kFarther ? 3 : as >= kFar ? 2 : 1;
}

int spanOf(cModel* m)
{
    if (!gWanted || !pG || m->kindid != 0 || (void*) m == (void*) pPL || (void*) m == (void*) pSUB || pG->Rno0 != 3 ||
        StaFlagChk(pG, STA_EVENT) || StaFlagChk(pG, STA_SUB_SCRN) || StaFlagChk(pG, STA_SCOPE_CAMERA) ||
        StaFlagChk(pG, STA_BINOCULAR) || ((cEm*) m)->id == 0) {
        return 1;
    }
    const Vec& eye = pG->Camera.param.Campos;
    const float x = m->pos.x - eye.x, y = m->pos.y - eye.y, z = m->pos.z - eye.z;
    const Vec& s = m->LightInfo.Size;
    return span(sqrtf(x * x + y * y + z * z), sqrtf(s.x * s.x + s.y * s.y + s.z * s.z) * m->scale.x, pG->Camera.param.Fovy);
}

// every part's pose of the frame before is still there
bool there(const cModel* m, const cModelInfo* info, int now)
{
    bool any = false;
    for (; info; info = info->pList) {
        const cModelData* d = info->model_addr;
        if (!d) {
            return false;
        }
        if (!skinned(m, info)) {
            continue;
        }
        const Kept& k = slot(info);
        if (k.info != info || k.data != d || k.frame + 1 != gFrame || !k.pos || !k.nrm || k.pos != info->pPosBuf[now ^ 1] ||
            k.nrm != info->pNrmBuf[now ^ 1]) {
            return false;
        }
        any = true;
    }
    return any;
}

}  // namespace

// The app's menu, or the heat guard (core_mode.cpp): 1 far enemies keep their pose; any thread
extern "C" void re4_core_set_far_poses(int on)
{
    if (gWanted != (on != 0)) {
        re4_log("far enemies: %s", on ? "their pose drawn anew every 2nd or 3rd frame" : "every pose drawn");
    }
    gWanted = on != 0;
}

// commonScreenMatSub, before it makes the model's matrices: 1 this frame's pose is the last one's (re4_far_pose_copy)
extern "C" int re4_far_pose(void* model, void* first)
{
    if (!gHooked) {
        gHooked = true;
        re4_add_frame_hook(nextFrame);
    }
    cModel* m = (cModel*) model;
    const int n = spanOf(m);
    if (n < 2) {
        return 0;
    }
    // (not all of them in the same frame)
    const unsigned turn = gFrame + (unsigned) ((unsigned long) m >> 5);
    if (turn % (unsigned) n == 0 || !there(m, (cModelInfo*) first, (int) pG->DblBufIdx)) {
        gMade++;
        return 0;
    }
    gHeld++;
    return 1;
}

// ... for each part, its buffers of this frame there: the pose copied (`held`), or noted once it is made
extern "C" void re4_far_pose_part(void* part, int held)
{
    if (!gWanted) {
        return;
    }
    cModelInfo* info = (cModelInfo*) part;
    const cModelData* d = info->model_addr;
    const int now = (int) pG->DblBufIdx;
    if (held) {
        memcpy(info->pPosBuf[now], info->pPosBuf[now ^ 1], d->nVtx * 6);
        memcpy(info->pNrmBuf[now], info->pNrmBuf[now ^ 1], d->nNrm * ((d->flags & 0x20000000) ? 3 : 6));
    }
    Kept& k = slot(info);
    k.info = info;
    k.data = d;
    k.pos = info->pPosBuf[now];
    k.nrm = info->pNrmBuf[now];
    k.frame = gFrame;
}

// (the runtime test) bits: what was answered wrong
extern "C" int re4probe_far_pose(void)
{
    int bad = 0;
    bad |= span(8000.0f, 1000.0f, 60.0f) != 1 || span(14000.0f, 1000.0f, 60.0f) != 2 || span(30000.0f, 1000.0f, 60.0f) != 3 ? 1 : 0;
    bad |= span(14000.0f, 1000.0f, 20.0f) != 1 ? 2 : 0;    // zoomed in
    bad |= span(20000.0f, 4000.0f, 60.0f) != 1 ? 4 : 0;    // a giant
    static GLOBAL_WK mine;
    GLOBAL_WK* const was = pG;
    const int wanted = gWanted;
    pG = &mine;
    static cModelData d;
    static u8 room[sizeof(cModel) + sizeof(cModelInfo) + 32];
    cModel* m = (cModel*) (((unsigned long) room + 15) & ~15ul);
    cModelInfo* info = (cModelInfo*) (m + 1);
    static u8 pos[2][24], nrm[2][24];
    d.nVtx = 4;
    d.nNrm = 4;
    d.nParts = 2;
    info->model_addr = &d;
    info->pList = 0;
    for (int i = 0; i < 2; i++) {
        info->pPosBuf[i] = pos[i];
        info->pNrmBuf[i] = nrm[i];
    }
    gWanted = 1;
    memset(pos[0], 7, sizeof(pos[0]));
    memset(nrm[0], 9, sizeof(nrm[0]));
    mine.DblBufIdx = 0;
    re4_far_pose_part(info, 0);
    bad |= there(m, info, 1) ? 8 : 0;                      // the same frame: nothing before it
    gFrame++;
    mine.DblBufIdx = 1;
    bad |= !there(m, info, 1) ? 16 : 0;
    re4_far_pose_part(info, 1);
    bad |= pos[1][0] != 7 || pos[1][23] != 7 || nrm[1][23] != 9 ? 32 : 0;
    gFrame += 2;                                           // a frame he was not drawn in
    mine.DblBufIdx = 0;
    bad |= there(m, info, 0) ? 64 : 0;
    gFrame -= 1;
    static cModelData other;
    other.nParts = 2;
    info->model_addr = &other;                             // another model in his place
    bad |= there(m, info, 0) ? 128 : 0;
    slot(info).info = 0;
    gWanted = wanted;
    pG = was;
    return bad;
}
