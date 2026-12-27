// The title menu's forest at night as quads (runtime/title_scene.cpp, 26.12.2026): what moves where, without a word about the
// graphics chip, so the PC's preview (port/tools/title_scene_preview.cpp) draws the very same.
//
// Places are pixels of the design: 1440 x 592, y down; the pictures (port/tools/title_forest.cpp, title_scene.py) cover it.
#ifndef RE4_TITLE_SCENE_DRAW_H
#define RE4_TITLE_SCENE_DRAW_H

#include <math.h>

namespace titlescene {

// the pictures of data/title-scene.bin in their order, and one made here (kGlow: a soft round light, solid in its middle)
enum {
    kFar0, kFar1, kFarSoft, kMid0, kMid1, kMidShape0, kMidShape1, kNear0, kNear1, kNearShape0, kNearShape1, kShaft0, kShaft1, kMist, kLogo, kLogoShape,
    kFilePics, kGlow = kFilePics, kPics
};
// What a quad is drawn with: a mask (its colour the corners', its alpha theirs times the mask's), the far wood (its detail times
// twice its soft light, times the corners' colour) or a nearer layer (its colour times the corners', its own shape)
enum { kMask, kFarWood, kLayer };
struct Stuff {
    unsigned char kind, pic, second;
    float part;  // the far wood's soft light lies over both halves: this half begins at `part` of it
};
enum { kSFar0, kSFar1, kSMid0, kSMid1, kSNear0, kSNear1, kSShaft0, kSShaft1, kSMist, kSGlow, kSLogo, kStuffs };
static const Stuff kStuff[kStuffs] = {
    {kFarWood, kFar0, kFarSoft, 0.0f}, {kFarWood, kFar1, kFarSoft, 0.5f}, {kLayer, kMid0, kMidShape0, 0}, {kLayer, kMid1, kMidShape1, 0},
    {kLayer, kNear0, kNearShape0, 0}, {kLayer, kNear1, kNearShape1, 0}, {kMask, kShaft0, 0, 0}, {kMask, kShaft1, 0, 0}, {kMask, kMist, 0, 0}, {kMask, kGlow, 0, 0}, {kLayer, kLogo, kLogoShape, 0}};
enum { kOver, kAdd };  // over what is there / added to it

struct Rgba {
    float r, g, b, a;
};

struct Corner {
    float x, y, u, v;
    Rgba c;
};

const float kWide = 1440.0f, kHigh = 592.0f;
const float kTau = 6.2831853f;

// The way ahead (DevJunior: "va avanzando hacia delante ligeramente"): the camera walks down the path, kStride metres in the
// time of one walk; everything grows from the point it walks to (kAheadX, kAheadY) as much as its distance says. After kWalk
// seconds the walk melts into the next one, from the start, for kMelt seconds: it never ends and never jumps.
// (26.12.2026 22:56, "Se debe de aumentar la velocidad de avance": 1.05 m in 45 s until then, now 1.65 m in 24 s, three times
// as fast; a longer way would bring the nearest leaves too close)
const float kWalk = 19.0f, kMelt = 5.0f, kStride = 1.65f;
const float kAheadX = 803.0f, kAheadY = 374.0f;
const float kFarAway = 26.0f, kMidAway = 7.4f, kNearAway = 3.6f;  // metres: the far wood, the nearer trees, what is before us

inline float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
inline float size(float v) { return v < 0.0f ? -v : v; }
inline float whole(float v) { return v - floorf(v); }
inline float wave(float turns) { return sinf(kTau * whole(turns)); }

// a number of 0..1 for the n-th mote, always the same
inline float dice(unsigned n)
{
    n = (n ^ (n >> 15)) * 0x2C1B3C6Du;
    n = (n ^ (n >> 12)) * 0x297A2D39u;
    return (float) ((n ^ (n >> 15)) & 0xFFFFFF) / 16777216.0f;
}

// the soft light's texel (x, y) of 64 x 64: solid in the middle, nothing at the rim
inline unsigned char re4_title_glow(int x, int y)
{
    const float a = ((float) x - 31.5f) / 31.0f, b = ((float) y - 31.5f) / 31.0f, d = sqrtf(a * a + b * b);
    const float v = d >= 1.0f ? 0.0f : d < 0.05f ? 1.0f : (expf(-4.2f * (d - 0.05f)) - expf(-4.2f * 0.95f)) / (1.0f - expf(-4.2f * 0.95f));
    return (unsigned char) (clamp01(v) * 255.0f + 0.5f);
}

// What of the design a screen `aspect` as wide as high shows: its whole height, the middle of its width; a wider screen than
// the design comes nearer, a narrow one looks a little to the right, down the path. `above` and `below`: how much more than that
// height the picture has (rows a letterbox covers), in shares of it.
inline void view(float* left, float* right, float* top, float* bottom, float aspect, float above, float below)
{
    const float most = 1390.0f;  // (what the layers' sway leaves)
    float w = kHigh * aspect, h = kHigh;
    if (w > most) {
        h *= most / w;
        w = most;
    }
    const float mid = kWide * 0.5f + (w < 1200.0f ? (1200.0f - w) * 0.16f : 0.0f), low = kHigh - (kHigh - h) * 0.5f;
    *left = mid - w * 0.5f;
    *right = mid + w * 0.5f;
    *top = low - h - above * h;
    *bottom = low + below * h;
}

// Sink: void quad(int stuff, int blend, const Corner c[4]), the corners round the quad
template <class Sink>
struct Scene {
    Sink& to;
    float left, right, top, bottom;  // what the screen shows of the design
    float gone, share;               // metres walked; how far this walk has melted in (1: all)
    bool lettered;                   // with our lettering (false: the disc's own stands there)

