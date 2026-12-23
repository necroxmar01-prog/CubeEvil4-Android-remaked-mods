// The Ganados' tuning file of a mods pack, melee/ganado.cfg (next to react.dat): wish of DevJunior, 02.12.2026:
// "continúa con lo de los ganados pero que todo se pueda arreglar y hacer desde la herramienta que tenemos del
// studio". CubeEvil4 Studio writes it (its Combat tab, "Ganados": each hit zone's remake reactions played on the
// Ganado); the game reads it (runtime/react.cpp) and reads it again when it changes.
//
// Header only and without the game's types: the Studio and the game share the names, the parsing and the sequence
// arithmetic, so the preview plays what the game plays.
//
// react.dat (port/tools/re9_finisher_pack.py --react) is a library of the remake's flinches, each with a default zone
// and a name. The file says per zone which of them play and how; a zone without a section plays its defaults:
//   [react body_front]   a zone (kZoneNames)
//   on = 1               0: the game's own reaction there
//   chance = 100         % of the hits that take the remake's (the rest the game's own: variety)
//   speed = 100          % of the library's pace (50..200)
//   mirror = 1           the body zones (body_front, body_back): the game may mirror them (its variety)
//   clips = 0100_body_small_F_verA, 0110_body_medium_F_verA   library clips by name (any zone's); none: the defaults
#ifndef RE4_GANADO_CFG_H
#define RE4_GANADO_CFG_H

#include <stdlib.h>
#include <string.h>

namespace re4ganado {

enum { kZones = 16, kClipsPerZone = 8, kNameLen = 32, kSeqMax = 320, kFirstAttack = 14 };

// The zones in the order of runtime/react.cpp's classes (re9_finisher_pack.py REACTS); 12, 13 the head stagger
// (em10 Dm_Head, patch 0966) from the front and from behind; (03.12.2026, DevJunior: "dale con los ganados por favor
// con su respectiva sección en la app studio") 14, 15 the Ganados' own attacks (patch 0969): the weapon's swing
// (em10 AxeAtk, motion 0x80) and the chainsaw's (C_SawAtk, 0xE9), the remake's strikes in their place
inline const char* zoneName(int z)
{
    static const char* const names[kZones] = {
        "body_front", "arm_right", "arm_left", "arm_right_hard", "arm_left_hard", "leg_right", "leg_right_hard",
        "leg_left", "leg_left_hard", "body_back", "arm_right_back", "arm_left_back", "head_front", "head_back",
        "attack_swing", "attack_chainsaw"};
    return z >= 0 && z < kZones ? names[z] : "";
}

inline int zoneOf(const char* name)
{
    for (int z = 0; z < kZones; z++) {
        if (strcmp(name, zoneName(z)) == 0) {
            return z;
        }
    }
    return -1;
}

struct Zone {
    bool set;        // a section for it (else the defaults)
    bool on;
    float chance;    // share of the hits
    float speed;     // pace against the library's
    bool mirror;
    int clipCount;   // 0: the library's defaults for the zone
    char clips[kClipsPerZone][kNameLen];
};

struct Tuning {
    Zone zones[kZones];
};

inline void defaults(Tuning* t)
{
    memset(t, 0, sizeof(*t));
    for (int z = 0; z < kZones; z++) {
        t->zones[z].on = true;
        t->zones[z].chance = 1.0f;
        t->zones[z].speed = 1.0f;
        t->zones[z].mirror = true;
    }
}

inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

// `out` from the text (`n` bytes); true: any section read
inline bool parse(const char* text, unsigned long n, Tuning* out)
{
    defaults(out);
    Zone* cur = 0;
    bool any = false;
    unsigned long i = 0;
    while (i < n) {
        unsigned long e = i;
        while (e < n && text[e] != '\n') {
            e++;
        }
        char line[400];
        unsigned long len = e - i < sizeof(line) - 1 ? e - i : sizeof(line) - 1;
        memcpy(line, text + i, len);
        line[len] = 0;
        i = e + 1;
        char* hash = strchr(line, '#');
        if (hash) {
            *hash = 0;
        }
        char* s = line;
        while (*s == ' ' || *s == '\t') {
            s++;
        }
        char* end = s + strlen(s);
        while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) {
            *--end = 0;
        }
        if (!*s) {
            continue;
        }
        if (*s == '[') {
            cur = 0;
            char* close = strchr(s, ']');
            if (!close) {
                continue;
            }
            *close = 0;
            char* word = s + 1;
            char* name = strchr(word, ' ');
            if (!name) {
                continue;
            }
            *name++ = 0;
            while (*name == ' ') {
                name++;
            }
            const int z = strcmp(word, "react") == 0 ? zoneOf(name) : -1;
            if (z >= 0) {
                cur = &out->zones[z];
                cur->set = true;
                any = true;
            }
            continue;
        }
        char* eq = strchr(s, '=');
        if (!eq || !cur) {
            continue;
        }
        *eq = 0;
        char* key = s;
        char* ke = eq;
        while (ke > key && (ke[-1] == ' ' || ke[-1] == '\t')) {
            *--ke = 0;
        }
        char* val = eq + 1;
        while (*val == ' ' || *val == '\t') {
            val++;
        }
        if (!strcmp(key, "clips")) {
            cur->clipCount = 0;
            char* p = val;
            while (*p && cur->clipCount < kClipsPerZone) {
                while (*p == ' ' || *p == ',' || *p == '\t') {
                    p++;
                }
                char* q = p;
                while (*q && *q != ',' && *q != ' ' && *q != '\t') {
                    q++;
                }
                const unsigned long l = (unsigned long) (q - p);
                if (l > 0 && l < kNameLen) {
                    memcpy(cur->clips[cur->clipCount], p, l);
                    cur->clips[cur->clipCount][l] = 0;
                    cur->clipCount++;
                }
                p = q;
            }
            continue;
        }
        char* stop = 0;
        const float v = (float) strtod(val, &stop);
        if (stop == val || !(v == v)) {
            continue;
        }
        if (!strcmp(key, "on")) cur->on = v != 0.0f;
        else if (!strcmp(key, "chance")) cur->chance = clampf(v, 0.0f, 100.0f) / 100.0f;
        else if (!strcmp(key, "speed")) cur->speed = clampf(v, 50.0f, 200.0f) / 100.0f;
        else if (!strcmp(key, "mirror")) cur->mirror = v != 0.0f;
    }
    return any;
}

