// Leon's fists' tuning file of a mods pack, melee/fists.cfg (next to fists.dat): wish of DevJunior, 02.12.2026: "para
// ya no usar el cuchillo/hacha, diría que podemos hacerlo una opción, aparte recuerda que todo debe de ser posible en
// el estudio y asegurar 99% de que sea similar en el juego". CubeEvil4 Studio writes it (its Combat tab, "Fists":
// the strikes played on Leon with their hit marked); the game reads it (runtime/fists.cpp) and again when it changes.
//
// Header only and without the game's types: the Studio and the game take the same defaults, the same frames and the
// same reach from here.
//
// fists.dat (port/tools/fists_pack.py) is a library of strikes (Leon's own Resident Evil 6 animations from
// PlayerBase.arc, fitted to Leon), each with its striking part, hit frame, cancel frame and a default place in the combo.
// The file says per place of the combo (a tap of the knife key each; up to kSlots) what plays:
//   [strike 1]          the combo's first blow (also [strike 2] .. [strike 4])
//   clip = re6_AcA_117  a strike of the library by name; "none": the combo ends before it
//   start = 9           the motion's frame the blow starts from (-1 or missing: kLead frames before the hit; the
//                       RE6 clips take up to 1.3 s from their stance to the blow: DevJunior, 03.12.2026, "los
//                       golpes son demasiado lentos")
//   hit = 21            the motion's frame of the blow (-1 or missing: the library's)
//   cancel = 27         the frame from which a tap goes on to the next blow, or aiming / running / the stick end it
//   kind = auto         punch (the knife's hurt), kick (the kick's: he staggers or falls) or auto (hands punch, feet kick)
//   reach = 450         mm: a punch past the fist along the arm, a kick round the foot
//   step = 60           % of the strike's travel forward (the RE6 lunges carry up to 2.5 m)
//   speed = 150         % of its pace (50..250; 150 when not set, 130 before 03.12.2026 evening)
//   [fists]
//   magnet = 1800       mm within which he turns to the nearest foe in front before the blow (0: none)
//   cameras = 0         1: the blows' own RE6 cameras (fincam.dat); off by default since 03.12.2026 (DevJunior: "la
//                       cámara para los puños no está bien, te deja muy vendido")
//   [counter]           the counter kick after a perfect dodge while aiming (DevJunior, 03.12.2026: "se active tiempo
//                       bala y me permita regresar con un ataque patada melee"; runtime/dodge.cpp): the same keys as a
//                       strike's; by default kCounterClip, a kick, reach 900, step 80, speed 130
//   [ground]            the blow on a Ganado lying on the floor (DevJunior, 06.12.2026: "en el re6 viene una animación
//                       para hacer golpes rápidos a los que están en el suelo"; "algunos zombies tirados no les puedo
//                       hacer ataques de remate supongo que por la vida"): the same keys; by default kGroundClip, RE6's
//                       stomp (the foot comes down on frame 38; the kneel after it left out: it ends at its cancel)
#ifndef RE4_FISTS_CFG_H
#define RE4_FISTS_CFG_H

#include <stdlib.h>
#include <string.h>