    void rect(int stuff, int blend, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Rgba a, Rgba b)
    {
        const Corner c[4] = {{x0, y0, u0, v0, a}, {x1, y0, u1, v0, a}, {x1, y1, u1, v1, b}, {x0, y1, u0, v1, b}};
        to.quad(stuff, blend, c);
    }
    void flat(int blend, float x0, float y0, float x1, float y1, Rgba a, Rgba b)  // (the middle of the soft light is solid)
    {
        rect(kSGlow, blend, x0, y0, x1, y1, 0.5f, 0.5f, 0.5f, 0.5f, a, b);
    }

    // The wind at a place of the picture: slow swells that go through the wood from the left, quicker trembling on them
    static float wind(float x, float y, float t)
    {
        const float swell = 0.55f + 0.45f * wave(t / 11.0f - x / 1900.0f);
        return swell * (0.70f * wave(t / 4.1f - x / 620.0f + y / 900.0f) + 0.30f * wave(t / 1.7f - x / 210.0f + y / 340.0f));
    }

    // how much larger what is `away` metres off (on the ground: nearer, the lower it lies) looks after the way gone
    float grown(float y, float away) const
    {
        const float low = y - kAheadY, floor = low > 1.0f ? 1295.0f / low : 1e6f;  // (the eye 1.45 m high, 893 px a metre at a metre)
        const float z = floor < away ? floor : away;
        return z / (z - gone);
    }

    // A layer over the whole design in its two halves, as a net: the leaves above and the bushes and the grass below give way to
    // the wind, the trunks between them hardly. `away`: its distance, `dx`: where it stands, `most`: how far leaves go, `c`: its brightness
    void wood(int stuff, float away, float dx, float most, float t, Rgba c)
    {
        const int nx = most > 0.0f ? 18 : 1, ny = most > 0.0f ? 12 : 24;
        for (int half = 0; half < 2; half++) {
            for (int j = 0; j < ny; j++) {
                for (int i = 0; i < nx; i++) {
                    Corner q[4];
                    for (int k = 0; k < 4; k++) {
                        const float u = (float) (i + (k == 1 || k == 2)) / (float) nx, v = (float) (j + (k >= 2)) / (float) ny;
                        const float x = kWide * 0.5f * ((float) half + u), y = -2.0f + 596.0f * v;
                        const float crown = clamp01((0.46f - v) / 0.40f), low = clamp01((v - 0.52f) / 0.22f) * clamp01((1.10f - v) / 0.30f);
                        const float give = 0.12f + 0.80f * crown + 1.05f * low;
                        const float g = most > 0.0f ? away / (away - gone) : grown(y, away);
                        q[k].x = kAheadX + (x - kAheadX) * g + dx + (most > 0.0f ? most * give * wind(x, y, t) : 0.0f);
                        q[k].y = kAheadY + (y - kAheadY) * g + (most > 0.0f ? most * 0.28f * give * wind(x + 330.0f, y, t * 0.83f) : 0.0f);
                        q[k].u = u;
                        q[k].v = v;
                        q[k].c = c;
                        q[k].c.a = c.a * share;
                    }
                    to.quad(stuff + half, kOver, q);
                }
            }
        }
    }