// One key of a motion's sequence as the game holds it (SEQUENCE_DATA: frame in 10.6 fixed point, sound, event bits)
struct Key {
    unsigned short frame;
    unsigned char se, free_;
};

// A sequence for a motion `last` frames long played at `speed` (frames of the motion per game frame) with the
// game's sequence's events (`game`: u16 keys, u16 flags, then the keys; 0 none) at the same shares of it. `out`
// holds 2 + 2 * kSeqMax u16 (u16 keys, u16 flags, the keys); returns the keys (the speed raised if they would not
// fit)
inline int makeSequence(const unsigned short* game, int last, float speed, unsigned short* out)
{
    if (last < 1) {
        last = 1;
    }
    speed = clampf(speed, 0.25f, 4.0f);
    int keys = (int) ((float) last / speed + 0.999f) + 1;
    if (keys > kSeqMax) {
        keys = kSeqMax;
        speed = (float) last / (float) (keys - 1);
    }
    if (keys < 2) {
        keys = 2;
    }
    memset(out, 0, (size_t) (2 + 2 * keys) * sizeof(unsigned short));
    out[0] = (unsigned short) keys;
    Key* k = (Key*) (out + 2);
    for (int i = 0; i < keys; i++) {
        float f = (float) i * speed;
        if (f > (float) last || i == keys - 1) {
            f = (float) last;
        }
        k[i].frame = (unsigned short) (f * 64.0f + 0.5f);
    }
    if (game && game[0] >= 2 && game[0] <= 1024) {
        const int n = game[0];
        const Key* in = (const Key*) (game + 2);
        for (int j = 0; j < n; j++) {
            if (!in[j].se && !in[j].free_) {
                continue;
            }
            int i = (int) ((float) j * (float) (keys - 1) / (float) (n - 1) + 0.5f);
            i = i < 0 ? 0 : i > keys - 1 ? keys - 1 : i;
            if (in[j].se && !k[i].se) {
                k[i].se = in[j].se;
            }
            k[i].free_ |= in[j].free_;
        }
    }
    return keys;
}

