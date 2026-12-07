// The merchant's ammo (patch 0975, mods; DevJunior, 06.12.2026): the ammo of the weapons in the case and of those the
// merchant sells on his Buy list, a box as on the floor, into the case's stacks when they hold it. On in the mods'
// build (no switch yet).
extern "C" int re4_merchant_ammo_on(void)
{
    return 1;
}