    // The moonlight in the mist: two patterns that take turns, each brighter and dimmer as leaves pass above
    void shafts(float strength, float dx, float t)
    {
        for (int p = 0; p < 2; p++) {
            const float turn = 0.5f + 0.5f * wave(t / 21.0f + 0.5f * (float) p), slide = 9.0f * wave(t / 27.0f + 0.3f * (float) p);
            for (int i = 0; i < 16; i++) {
                Corner q[4];
                for (int k = 0; k < 4; k++) {
                    const float u = (float) (i + (k == 1 || k == 2)) / 16.0f, v = k >= 2 ? 1.0f : 0.0f;
                    const float at = u * 9.0f - v * 2.6f;  // (along the way they fall)
                    const float leaves = 0.72f + 0.28f * wave(t / 6.3f + at * 0.61f) * wave(t / 9.7f - at * 0.37f);
                    q[k].x = u * kWide + dx + slide;
                    q[k].y = -2.0f + 596.0f * v;
                    q[k].u = u;
                    q[k].v = v;
                    const Rgba c = {0.150f, 0.400f, 0.660f, strength * share * leaves * (0.38f + 0.62f * turn)};
                    q[k].c = c;
                }
                to.quad(kSShaft0 + p, kAdd, q);
            }
        }
    }

    // a band of mist round the height y, s its half height, drifting; thickest where the path goes away
    void mist(float y, float s, float shift, float wide, Rgba c)
    {
        const int ny = 6, nx = 8;
        for (int j = 0; j < ny; j++) {
            for (int i = 0; i < nx; i++) {
                Corner q[4];
                for (int k = 0; k < 4; k++) {
                    const float b = -2.0f + 4.0f * (float) (j + (k >= 2)) / ny, x = left + (right - left) * (float) (i + (k == 1 || k == 2)) / nx;
                    const float off = (x - 850.0f) / wide;
                    q[k].x = x;
                    q[k].y = y + b * s;
                    q[k].u = x / 1300.0f + shift;
                    q[k].v = (y + b * s) / 520.0f;
                    q[k].c = c;
                    q[k].c.a = c.a * share * expf(-b * b) * expf(-off * off);
                }
                to.quad(kSMist, kOver, q);
            }
        }
    }

    // one walk down the path, `age` seconds after its start
    void walk(float t, float age, float melted)
    {
        const float sway = wave(t / 37.0f);
        const Rgba one = {1.0f, 1.0f, 1.0f, 1.0f}, half = {0.5f, 0.5f, 0.5f, 1.0f};
        const Rgba haze = {0.115f, 0.265f, 0.420f, 0.34f}, low = {0.085f, 0.200f, 0.330f, 0.30f};
        gone = kStride * age / (kWalk + kMelt);
        share = melted;
        wood(kSFar0, kFarAway, sway * 2.0f, 0.0f, t, one);
        mist(372.0f, 70.0f, whole(t / 95.0f), 420.0f, haze);
        shafts(0.98f, sway * 2.0f, t);
        wood(kSMid0, kMidAway, sway * 6.0f, 2.3f, t, half);
        mist(452.0f, 52.0f, -whole(t / 120.0f), 560.0f, low);
        shafts(0.36f, sway * 6.0f, t + 40.0f);
        wood(kSNear0, kNearAway, sway * 13.0f, 4.2f, t + 3.0f, half);
    }

    // The lettering in the upper part, a glint of the moon going over it now and then
    void lettering(float t)
    {
        const float wide = (right - left) * 0.60f, w = wide < 770.0f ? wide : 770.0f, h = w * 0.25f, x0 = (left + right) * 0.5f - w * 0.5f, y0 = 196.0f - h * 0.5f;
        const Rgba one = {1.0f, 1.0f, 1.0f, 1.0f};
        rect(kSLogo, kOver, x0, y0, x0 + w, y0 + h, 0.0f, 0.0f, 1.0f, 1.0f, one, one);
        const float at = whole(t / 11.0f) * 3.2f - 0.4f;  // (over it in a third of the time)
        if (at > 1.4f) {
            return;
        }
        for (int i = 0; i < 24; i++) {
            Corner q[4];
            for (int k = 0; k < 4; k++) {
                const float u = (float) (i + (k == 1 || k == 2)) / 24.0f, v = k >= 2 ? 1.0f : 0.0f, off = (u + 0.10f * v - at) / 0.085f;
                const Rgba c = {0.75f, 0.88f, 1.0f, 0.55f * expf(-off * off)};
                q[k].x = x0 + w * u;
                q[k].y = y0 + h * v;
                q[k].u = u;
                q[k].v = v;
                q[k].c = c;
            }
            to.quad(kSLogo, kAdd, q);
        }
    }

