#include "types.h"
#include "global.h"

// The merchant's ammo (patch 0975, mods; DevJunior, 06.12.2026): the ammo of the weapons in the case and of those the
// merchant sells on his Buy list, a box as on the floor, into the case's stacks when they hold it. On in the mods'
// build (no switch yet).
extern "C" int re4_merchant_ammo_on(void)
{
    return 1;
}

// Patch 1021 (merchant.cpp makeSellingList; DevJunior, 23.12.2026: "que la armadura se pueda comprar incluso desde el primer encuentro
// del buhonero"): 1 when the bulletproof vest is on his Buy list before its chapter: Leon's own game only, where the game sells it at
// all (`left` Merchant::stockNum: runtime/vest.cpp re4_vest_stock, Professional included since 24.12.2026)
extern "C" int re4_merchant_vest(int id, int left)
{
    return id == 0xFE && left > 0 && pG && pG->pl_type == 0 && !SysFlagChk(pG, SYS_OMAKE_ADA_GAME) && !SysFlagChk(pG, SYS_OMAKE_ETC_GAME);
}
