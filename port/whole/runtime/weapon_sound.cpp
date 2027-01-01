// A mod's weapon sounds (wish of DevJunior, 23.12.2026: "te traje estos recursos para usarlos, los sonidos de las
// armas"): mods/<pack>/sound/weapons.dat (found by dvd.cpp modFolder; port/tools/weapon_sounds.py makes it from a PC
// mod's wave banks). The disc's weapon archives stay as they are, so the packs that change a weapon's model go together
// with it, and no sound memory of the console is needed.
//
// Patch 1010 (snd.cpp SndCall) asks re4_weapon_sound_game (runtime/weapon_sound_game.cpp) once the game knows a sound's
// volume (distance, walls, the table's own): a sound the pack has plays here instead of the game's request and gets an
// id of its own (kIds and a counter), which SndStop hands back (a broken-off reload). A weapon change stops the
// reloads; the shots ring out. The rest of the block (casings, clicks, the aim) stays the game's.
//
// The mixer adds up to kVoices of them to the AI's blocks (ai.cpp play, after the DSP; 32 kHz stereo), the oldest gives
// way, at most kSame of one wave (the TMP). A wave is read at its first use and kept. SndCall and the AI blocks run on
// the game's thread (the blocks come with the retraces, vi.cpp), so nothing here is locked. weapons.dat: see the tool.
#include "shop_file.h"
#include "re4_runtime.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

const unsigned kIds = 0xF5000000u;  // the driver counts its ids up from 1
const int kVoices = 14;
const int kSame = 5;
const unsigned kCut = 640;  // frames a stopped sound fades out over (20 ms)
const uint32_t kMaxFrames = 32000 * 12;

struct Key {
    uint8_t bank, no;
    uint16_t wave, gain, flags;  // flags 1: a shot
};
struct Wave {
    uint32_t at, frames, channels;
    int16_t* pcm;
};
struct Voice {
    const int16_t* pcm;  // 0 free
    unsigned frames, channels, pos, id;
    int gain;            // 4096 = 1
    bool shot;
    unsigned cut;        // frames of the fade still to go, 0: not stopped
};

char gPath[1600];
char gRead[1600];
char gParryPath[1600];
Key* gKeys = 0;
unsigned gKeyCount = 0;
Wave* gWaves = 0;
unsigned gWaveCount = 0;
Voice gVoices[kVoices];
unsigned gCount = 0;

uint32_t le32(const unsigned char* p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24);
}

void drop()
{
    memset(gVoices, 0, sizeof(gVoices));
    for (unsigned i = 0; i < gWaveCount; i++) {
        free(gWaves[i].pcm);
    }
    free(gWaves);
    free(gKeys);
    gWaves = 0;
    gKeys = 0;
    gWaveCount = gKeyCount = 0;
}

unsigned gMissed;  // the moment the file could not be read in (re4_mod_try), 0: it was

// the tables of the pack's file, once per path; one that could not be read just then again later
void readTables()
{
    if (strcmp(gPath, gRead) == 0 && (!gMissed || gMissed == re4_mod_try())) {
        return;
    }
    gMissed = 0;
    snprintf(gRead, sizeof(gRead), "%s", gPath);
    drop();
    if (!gPath[0]) {
        return;
    }
    FILE* f = re4_mod_fopen(gPath);
    unsigned char h[12];
    if (!f || fread(h, 1, 12, f) != 12 || memcmp(h, "WSD1", 4) != 0) {
        re4_log("weapon sounds: %s is not a weapons.dat", gPath);
        gMissed = f ? 0 : re4_mod_try();
        if (f) {
            fclose(f);
        }
        return;
    }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    const uint32_t waves = le32(h + 4), keys = le32(h + 8);
    const bool sane = waves > 0 && waves <= 4096 && keys > 0 && keys <= 8192;
    const size_t bytes = sane ? keys * 8 + waves * 12 : 0;
    unsigned char* t = sane ? (unsigned char*) malloc(bytes) : 0;
    fseek(f, 12, SEEK_SET);
    bool ok = t && fread(t, 1, bytes, f) == bytes;
    fclose(f);
    if (ok) {
        gKeys = (Key*) calloc(keys, sizeof(Key));
        gWaves = (Wave*) calloc(waves, sizeof(Wave));
        ok = gKeys && gWaves;
    }
    for (uint32_t i = 0; ok && i < keys; i++) {
        const unsigned char* p = t + i * 8;
        Key k = {p[0], p[1], (uint16_t) (p[2] | p[3] << 8), (uint16_t) (p[4] | p[5] << 8), (uint16_t) (p[6] | p[7] << 8)};
        gKeys[i] = k;
        ok = k.wave < waves;
    }
    for (uint32_t i = 0; ok && i < waves; i++) {
        const unsigned char* p = t + keys * 8 + i * 12;
        Wave w = {le32(p), le32(p + 4), le32(p + 8), 0};
        gWaves[i] = w;
        ok = w.channels >= 1 && w.channels <= 2 && w.frames > 0 && w.frames <= kMaxFrames && w.at <= (uint32_t) size &&
             w.frames * w.channels * 2 <= (uint32_t) size - w.at;
    }
    free(t);
    if (!ok) {
        free(gKeys);
        free(gWaves);
        gKeys = 0;
        gWaves = 0;
        re4_log("weapon sounds: %s is damaged, the game's own sounds stay", gPath);
        return;
    }
    gKeyCount = keys;
    gWaveCount = waves;
    re4_log("weapon sounds: %s: %u sounds, %u waves", gPath, gKeyCount, gWaveCount);
}