namespace re4fists {

enum { kSlots = 4, kNameLen = 32, kAuto = 0, kPunch = 1, kKick = 2 };
// the combo's places and the counter kick's (strikes[kCounter])
enum { kCounter = kSlots, kGround = kSlots + 1, kPlaces = kSlots + 2 };
// the counter kick's clip unless the file says (RE6's high side kick, the gun kept in the right hand)
const char* const kCounterClip = "re6_AcA_005";
// the blow on one lying (06.12.2026): RE6's stomp (pl0000AcA 46/47: the right foot up from frame 10, down on the body
// on frame 38 (the foot 92 mm over the floor on 40, 460 on 35), then a kneel down to him with the gun from 45 on)
const char* const kGroundClip = "re6_AcA_047";

struct Strike {
    bool set;              // a section for it
    char clip[kNameLen];   // "" the library's default for the place, "none" no blow
    int hit, cancel;       // motion frames, -1 the library's
    int start;             // motion frame, -1 kLead before the hit
    int kind;
    float reach;           // mm, <0 the default for the kind
    float step, speed;     // shares
};

struct Tuning {
    Strike strikes[kPlaces];
    float magnet;
    int cameras;  // the blows' RE6 cameras (0 off)
};

inline const char* kindName(int k)
{
    return k == kPunch ? "punch" : k == kKick ? "kick" : "auto";
}

inline void defaults(Tuning* t)
{
    memset(t, 0, sizeof(*t));
    for (int i = 0; i < kPlaces; i++) {
        t->strikes[i].hit = t->strikes[i].cancel = t->strikes[i].start = -1;
        t->strikes[i].reach = -1.0f;
        t->strikes[i].step = 0.6f;
        // (03.12.2026: "las animaciones de re6 son algo lentas"; 1.3, then 1.5 until 21:57: "se sobre acelera")
        t->strikes[i].speed = 1.2f;
    }
    Strike& c = t->strikes[kCounter];
    c.kind = kKick;
    c.reach = 900.0f;
    c.step = 0.8f;
    Strike& g = t->strikes[kGround];
    // (16.12.2026, DevJunior: "los golpes de re6 al enemigo en el suelo … no se reproducen correctamente") 047 is no
    // stomp: Leon rises with both arms up (frames 12..32), drops onto his right knee and drives the left fist down on
    // the body (its lowest, 400 mm over the floor and 505 ahead, on frame 48), kneels and gets up (hips back at rest
    // by 104). Until then the right foot struck on frame 37 and the blow ended on 41, both arms in the air: now the
    // library's part (the left hand) on 47, and the blow ends once he is up
    g.kind = kKick;     // the ball round the fist (the knife's hurt: runtime/fists.cpp strike)
    g.reach = 550.0f;
    g.start = 24;       // the arms already up (17.12.2026: 20, "algo lento")
    g.hit = 47;
    g.cancel = 90;      // and the blow ends there, Leon nearly up (runtime/fists.cpp; 100 until 17.12.2026)
    g.step = 0.3f;      // its 0.5 m forward mostly left to the approach
    g.speed = 1.9f;     // (17.12.2026: 1.4, "algo lento": now about 1.1 s a blow)
    t->magnet = 1800.0f;
    t->cameras = 0;
}

inline float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

// A kick (the kick's hurt round the foot) or a punch (the knife's along the arm): parts 20 / 24 the feet
inline bool kicks(const Strike& s, int part)
{
    return s.kind == kKick || (s.kind == kAuto && (part == 20 || part == 24));
}

inline float reachOf(const Strike& s, int part)
{
    return s.reach >= 0.0f ? s.reach : kicks(s, part) ? 700.0f : 450.0f;
}

// Where a blow hurts on its hit frame (the game's strike and the Studio's mark take it from here): a punch the
// segment from the chest (part 2) past the striking part by `reach` along chest -> fist (the knife's test,
// PlWepHitCheck2 0x10), a kick the ball of radius `reach` round the foot (the kick's, PlWepHitCheck3 0x14)
struct Shape {
    bool kick;
    float a[3], b[3];  // a punch: from, to; a kick: a = b = the ball's centre
    float radius;
};

inline Shape shapeOf(const Strike& s, int part, const float chest[3], const float limb[3])
{
    Shape o;
    o.kick = kicks(s, part);
    const float reach = reachOf(s, part);
    for (int k = 0; k < 3; k++) {
        o.a[k] = o.kick ? limb[k] : chest[k];
        o.b[k] = limb[k];
    }
    o.radius = o.kick ? reach : 0.0f;
    if (!o.kick) {
        const float d[3] = {limb[0] - chest[0], limb[1] - chest[1], limb[2] - chest[2]};
        float len = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        len = len > 1.0f ? reach / __builtin_sqrtf(len) : 0.0f;
        for (int k = 0; k < 3; k++) {
            o.b[k] += d[k] * len;
        }
    }
    return o;
}

// The motion's frames of the blow and of the cancel for a strike `last` frames long whose library frames are
// `hit` / `cancel`
inline int hitFrame(const Strike& s, int hit, int last)
{
    const int f = s.hit >= 0 ? s.hit : hit;
    return f < 0 ? 0 : f > last ? last : f;
}

inline int cancelFrame(const Strike& s, int hit, int cancel, int last)
{
    int f = s.cancel >= 0 ? s.cancel : cancel;
    const int h = hitFrame(s, hit, last);
    f = f < h ? h : f;
    return f > last ? last : f;
}

// The frame the blow starts from: the file's, else kLead frames before the hit (the wind-up from RE6's stance left out)
const int kLead = 14;
inline int startFrame(const Strike& s, int hit, int last)
{
    const int h = hitFrame(s, hit, last);
    const int f = s.start >= 0 ? s.start : h - kLead;
    return f < 0 ? 0 : f > h ? h : f;
}

// The blow's end: kSettle frames of its clip after the cancel frame (the RE6 clips take seconds back to their
// stance; the game's stand blends in from here), never past its last
const int kSettle = 14;
inline int endFrame(const Strike& s, int hit, int cancel, int last)
{
    const int f = cancelFrame(s, hit, cancel, last) + kSettle;
    return f > last ? last : f;
}

// `out` from the text (`n` bytes); true: any section read
inline bool parse(const char* text, unsigned long n, Tuning* out)
{
    defaults(out);
    Strike* cur = 0;
    bool fists = false, any = false;
    unsigned long i = 0;
    while (i < n) {
        unsigned long e = i;
        while (e < n && text[e] != '\n') {
            e++;
        }
        char line[200];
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
            fists = false;
            char* close = strchr(s, ']');
            if (!close) {
                continue;
            }
            *close = 0;
            char* word = s + 1;
            if (strcmp(word, "fists") == 0) {
                fists = any = true;
                continue;
            }
            if (strcmp(word, "counter") == 0) {
                cur = &out->strikes[kCounter];
                cur->set = any = true;
                continue;
            }
            if (strcmp(word, "ground") == 0) {
                cur = &out->strikes[kGround];
                cur->set = any = true;
                continue;
            }
            char* name = strchr(word, ' ');
            if (!name) {
                continue;
            }
            *name++ = 0;
            const int k = atoi(name);
            if (strcmp(word, "strike") == 0 && k >= 1 && k <= kSlots) {
                cur = &out->strikes[k - 1];
                cur->set = any = true;
            }
            continue;
        }
        char* eq = strchr(s, '=');
        if (!eq || (!cur && !fists)) {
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
        if (cur && !strcmp(key, "clip")) {
            const size_t l = strlen(val);
            if (l < kNameLen) {
                memcpy(cur->clip, val, l + 1);
            }
            continue;
        }
        if (cur && !strcmp(key, "kind")) {
            cur->kind = !strcmp(val, "punch") ? kPunch : !strcmp(val, "kick") ? kKick : kAuto;
            continue;
        }
        char* stop = 0;
        const float v = (float) strtod(val, &stop);
        if (stop == val || !(v == v)) {
            continue;
        }
        if (fists) {
            if (!strcmp(key, "magnet")) out->magnet = clampf(v, 0.0f, 5000.0f);
            else if (!strcmp(key, "cameras")) out->cameras = v >= 0.5f ? 1 : 0;
            continue;
        }
        if (!strcmp(key, "hit")) cur->hit = v < 0.0f ? -1 : (int) v;
        else if (!strcmp(key, "start")) cur->start = v < 0.0f ? -1 : (int) v;
        else if (!strcmp(key, "cancel")) cur->cancel = v < 0.0f ? -1 : (int) v;
        else if (!strcmp(key, "reach")) cur->reach = v < 0.0f ? -1.0f : clampf(v, 0.0f, 3000.0f);
        else if (!strcmp(key, "step")) cur->step = clampf(v, 0.0f, 150.0f) / 100.0f;
        else if (!strcmp(key, "speed")) cur->speed = clampf(v, 50.0f, 250.0f) / 100.0f;
    }
    return any;
}

}  // namespace re4fists

#endif