// An attack's sequence (zones kFirstAttack..): as makeSequence, but the game's blow (its keys with Free 1, where it
// checks the hit) starts on the clip's own hit frame `hit` and keeps its length in game frames; the keys before it
// spread over the swing up to there, those after it over the rest. A sequence without Free 1 keys: makeSequence.
inline int makeAttackSequence(const unsigned short* game, int last, float speed, int hit, unsigned short* out,
                              int* gameHit = 0, int* clipHit = 0)
{
    if (gameHit) {
        *gameHit = -1;
    }
    const int keys = makeSequence(0, last, speed, out);
    if (!game || game[0] < 2 || game[0] > 1024) {
        return keys;
    }
    const int n = game[0];
    const Key* in = (const Key*) (game + 2);
    int j0 = -1, j1 = -1;
    for (int j = 0; j < n; j++) {
        if (in[j].free_ & 1) {
            j0 = j0 < 0 ? j : j0;
            j1 = j;
        }
    }
    if (j0 < 0) {
        return makeSequence(game, last, speed, out);
    }
    const float pace = (float) last / (float) (keys - 1);  // clip frames a key (makeSequence's speed, maybe raised)
    int h = (int) ((float) hit / pace + 0.5f);
    const int span = j1 - j0;
    h = h < 1 ? 1 : h > keys - 1 - span ? keys - 1 - span : h;
    if (h < 0) {
        return makeSequence(game, last, speed, out);
    }
    if (gameHit) {
        *gameHit = j0;
    }
    if (clipHit) {
        *clipHit = h;
    }
    Key* k = (Key*) (out + 2);
    for (int j = 0; j < n; j++) {
        if (!in[j].se && !in[j].free_) {
            continue;
        }
        int i;
        if (j < j0) {
            i = (int) ((float) j * (float) h / (float) j0 + 0.5f);
        } else if (j <= j1) {
            i = h + (j - j0);
        } else {
            const int rest = keys - 1 - (h + span), after = n - 1 - j1;
            i = h + span + (after > 0 ? (int) ((float) (j - j1) * (float) rest / (float) after + 0.5f) : 0);
        }
        i = i < 0 ? 0 : i > keys - 1 ? keys - 1 : i;
        if (in[j].se && !k[i].se) {
            k[i].se = in[j].se;
        }
        k[i].free_ |= in[j].free_;
    }
    return keys;
}

// A weapon's strike as it is told apart (DevJunior, 23.12.2026: "poco predecibles para hacer parry o esquive ya que el arma la ponen
// atacando como si tuvieran cuchillo todos"): of a clip only `from` (the tool goes up) to `top` (up, before the blow), `hit`, and
// some frames after it
struct Strike {
    const char* clip;
    int from, top, hit;
};
// (the same day, 06:23: "duran mucho con el hacha con la mano arriba haciendo que esquivar sea muy fácil o hacer parry"; until then 15, 9
// and 6, a whole second, always the same) quicker, and how long it stays up is another each time
const int kRaiseKeys = 13;   // game frames in which the tool goes up ...
const int kHoldLeast = 2, kHoldMost = 6;  // ... it stays there, seen by Leon ...
const int kBlowKeys = 5;     // ... the blow after it lands on this one
const int kHitKeys = 5;      // the game's hit check runs over this many
const int kAfterKeys = 24;   // game frames after the hit until he is free again (some forty before)

// The sequence of a strike. The game's (`game`) gives the swing's sound (Free 0x20), put at the blow's start; its other marks belong to
// its own motion. `hold` the frames the tool stays up. Returns the keys; `hitKey` where the hit check begins
inline int makeStrikeSequence(const unsigned short* game, int last, const Strike& s, unsigned short* out, int* hitKey = 0,
                              int hold = kHoldMost)
{
    const int kHoldKeys = hold < 1 ? 1 : hold;
    const int hit = kRaiseKeys + kHoldKeys + kBlowKeys, keys = hit + kAfterKeys + 1;
    const float from = (float) s.from, top = (float) s.top, blow = (float) s.hit;
    const float end = clampf(blow + (float) kAfterKeys * 1.15f, blow + 1.0f, (float) last);
    const float creep = (blow - top) * 0.15f;  // he does not freeze up there
    memset(out, 0, (size_t) (2 + 2 * keys) * sizeof(unsigned short));
    out[0] = (unsigned short) keys;
    Key* k = (Key*) (out + 2);
    for (int i = 0; i < keys; i++) {
        float f;
        if (i <= kRaiseKeys) {
            const float t = (float) i / (float) kRaiseKeys;
            f = from + (top - from) * (t * (2.0f - t));  // quick at first, slower to the top
        } else if (i <= kRaiseKeys + kHoldKeys) {
            f = top + creep * (float) (i - kRaiseKeys) / (float) kHoldKeys;
        } else if (i <= hit) {
            f = top + creep + (blow - top - creep) * (float) (i - kRaiseKeys - kHoldKeys) / (float) kBlowKeys;
        } else {
            f = blow + (end - blow) * (float) (i - hit) / (float) kAfterKeys;
        }
        k[i].frame = (unsigned short) (clampf(f, 0.0f, (float) last) * 64.0f + 0.5f);
    }
    unsigned char sound = 0;
    if (game && game[0] >= 2 && game[0] <= 1024) {
        const Key* in = (const Key*) (game + 2);
        for (int j = 0; j < game[0]; j++) {
            sound |= in[j].free_ & 0x20;
        }
    }
    k[kRaiseKeys + kHoldKeys + 1].free_ |= sound;
    for (int i = 0; i < kHitKeys; i++) {
        k[hit - 1 + i].free_ |= 1;
    }
    if (hitKey) {
        *hitKey = hit - 1;
    }
    return keys;
}

}  // namespace re4ganado

#endif