const int16_t* wavePcm(Wave& w)
{
    if (!w.pcm) {
        const size_t n = (size_t) w.frames * w.channels;
        FILE* f = re4_mod_fopen(gRead);
        int16_t* d = f ? (int16_t*) malloc(n * 2) : 0;  // little-endian, as every device the port runs on
        if (d && (fseek(f, (long) w.at, SEEK_SET) != 0 || fread(d, 2, n, f) != n)) {
            free(d);
            d = 0;
        }
        if (f) {
            fclose(f);
        }
        if (!d) {
            // (31.12.2026) this one sound the game's own this time; one failure silenced the whole pack until the app's next start
            static int said;
            if (said++ < 5) {
                re4_log("weapon sounds: a wave of %s cannot be read now, the game's own sound plays", gRead);
            }
            return 0;
        }
        w.pcm = d;
    }
    return w.pcm;
}

unsigned start(const int16_t* pcm, unsigned frames, unsigned channels, int gain, bool shot)
{
    Voice* v = 0;
    Voice* oldest = &gVoices[0];
    Voice* oldestSame = 0;
    int same = 0;
    for (int i = 0; i < kVoices; i++) {
        Voice& o = gVoices[i];
        if (!o.pcm) {
            v = v ? v : &o;
            continue;
        }
        if (oldest->pcm && o.id < oldest->id) {
            oldest = &o;
        }
        if (o.pcm == pcm && !o.cut) {
            same++;
            oldestSame = !oldestSame || o.id < oldestSame->id ? &o : oldestSame;
        }
    }
    if (same >= kSame) {
        oldestSame->cut = kCut;
    }
    if (!v) {
        v = oldest;
    }
    gCount = (gCount + 1) & 0xFFFFFF;
    Voice n = {pcm, frames, channels, 0, kIds + gCount, gain, shot, 0};
    *v = n;
    return n.id;
}

}  // namespace

