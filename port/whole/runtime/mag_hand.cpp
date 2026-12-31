// The handguns' magazine in Leon's hand (mods; wish of DevJunior, 26.12.2026: the RE9 reloads of the "Older Leon" mod).
// Compiled with the game's flags into libre4_main (re4_gamehooks_obj).
//
// Patch 1044 (game/objWep.cpp cObjWep::move, after the gun's own motion): while Leon plays a handgun reload of move.dat
// that has a magazine table beside it (port/tools/re9_pistol_reloads.py, rows 0xB3 / 0xB7; locomotion.cpp
// re4_move_reload_mag), the gun's part 2, the magazine, takes its place from the table instead of the game's recording,
// whose way follows the hand of the game's own reload: the old one falls or is taken out, the new one comes in the left
// hand and goes in along the grip. The table holds per frame of the motion a big-endian f32 3 x 4 matrix, the place
// against the seat in the gun's space; all 0: not seen (kept tiny inside the grip). Drawing only: the rounds, the sound
// and the slide stay with the game's recording of the gun.
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "motion.h"
#include "pl_wep.h"
#include "re4_runtime.h"

#include <string.h>

extern "C" const u8* re4_move_reload_mag(const void* mot, unsigned* last);

namespace {

const int kRightHand = 10, kMagazine = 2;
const f32 kTiny = 0.01f;

f32 beF32(const u8* p)
{
    const u32 v = (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
    f32 f;
    memcpy(&f, &v, 4);
    return f;
}

}  // namespace

// The magazine's world matrix from the gun's `gun`, its seat `seat` and the table's 12 numbers at `row`
extern "C" void re4_mag_place(const Mtx gun, const f32* seat, const u8* row, Mtx out)
{
    Mtx m;
    bool seen = false;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++) {
            m[r][c] = beF32(row + (r * 4 + c) * 4);
            seen = seen || m[r][c] != 0.0f;
        }
    }
    if (!seen) {
        PSMTXIdentity(m);
        m[0][0] = m[1][1] = m[2][2] = kTiny;
    }
    m[0][3] += seat[0];
    m[1][3] += seat[1];
    m[2][3] += seat[2];
    PSMTXConcat(gun, m, out);
}

extern "C" void re4_mag_in_hand(void* p)
{
    cObjWep* const gun = (cObjWep*) p;
    if (!gun || !pPL || gun->r_no_0 != cObjWep::S_RELOAD || !gun->pList || gun->nParts <= kMagazine ||
        gun->pList->pParent != pPL->getPartsPtr(kRightHand)) {
        return;
    }
    // only a gun whose part 2 is a magazine in the grip: not the revolver's cylinder (5), the Red9 (3) or the Handcannon (0xF)
    const int no = pG->weapon_no;
    if (no != 1 && no != 2 && no != 4 && no != 6 && no != 0x11) {
        return;
    }
    unsigned last = 0;
    const u8* const tab = re4_move_reload_mag(pPL->Motion.pMot, &last);
    if (!tab) {
        return;
    }
    const f32 at = pPL->Motion.Mot_frame;
    const unsigned f = at <= 0.0f ? 0 : at >= (f32) last ? last : (unsigned) (at + 0.5f);
    cParts* const root = gun->getPartsPtr(0);
    cParts* const mag = gun->getPartsPtr(kMagazine);
    if (!root || !mag) {
        return;
    }
    const f32 seat[3] = {-mag->lt_inv_mat[0][3], -mag->lt_inv_mat[1][3], -mag->lt_inv_mat[2][3]};
    re4_mag_place(root->mat, seat, tab + f * 48, mag->mat);
    mag->world.x = mag->mat[0][3];
    mag->world.y = mag->mat[1][3];
    mag->world.z = mag->mat[2][3];
    static bool told;
    if (!told) {
        told = true;
        re4_log("reload: the magazine goes with Leon's left hand (weapon %d, %u frames)", (int) pG->weapon_no, last);
    }
}
