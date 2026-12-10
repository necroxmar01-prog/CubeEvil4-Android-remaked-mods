// A long coat that swings (patch 0980; DevJunior, 10.12.2026, Dante's coat in CubeEvil4 Studio: "la gabardina en las
// animaciones lo atraviesa, habrá que agregar un sistema de físicas?" / "si puedes reutilizar el sistema del suéter
// bien"). Compiled with the game's flags into libre4_main.
//
// The game swings the hem of Leon's jacket (pl00, costume 0) with its own cloth (pl_cloth.cpp testJacketSetLeon:
// game/pendulum.cpp PenClothSet / PenClothMove3, the same system as Ashley's sweater and skirt): 24 bones (86..109, 11
// strands round the waist, every Leon skeleton has them) hanging from the spine, kept off the hips and thighs by 6
// spheres. A skin of CubeEvil4 Studio with a coat (cpp/studio_convert.cpp, Options::coatCloth) moves those bones down
// its coat (the strands from the waist to the hem), puts the coat's lower part on them and marks its body (archive 4,
// byte 0x29, cModelData::pad_29: 0 on every disc model, 0xF0 on the hand models a skin folds away) with 0xC0. With the
// player's file such a mod, Leon the player gets this coat in every costume: the same strands, a longer swing, and
// volumes down the legs (cylinders thigh to knee and knee to ankle, the hips and the back), so the coat goes round the
// legs instead of through them. Anything else keeps the game's jacket, holster and hair.
#include "types.h"
#include "global.h"
#include "pendulum.h"
#include "pl_cloth.h"
#include "player.h"

extern "C" int re4_player_modded(void);  // runtime/dvd.cpp
extern "C" void re4_log(const char* fmt, ...);

namespace {
// the jacket's strands (pl_cloth.cpp leonJacketP / Lp / Up / Dp): 86-87-88 and 107-108-109 in front, nine of two
u8 kCoatP[24] = {86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109};
u8 kCoatLp[24] = {0xFF, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 108, 109, 0xFF, 0xFF, 0xFF};
u8 kCoatRp[24] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                  0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
u8 kCoatUp[24] = {0xFF, 86, 87, 0xFF, 89, 0xFF, 91, 0xFF, 93, 0xFF, 95, 0xFF, 97, 0xFF, 99, 0xFF, 101, 0xFF, 103, 0xFF, 105, 0xFF, 107, 108};
u8 kCoatDp[24] = {87, 88, 0xFF, 90, 0xFF, 92, 0xFF, 94, 0xFF, 96, 0xFF, 98, 0xFF, 100, 0xFF, 102, 0xFF, 104, 0xFF, 106, 0xFF, 108, 109, 0xFF};
// the top of each strand turns less (the coat sits at the waist; enough that it hangs when he leans: the strand
// hangs from the back), the links below swing (the jacket: 0.1 / 0.3)
f32 kCoatMax[24] = {0.35f, 0.45f, 0.6f, 0.35f, 0.6f, 0.35f, 0.6f, 0.35f, 0.6f, 0.35f, 0.6f, 0.35f,
                    0.6f, 0.35f, 0.6f, 0.35f, 0.6f, 0.35f, 0.6f, 0.35f, 0.6f, 0.35f, 0.45f, 0.6f};
f32 kCoatWindS[24] = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.5f, 1.5f, 2.0f, 2.0f, 2.5f, 2.5f, 3.0f,
                      3.0f, -2.5f, -2.5f, -2.0f, -2.0f, -1.5f, -1.5f, -1.0f, -1.0f, 0.0f, 0.0f, 0.0f};
f32 kCoatWindR[24] = {0.5f, 1.0f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f, 0.5f,
                      1.0f, 0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f, 1.0f};
// the volumes: the back and the hips (spheres), each leg thigh to knee and knee to ankle (cylinders: Type 1, from P1
// to P2); Leon: 2 spine, 17 hips, 18 / 19 / 20 the right thigh, knee, ankle, 22 / 23 / 24 the left
CLOTH_AT_SET kCoatAt[7] = {
    {0x0000, 0x02, 0x02, 1.0f, 140.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x11, 0x11, 1.0f, 150.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0001, 0x12, 0x13, 1.0f, 105.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0001, 0x16, 0x17, 1.0f, 105.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0001, 0x13, 0x14, 1.0f, 85.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0001, 0x17, 0x18, 1.0f, 85.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x11, 0.5f, 140.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
};
bool gSaid;
}  // namespace

// 1 when the player is Leon in a skin of the Studio with a coat on the jacket's bones (body marked 0xC0): his model
// and the cutscenes' Leon (obj18.cpp; the motions turn the jacket's bones for the game's short jacket, which on the
// coat's long strands would throw it about: the cloth sets them each frame)
extern "C" int re4_coat_cloth(void* pl)
{
    if (!pG || pG->pl_type != 0 || !pG->pPlayer || !re4_player_modded() || !pl) {
        return 0;
    }
    if (!pG->pPlayer->ofs[4]) {
        return 0;
    }
    const u8* body = (const u8*) PL_ARC_PTR(pG->pPlayer, 4);
    return body[0x29] == 0xC0;
}

// pl_cloth.cpp PlClothSetLeon: the coat in place of the jacket (1), or the game's (0)
extern "C" int re4_coat_cloth_set(void* m, void* info)
{
    if (!re4_coat_cloth(m)) {
        return 0;
    }
    CLOTH_INFO* c = (CLOTH_INFO*) info;
    c->Num = 24;
    c->pCloth = kCoatP;
    c->pLeft = kCoatLp;
    c->pRight = kCoatRp;
    c->pUpLeft = 0;
    c->pUpRight = 0;
    c->pParent = kCoatUp;
    c->pChild = kCoatDp;
    c->pGravity = 0;
    c->pRate = 0;
    c->pMax = kCoatMax;
    c->pWindSin = kCoatWindS;
    c->pWindRate = kCoatWindR;
    c->pAtset = kCoatAt;
    c->At_num = 7;
    c->Gravity = 25.0f;
    c->pEm_at = 0;
    c->Rate = 0.5f;
    c->Bundle_num = 4;
    c->WindSin = 0.0f;
    c->Stretchy = 0.1f;
    c->Move_rate = 0.5f;
    c->Flag = 0x100;
    c->pPtbl = 0;
    PenClothSet((cModel*) m, c, 100.0f);
    if (!gSaid) {
        gSaid = true;
        re4_log("coat: the skin's coat swings on the jacket's 24 bones (costume %d), kept off the legs by 7 volumes",
                pG->pl_costume);
    }
    return 1;
}

// pl_cloth.cpp PlClothMoveLeon: the coat moved (1), or the game's jacket (0)
extern "C" int re4_coat_cloth_move(void* m, void* info)
{
    if (!re4_coat_cloth(m) || ((CLOTH_INFO*) info)->pCloth != kCoatP) {
        return 0;
    }
    PenClothMove3((cModel*) m, (CLOTH_INFO*) info);
    return 1;
}