extern "C" {

// dvd.cpp modFolder / applyMods: the active packs' weapons.dat ("" none)
void re4_weapon_sound_path_set(const char* path)
{
    snprintf(gPath, sizeof(gPath), "%s", path ? path : "");
}

// (DevJunior, 31.12.2026: "los sonidos mod volvieron a perderse") The number in the name of the weapon file the game read last
// (em/wepNN, read.cpp ReadWepData by way of re4_wep_data_place). It was asked of the game's oldWepId, which ReadWepData itself
// clears again (ReleaseWepData) with every weapon after the first: from the first weapon change on the pack was silent
static int gBank = -1;
void re4_weapon_sound_file(const char* name)
{
    const char* const n = name ? strstr(name, "wep") : 0;
    gBank = n && n[3] >= '0' && n[3] <= '9' && n[4] >= '0' && n[4] <= '9' ? (n[3] - '0') * 10 + n[4] - '0' : -1;
}

int re4_weapon_sound_bank(void)
{
    return gBank;
}

const char* re4_weapon_sound_path(void)
{
    return gPath;
}

// mod_preload.cpp: the whole pack into memory: 1 there, 0 no pack has one, -1 something could not be read (tried again)
int re4_weapon_sound_preload(void)
{
    readTables();
    for (unsigned i = 0; i < gWaveCount; i++) {
        if (!wavePcm(gWaves[i])) {
            return -1;
        }
    }
    return gMissed ? -1 : gKeyCount > 0;
}

// the pack's sound for number `no` of weapon file `bank` (0 the player's block) at `gain` (4096 = 1): its id, 0 when
// the pack has none (the game's own plays)
unsigned re4_weapon_sound_play(int bank, int no, int gain)
{
    readTables();
    for (unsigned i = 0; i < gKeyCount; i++) {
        const Key& k = gKeys[i];
        if (k.bank == bank && k.no == no) {
            Wave& w = gWaves[k.wave];
            const int16_t* pcm = wavePcm(w);
            return pcm ? start(pcm, w.frames, w.channels, gain * k.gain >> 8, (k.flags & 1) != 0) : 0;
        }
    }
    return 0;
}

// samples of the caller's (32 kHz, kept by it) through the same voices
unsigned re4_weapon_sound_pcm(const short* pcm, unsigned frames, unsigned channels, int gain)
{
    return pcm && frames ? start((const int16_t*) pcm, frames, channels, gain, true) : 0;
}

// dvd.cpp: the packs' sound for the moment of the knife parry (sound/parry.wav; "" none)
void re4_parry_sound_path_set(const char* path)
{
    snprintf(gParryPath, sizeof(gParryPath), "%s", path ? path : "");
}

// the parry's moment begins (re4_parry_cue); volume: the effects' percent. 1 when it plays.
int re4_parry_sound_play(int volume)
{
    static char read[1600];
    static short* pcm = 0;  // one replaced by another pack's stays: a voice may still read it
    static unsigned frames = 0;
    if (!gParryPath[0] || volume <= 0) {
        return 0;
    }
    if (strcmp(read, gParryPath) != 0) {
        snprintf(read, sizeof(read), "%s", gParryPath);
        frames = 0;
        pcm = re4_mod_wav_read(gParryPath, &frames);
    }
    return pcm && frames && start((const int16_t*) pcm, frames, 2, volume * 4096 / 100, true) != 0;
}

// SndStop: 1 when `id` is one of these
int re4_weapon_sound_stop(unsigned id)
{
    if ((id & 0xFF000000u) != kIds) {
        return 0;
    }
    for (int i = 0; i < kVoices; i++) {
        if (gVoices[i].pcm && gVoices[i].id == id && !gVoices[i].cut) {
            gVoices[i].cut = kCut;
        }
    }
    return 1;
}

// SndBlkStop(2), a weapon change: the reload stops, a shot rings out
void re4_weapon_sound_block_stop(void)
{
    for (int i = 0; i < kVoices; i++) {
        if (gVoices[i].pcm && !gVoices[i].shot && !gVoices[i].cut) {
            gVoices[i].cut = kCut;
        }
    }
}

// ai.cpp play: adds the playing sounds to `frames` stereo frames (L, R); lr 0: a lost block, they only go on
void re4_weapon_sound_mix(short* lr, unsigned frames)
{
    for (int i = 0; i < kVoices; i++) {
        Voice& v = gVoices[i];
        for (unsigned f = 0; v.pcm && f < frames; f++) {
            int gain = v.gain;
            if (v.cut) {
                gain = gain * (int) v.cut / (int) kCut;
                if (--v.cut == 0) {
                    v.pcm = 0;
                    break;
                }
            }
            if (lr) {
                const int16_t* s = v.pcm + v.pos * v.channels;
                const int l = lr[f * 2] + ((s[0] * gain) >> 12);
                const int r = lr[f * 2 + 1] + ((s[v.channels - 1] * gain) >> 12);
                lr[f * 2] = (short) (l < -32768 ? -32768 : l > 32767 ? 32767 : l);
                lr[f * 2 + 1] = (short) (r < -32768 ? -32768 : r > 32767 ? 32767 : r);
            }
            if (++v.pos >= v.frames) {
                v.pcm = 0;
            }
        }
    }
}

}  // extern "C"
