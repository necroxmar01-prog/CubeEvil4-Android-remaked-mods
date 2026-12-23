// The game's side of a mod's weapon sounds (runtime/weapon_sound.cpp): which weapon's sound block is loaded, the
// volume as the sound driver takes it, the sounds of the knife parry's mark. Compiled with the game's flags.
#include "types.h"
#include "global.h"
#include "main.h"

#include "dvd.h"
#include "re4_runtime.h"

#include <string.h>

extern "C" int re4_sound_volume(int music);  // runtime/sound_volume.cpp
extern u8 oldWepId;                          // game/read.cpp: the slot of the weapon file loaded
struct Re4ReadFile {     // game/read.cpp ReadFile
    u16 file;
    u16 dll;
    u32 flag;
};
extern Re4ReadFile wep_data_leon[46];
extern Re4ReadFile wep_data_ada[46];
extern Re4ReadFile wep_data_klauser[46];

namespace {

// the number in the loaded weapon file's name (em/wepNN), -1 none
int loadedBank()
{
    const Re4ReadFile* t;
    switch (pG->pl_type) {
    case 2:
        t = wep_data_ada;
        break;
    case 3:
        return oldWepId == 0xB ? 29 : -1;  // HUNK: his TMP (wep_data_hunk is the file's own)
    case 4:
        t = wep_data_klauser;
        break;
    case 5:
        return oldWepId == 2 ? 43 : oldWepId == 6 ? 44 : oldWepId == 5 ? 47 : -1;  // Wesker
    default:
        t = wep_data_leon;
        break;
    }
    if (oldWepId >= 46 || t[oldWepId].file == 0) {
        return -1;
    }
    const char* n = (const char*) FileTbl[t[oldWepId].file].name;
    if (!n || strncmp(n, "em/wep", 6) != 0 || n[6] < '0' || n[6] > '9' || n[7] < '0' || n[7] > '9') {
        return -1;
    }
    return (n[6] - '0') * 10 + n[7] - '0';
}

// a volume of the game's (0 .. 127) as a factor of 4096: the driver's table (Snd_dls_vol_tbl) is its square
int factor(int vol)
{
    vol = vol < 0 ? 0 : vol > 127 ? 127 : vol;
    return vol * vol * 4096 / (127 * 127) * re4_sound_volume(0) / 100;
}

}  // namespace

extern "C" {

// Patch 1010 (snd.cpp SndCall): the pack's sound for `no` of block 2 (the weapon's) or 1 (the player's) at the game's
// volume: its id, 0 when the game's own is to play
unsigned re4_weapon_sound_game(int blk, int no, int vol)
{
    if (!re4_weapon_sound_path()[0] || !pG || (blk != 1 && blk != 2)) {
        return 0;
    }
    const int bank = blk == 1 ? 0 : loadedBank();
    if (bank < 0) {
        return 0;
    }
    const unsigned id = re4_weapon_sound_play(bank, no, factor(vol));
    static u32 told[3];
    if (id && no < 32 && !(told[blk] & 1u << no)) {
        told[blk] |= 1u << no;
        re4_log("weapon sounds: block %d number 0x%x plays from the pack (weapon file %d, volume %d)", blk, no, bank, vol);
    }
    return id;
}

// Patch 0974 (cockpit.cpp knifeMark): the moment of the knife parry begins
void re4_parry_cue(void)
{
    re4_parry_sound_play(re4_sound_volume(0));
}

// runtime/ashley_gun.cpp: the shot of weapon file `bank`, whichever Leon holds; 1 when the pack has it
int re4_weapon_sound_shot(int bank)
{
    return re4_weapon_sound_path()[0] && re4_weapon_sound_play(bank, 0, factor(100)) != 0;
}

}  // extern "C"
