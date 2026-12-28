// The auto aim's steering (runtime/lock_on.cpp), apart from the game so that the PC test runs it in a closed loop
// (tests/runtime_tests.cpp). Angles in radians, lengths in the game's units (mm), one step a game frame (30 a second).
//
// Yaw 0 looks along +z, forward is (sin, cos). The laser's line is described in the player's own frame, by numbers that
// do not change when he turns: `side` its distance from his axis, `yawOff` its angle to his facing, `height` where it
// crosses his axis, `pitchOff` its angle to the aim's pitch. They are measured only while the aim rests and kept per
// weapon. The angle to steer to follows from them and the target alone: nothing the turn itself moves (the hand, the
// late pose) comes back into it, so it cannot swing.
#pragma once

#include <math.h>

namespace lockaim {

const float kPi = 3.14159265f;
const float kDeg = kPi / 180.0f;

enum Phase { kOwn = 0, kSnap = 1, kFollow = 2 };

struct Line {  // one weapon's laser in the player's frame
    float side, yawOff, height, pitchOff;
    int seen;
};

struct In {
    float px, py, pz;     // the player's feet
    float yaw, pitch;     // where he aims now
    float chest;          // his chest above his feet (the height until the laser is known)
    bool laser;           // the gun is up and its line below is good
    float lx, ly, lz, dx, dy, dz;
    bool target;
    float tx, ty, tz;     // the target's lock point
    float below, above;   // how far its body reaches under and over that point
    bool head;            // its head is known, at:
    float hx, hy, hz;
    bool moved;           // the player moved the aim in this frame
    bool gun;             // a gun (its aim may be held on a body), not a grenade
};

struct Out {
    float yaw, pitch;
};

inline float wrap(float a)
{
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

inline float limit(float v, float m)
{
    return v > m ? m : v < -m ? -m : v;
}

// what of an error is left outside +-free
inline float outside(float e, float free)
{
    return e > free ? e - free : e < -free ? e + free : 0.0f;
}

const float kBody = 220.0f;         // half a body's width
const float kReach = 3.5f * kDeg;   // beside a body: the aim still holds on to it
const float kDragReach = 1.5f * kDeg;
const float kHead = 130.0f;         // half a head
const float kToHead = 0.4f;         // from this share of the way up from the lock point the head is meant
const int kSnapMost = 14;           // frames
const float kStill = 60.0f;         // a target's sway within this (mm) moves nothing (DevJunior, 28.12.2026: "no se queda
                                    // quieto para ajustarlo correctamente")

// kStill as an angle at a distance, 0.3 to 1.2 degrees
inline float still(float d)
{
    const float a = atan2f(kStill, d < 300.0f ? 300.0f : d);
    return a > 1.2f * kDeg ? 1.2f * kDeg : a < 0.3f * kDeg ? 0.3f * kDeg : a;
}

struct Steer {
    Phase phase;
    int frames;       // of the phase
    int rest;         // frames the aim has rested
    int quiet;        // frames without the player's hand
    float startChest;
    float lastBear;   // the target's bearing the frame before
    bool haveBear;
    bool holds;       // his hand at rest on a body: what he aims at is held
    bool onHead;      // the head, else the height `hold` over the lock point
    float hold;
    float beside_;    // and how far beside its middle (mm at the target, positive left of it)
    bool goes;        // it left the free room: on its way back to the middle of it
    Line kept;        // the laser as it was measured then: its measuring goes on and must not move an aim at rest

    void start(bool locked, float chest)
    {
        phase = locked ? kSnap : kOwn;
        frames = rest = quiet = 0;
        startChest = chest;
        haveBear = holds = onHead = goes = false;
        hold = 0.0f;
    }

    // whether an error is to be made good: once it is more than the free room, until next to nothing is left of it (a room
    // alone would leave the aim at its edge)
    bool go(float ey, float ep, float d)
    {
        const float most = fabsf(ey) > fabsf(ep) ? fabsf(ey) : fabsf(ep);
        goes = goes ? most > 0.2f * kDeg : most > still(d);
        return goes;
    }

    // the player's yaw and pitch that lay the laser on a point
    static void want(const Line& l, const In& in, float chest, float x, float y, float z, float* yaw, float* pitch)
    {
        const float dx = x - in.px, dz = z - in.pz;
        float d = sqrtf(dx * dx + dz * dz);
        d = d < 300.0f ? 300.0f : d;
        const float side = l.seen ? limit(l.side, 0.7f * d) : 0.0f;
        *yaw = wrap(atan2f(dx, dz) - asinf(side / d) - (l.seen ? l.yawOff : 0.0f));
        *pitch = atan2f(y - in.py - (l.seen ? l.height : chest), d) - (l.seen ? l.pitchOff : 0.0f);
    }

    static void learn(Line& l, const In& in)
    {
        const float flat = sqrtf(in.dx * in.dx + in.dz * in.dz);
        if (flat < 1.0f) {
            return;
        }
        const float a = atan2f(in.dx, in.dz), e = atan2f(in.dy, flat);
        const float gx = in.lx - in.px, gz = in.lz - in.pz;
        Line n;
        n.yawOff = wrap(a - in.yaw);
        n.pitchOff = e - in.pitch;
        n.side = gx * cosf(a) - gz * sinf(a);
        n.height = in.ly - in.py - tanf(e) * (gx * sinf(a) + gz * cosf(a));
        if (fabsf(n.yawOff) > 20.0f * kDeg || fabsf(n.pitchOff) > 15.0f * kDeg || fabsf(n.side) > 600.0f ||
            n.height < 600.0f || n.height > 2100.0f) {
            return;  // not an aiming pose
        }
        const float k = l.seen < 20 ? 1.0f / (float) (l.seen + 1) : 0.05f;
        l.side += (n.side - l.side) * k;
        l.yawOff += (n.yawOff - l.yawOff) * k;
        l.height += (n.height - l.height) * k;
        l.pitchOff += (n.pitchOff - l.pitchOff) * k;
        l.seen++;
    }

    // how far the aim lies beside the target's body (0, 0: on it); false: behind him
    bool beside(const Line& l, const In& in, float* yaw, float* pitch) const
    {
        float wy, wp;
        want(l, in, startChest, in.tx, in.ty, in.tz, &wy, &wp);
        const float dx = in.tx - in.px, dz = in.tz - in.pz;
        float d = sqrtf(dx * dx + dz * dz);
        d = d < 300.0f ? 300.0f : d;
        *yaw = outside(wrap(wy - in.yaw), atan2f(kBody, d));
        const float e = wp - in.pitch;  // over 0: the lock point lies above the aim
        const float up = atan2f(in.above, d), down = atan2f(in.below, d);
        *pitch = e > down ? e - down : e < -up ? e + up : 0.0f;
        return fabsf(*yaw) < 0.5f * kPi;
    }

    // the player's own turn while his aim lies on a body or right beside it: slower (the remake's "reticle
    // deceleration")
    float drag(const Line& l, const In& in) const
    {
        float y, p;
        if (!in.target || !in.gun || phase == kSnap || !beside(l, in, &y, &p)) {
            return 1.0f;
        }
        const float away = sqrtf(y * y + p * p);
        return away >= kDragReach ? 1.0f : 0.5f + 0.5f * away / kDragReach;
    }

    // the same for up and down: from the chest to the head the way is free, on the head it slows as well
    float dragUp(const Line& l, const In& in) const
    {
        const float d = drag(l, in);
        if (d < 1.0f && in.head) {
            float wy, wp;
            want(l, in, startChest, in.hx, in.hy, in.hz, &wy, &wp);
            const float dx = in.hx - in.px, dz = in.hz - in.pz;
            if (fabsf(wp - in.pitch) < atan2f(kHead, sqrtf(dx * dx + dz * dz) + 1.0f)) {
                return d;
            }
        }
        return 1.0f - (1.0f - d) * 0.25f;
    }

    // what on the body the player aims at as his hand comes to rest
    void take(const Line& l, const In& in)
    {
        const float dx = in.tx - in.px, dz = in.tz - in.pz;
        const float d = sqrtf(dx * dx + dz * dz);
        const float height = in.py + (l.seen ? l.height : startChest)
            + tanf(in.pitch + (l.seen ? l.pitchOff : 0.0f)) * (d < 300.0f ? 300.0f : d) - in.ty;
        onHead = in.head && height > (in.hy - in.ty) * kToHead;
        hold = height > in.above ? in.above : height < -in.below ? -in.below : height;
        kept = l;
        goes = false;
        // beside its middle he may stay where he is, as long as that hits it
        float wy, wp;
        want(l, in, startChest, in.tx, in.ty, in.tz, &wy, &wp);
        beside_ = limit(tanf(limit(wrap(in.yaw - wy), 45.0f * kDeg)) * (d < 300.0f ? 300.0f : d), onHead ? 50.0f : 120.0f);
        holds = true;
    }

    Out step(Line& l, const In& in)
    {
        Out o = {0.0f, 0.0f};
        quiet = in.moved ? 0 : quiet + 1;
        if (in.laser && rest >= 6 && !in.moved) {
            learn(l, in);
        }
        if (!in.target) {
            phase = kOwn;
            haveBear = holds = false;
        } else {
            float wy, wp;
            want(l, in, startChest, in.tx, in.ty, in.tz, &wy, &wp);
            const float ey = wrap(wy - in.yaw), ep = wp - in.pitch;
            const float bear = atan2f(in.tx - in.px, in.tz - in.pz);
            const float went = haveBear ? wrap(bear - lastBear) : 0.0f;
            lastBear = bear;
            haveBear = true;
            frames++;
            if (phase == kSnap) {
                // onto the target: most of the way in the first frames, never past it
                o.yaw = limit(ey * 0.5f, 18.0f * kDeg);
                o.pitch = limit(ep * 0.5f, 8.0f * kDeg);
                if ((fabsf(ey) < 0.8f * kDeg && fabsf(ep) < 0.8f * kDeg) || frames >= kSnapMost) {
                    phase = kFollow;
                    frames = 0;
                }
            } else if (phase == kFollow) {
                // with it; its breathing within `still` moves nothing
                if (go(ey, ep, sqrtf((in.tx - in.px) * (in.tx - in.px) + (in.tz - in.pz) * (in.tz - in.pz)))) {
                    o.yaw = limit(ey * 0.4f + limit(went, 3.0f * kDeg) * 0.5f, 6.0f * kDeg);
                    o.pitch = limit(ep * 0.3f, 3.0f * kDeg);
                }
            } else if (in.gun) {
                // the player's own aim (DevJunior, 27.12.2026: "no deja modificar comodamente la mira para disparos a la
                // cabeza"): near a body it goes along with it; his hand at rest, it takes what he aims at, the head if
                // he went some way up to it, else that height of the body, and stays on that
                float by, bp;
                const bool near = beside(l, in, &by, &bp) && fabsf(by) < kReach && fabsf(bp) < kReach;
                if (!near || quiet < 3) {
                    holds = false;
                    o.yaw = near ? limit(went * 0.5f, 2.0f * kDeg) : 0.0f;
                } else {
                    if (!holds) {
                        take(l, in);
                    }
                    const float d = sqrtf((in.tx - in.px) * (in.tx - in.px) + (in.tz - in.pz) * (in.tz - in.pz));
                    if (onHead && in.head) {
                        want(kept, in, startChest, in.hx, in.hy, in.hz, &wy, &wp);
                    } else {
                        want(kept, in, startChest, in.tx, in.ty + hold, in.tz, &wy, &wp);
                    }
                    wy += atan2f(beside_, d < 300.0f ? 300.0f : d);
                    if (go(wrap(wy - in.yaw), wp - in.pitch, d)) {
                        o.yaw = limit(wrap(wy - in.yaw) * 0.3f, 3.0f * kDeg);
                        o.pitch = limit((wp - in.pitch) * 0.3f, 2.0f * kDeg);
                    }
                }
            }
        }
        const bool still = fabsf(o.yaw) < 0.15f * kDeg && fabsf(o.pitch) < 0.15f * kDeg && !in.moved;
        rest = still ? rest + 1 : 0;
        return o;
    }
};

}  // namespace lockaim