    // the scene `t` seconds on
    void draw(float t)
    {
        const Rgba black = {0.0f, 0.0f, 0.0f, 1.0f}, front = {0.060f, 0.145f, 0.245f, 0.20f};
        flat(kOver, left, top, right, bottom, black, black);
        const float age = whole(t / kWalk) * kWalk;
        if (age < kMelt) {  // the walk before still shows
            const float m = age / kMelt;
            walk(t, age + kWalk, 1.0f);
            walk(t, age, m * m * (3.0f - 2.0f * m));
        } else {
            walk(t, age, 1.0f);
        }
        gone = 0.0f;
        share = 1.0f;
        // motes, brighter where the light falls
        for (unsigned i = 0; i < 54; i++) {
            const float speed = 0.6f + 0.9f * dice(i * 5 + 1), z = whole(dice(i * 5 + 2) + t * speed / 34.0f), ph = dice(i * 5 + 3);
            const float x = 340.0f + 960.0f * whole(dice(i * 5 + 4) + 0.02f * wave(t * speed / 13.0f + ph)), y = kHigh * (0.95f - 0.85f * z);
            const float r = 1.5f + 2.3f * dice(i * 5 + 5), off = (x - 830.0f) / 330.0f;
            const float a = 0.75f * sinf(3.14159f * z) * (0.55f + 0.45f * wave(t * speed / 4.3f + ph)) * (0.25f + 0.75f * expf(-off * off));
            const Rgba c = {0.40f, 0.62f, 0.78f, clamp01(a)};
            rect(kSGlow, kAdd, x - r, y - r, x + r, y + r, 0.2f, 0.2f, 0.8f, 0.8f, c, c);
        }
        // leaves coming down, turning
        for (unsigned i = 0; i < 16; i++) {
            const float near = dice(i * 7 + 501), z = whole(dice(i * 7 + 502) + t * (0.034f + 0.034f * near)), ph = dice(i * 7 + 503);
            const float x = kWide * (dice(i * 7 + 504) * 1.2f - 0.18f * z) + 30.0f * wave(t * 0.14f + ph), y = kHigh * (1.15f * z - 0.08f);
            const float turn = kTau * whole(t * (0.09f + 0.10f * ph) + ph), flap = 0.25f + 0.75f * size(wave(t * 0.27f + ph));
            const float l = 2.6f + 4.2f * near, co = cosf(turn), si = sinf(turn), w = l * 0.42f * flap, off = (x - 850.0f) / 360.0f;
            const float lit = 0.35f + 0.65f * expf(-off * off);
            const Rgba c = {0.075f * lit, 0.155f * lit, 0.175f * lit, 0.92f};
            const Corner q[4] = {{x + co * l, y + si * l, 0.5f, 0.5f, c}, {x - si * w, y + co * w, 0.5f, 0.5f, c},
                                 {x - co * l, y - si * l, 0.5f, 0.5f, c}, {x + si * w, y - co * w, 0.5f, 0.5f, c}};
            to.quad(kSGlow, kOver, q);
        }
        mist(560.0f, 60.0f, whole(t / 80.0f + 0.4f), 700.0f, front);
        // darker towards the picture's edges
        const float cx = (left + right) * 0.5f + (right - left) * 0.03f, hw = (right - left) * 0.5f;
        for (int j = 0; j < 10; j++) {
            for (int i = 0; i < 18; i++) {
                Corner q[4];
                for (int k = 0; k < 4; k++) {
                    q[k].x = left + (right - left) * (float) (i + (k == 1 || k == 2)) / 18.0f;
                    q[k].y = kHigh * (float) (j + (k >= 2)) / 10.0f;
                    q[k].u = q[k].v = 0.5f;
                    const float a = (q[k].x - cx) / (hw * 1.03f), b = (q[k].y - kHigh * 0.5f) / (kHigh * 0.61f), d = a * a + b * b;
                    const Rgba c = {0.0f, 0.0f, 0.0f, 0.95f * clamp01(d * (0.22f + 0.52f * d))};
                    q[k].c = c;
                }
                to.quad(kSGlow, kOver, q);
            }
        }
        if (lettered) lettering(t);
        if (top < 0.0f) flat(kOver, left, top, right, 0.0f, black, black);
        if (bottom > kHigh) flat(kOver, left, kHigh, right, bottom, black, black);
    }
};

}  // namespace titlescene

#endif
