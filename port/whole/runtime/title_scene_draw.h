// The title menu's night scene as quads (runtime/title_scene.cpp, 26.12.2026): what moves where, without a word about the
// graphics chip, so the PC's preview (port/tools/title_scene_preview.cpp) draws the very same.
//
// Places are pixels of the design (port/tools/title_scene.py): 1440 x 592, the middle 1280 meant to be seen, y down. A
// texture is a mask: a quad's colour is its corners', its alpha theirs times the mask's.
#ifndef RE4_TITLE_SCENE_DRAW_H
#define RE4_TITLE_SCENE_DRAW_H

#include <math.h>

namespace titlescene {

// the pictures of data/title-scene.bin in their order, and one made here (kGlow: a soft round light)
enum { kFar0, kFar1, kMid0, kMid1, kNear0, kNear1, kBig, kHouse, kCloud, kMist, kMoon, kFilePics, kGlow = kFilePics, kPics };
enum { kOver, kAdd };  // over what is there / added to it

struct Rgba {
    float r, g, b, a;
};

struct Corner {
    float x, y, u, v;
    Rgba c;
};

const float kWide = 1440.0f, kHigh = 592.0f, kEdge = 80.0f;
const float kMoonX = kEdge + 1010.0f, kMoonY = 128.0f, kLampX = kEdge + 640.0f, kLampY = 424.0f;
const float kTau = 6.2831853f;

inline float clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }
inline float size(float v) { return v < 0.0f ? -v : v; }
inline float whole(float v) { return v - floorf(v); }

// a number of 0..1 for the n-th mote, always the same
inline float dice(unsigned n)
{
    n = (n ^ (n >> 15)) * 0x2C1B3C6Du;
    n = (n ^ (n >> 12)) * 0x297A2D39u;
    return (float) ((n ^ (n >> 15)) & 0xFFFFFF) / 16777216.0f;
}

// the soft light's texel (x, y) of 128 x 128: solid in the middle, falling off as light in mist does, nothing at the rim
inline unsigned char re4_title_glow(int x, int y)
{
    const float a = ((float) x - 63.5f) / 63.0f, b = ((float) y - 63.5f) / 63.0f, d = sqrtf(a * a + b * b);
    const float v = d >= 1.0f ? 0.0f : (expf(-4.2f * (d > 0.02f ? d - 0.02f : 0.0f)) - expf(-4.2f * 0.98f)) / (1.0f - expf(-4.2f * 0.98f));
    return (unsigned char) (clamp01(v) * 255.0f + 0.5f);
}

// What of the design a screen `aspect` as wide as high shows: its whole height, the middle of its width; a wider screen than
// the design comes nearer, a narrow one looks a little to the right, where the chapel is. `above` and `below`: how much more
// than that height the picture has (rows a letterbox covers), in shares of it.
inline void view(float* left, float* right, float* top, float* bottom, float aspect, float above, float below)
{
    const float most = 1370.0f;  // (what the layers' sway leaves)
    float w = kHigh * aspect, h = kHigh;
    if (w > most) {
        h *= most / w;
        w = most;
    }
    const float mid = kWide * 0.5f + (w < 1200.0f ? (1200.0f - w) * 0.25f : 0.0f), low = kHigh - (kHigh - h) * 0.35f;
    *left = mid - w * 0.5f;
    *right = mid + w * 0.5f;
    *top = low - h - above * h;
    *bottom = low + below * h;
}

// Sink: void quad(int picture, int blend, const Corner c[4]), the corners round the quad
template <class Sink>
struct Scene {
    Sink& to;
    float left, right, top, bottom;  // what the screen shows of the design (more than it: the sky and the ground go on)

    // The scene's look (DevJunior's pictures of 26.12.2026, for the mood alone): nearly one colour, an old photograph's brown,
    // the haze behind the shapes bright; the lights keep a part of their warmth
    void out(int pic, int blend, const Corner c[4])
    {
        Corner d[4];
        for (int i = 0; i < 4; i++) {
            d[i] = c[i];
            Rgba& a = d[i].c;
            const float warm = clamp01((a.r - a.b) * 1.5f), l = (a.r * 0.30f + a.g * 0.59f + a.b * 0.11f) * 1.30f, keep = 0.10f + 0.45f * warm;
            a.r = a.r * keep + l * 1.06f * (1.0f - keep);
            a.g = a.g * keep + l * 0.92f * (1.0f - keep);
            a.b = a.b * keep + l * 0.70f * (1.0f - keep);
        }
        to.quad(pic, blend, d);
    }
    void rect(int pic, int blend, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Rgba a, Rgba b)
    {
        const Corner c[4] = {{x0, y0, u0, v0, a}, {x1, y0, u1, v0, a}, {x1, y1, u1, v1, b}, {x0, y1, u0, v1, b}};
        out(pic, blend, c);
    }
    void flat(int blend, float x0, float y0, float x1, float y1, Rgba a, Rgba b)  // (the middle of the soft light is solid)
    {
        rect(kGlow, blend, x0, y0, x1, y1, 0.5f, 0.5f, 0.5f, 0.5f, a, b);
    }
    // a silhouette over the design's width in one or two pictures, moved by dx
    void layer(int pic, int parts, float y0, float y1, float dx, Rgba c, int blend)
    {
        for (int i = 0; i < parts; i++) {
            const float w = kWide / (float) parts;
            rect(pic + i, blend, w * (float) i + dx, y0, w * (float) (i + 1) + dx, y1, 0.0f, 0.0f, 1.0f, 1.0f, c, c);
        }
    }
    // a soft round light; its mask falls to a hundredth at r
    void light(float x, float y, float r, Rgba c)
    {
        rect(kGlow, kAdd, x - r, y - r, x + r, y + r, 0.0f, 0.0f, 1.0f, 1.0f, c, c);
    }
    // a band of mist round the height y, s its half height, drifting
    void mist(float y, float s, float shift, Rgba c)
    {
        const int n = 10;
        for (int i = 0; i < n; i++) {
            const float a = -2.0f + 4.0f * (float) i / n, b = -2.0f + 4.0f * (float) (i + 1) / n;
            Rgba ca = c, cb = c;
            ca.a *= expf(-a * a);
            cb.a *= expf(-b * b);
            const float v0 = (y + a * s) / kHigh, v1 = (y + b * s) / kHigh;
            const float u0 = left / kWide + shift, u1 = right / kWide + shift;
            rect(kMist, kOver, left, y + a * s, right, y + b * s, u0, v0, u1, v1, ca, cb);
        }
    }
    // a net of quads whose corners' colours `at` gives
    template <class At>
    void net(int pic, int blend, int nx, int ny, float x0, float y0, float x1, float y1, float us, float du, float vs, At at)
    {
        for (int j = 0; j < ny; j++) {
            for (int i = 0; i < nx; i++) {
                Corner c[4];
                for (int k = 0; k < 4; k++) {
                    const int ix = i + (k == 1 || k == 2), iy = j + (k >= 2);
                    c[k].x = x0 + (x1 - x0) * (float) ix / (float) nx;
                    c[k].y = y0 + (y1 - y0) * (float) iy / (float) ny;
                    c[k].u = pic == kGlow ? 0.5f : c[k].x * us + du;
                    c[k].v = pic == kGlow ? 0.5f : c[k].y * vs;
                    c[k].c = at(c[k].x, c[k].y);
                }
                out(pic, blend, c);
            }
        }
    }

    static Rgba skyAt(float y)
    {
        const float t = clamp01(y / kHigh), u = clamp01(t * 1.5f);
        const Rgba c = {0.020f * (1.0f - t) + 0.085f * u, 0.030f * (1.0f - t) + 0.120f * u, 0.040f * (1.0f - t) + 0.135f * u, 1.0f};
        return c;
    }

    // the scene `t` seconds on
    void draw(float t)
    {
        const float sway = sinf(kTau * whole(t / 24.0f));
        const float lamp = 0.82f + 0.10f * sinf(kTau * whole(t * 0.583f) + 1.0f) + 0.06f * sinf(kTau * whole(t * 1.417f)) +
                           0.05f * sinf(kTau * whole(t * 2.417f) + 2.0f);
        const float x0 = left, x1 = right;
        // the sky
        flat(kOver, x0, top, x1, 0.0f, skyAt(0.0f), skyAt(0.0f));
        flat(kOver, x0, 0.0f, x1, kHigh / 1.5f, skyAt(0.0f), skyAt(kHigh / 1.5f));
        flat(kOver, x0, kHigh / 1.5f, x1, kHigh, skyAt(kHigh / 1.5f), skyAt(kHigh));
        flat(kOver, x0, kHigh, x1, bottom, skyAt(kHigh), skyAt(kHigh));
        // the moon's light, the moon
        const Rgba wideGlow = {0.42f, 0.55f, 0.60f, 0.34f}, nearGlow = {0.42f, 0.55f, 0.60f, 0.50f}, moon = {0.80f, 0.88f, 0.87f, 0.94f};
        light(kMoonX, kMoonY, 900.0f, wideGlow);
        light(kMoonX, kMoonY, 250.0f, nearGlow);
        rect(kMoon, kOver, kMoonX - 39.0f, kMoonY - 39.0f, kMoonX + 39.0f, kMoonY + 39.0f, 0.0f, 0.0f, 1.0f, 1.0f, moon, moon);
        // two sheets of cloud, brighter towards the moon
        for (int i = 0; i < 2; i++) {
            const float alpha = i ? 0.50f : 0.70f, drift = i ? -whole(t / 75.0f) : whole(t / 48.0f);
            net(kCloud, kOver, 16, 6, x0, top, x1, 420.0f, i ? 1.0f / 1010.0f : 1.0f / 1440.0f, drift, i ? 1.0f / 430.0f : 1.0f / 592.0f,
                [alpha](float x, float y) {
                    const float d = sqrtf((x - kMoonX) * (x - kMoonX) + (y - kMoonY) * (y - kMoonY));
                    const float l = 0.09f + 0.46f * expf(-d / 260.0f);
                    const Rgba s = skyAt(y);
                    const Rgba c = {s.r * 0.8f + l * 0.50f, s.g * 0.8f + l * 0.64f, s.b * 0.8f + l * 0.69f, alpha * clamp01((420.0f - y) / 160.0f)};
                    return c;
                });
        }
        const Rgba haze = {0.42f, 0.50f, 0.52f, 0.62f};
        rect(kGlow, kAdd, kMoonX - 900.0f, 60.0f, kMoonX + 330.0f, 640.0f, 0.0f, 0.0f, 1.0f, 1.0f, haze, haze);
        // the far wood, mist, the wood behind the houses, the houses
        const Rgba far = {0.075f, 0.108f, 0.122f, 1.0f}, mid = {0.036f, 0.052f, 0.060f, 1.0f}, wall = {0.024f, 0.034f, 0.040f, 1.0f};
        layer(kFar0, 2, 136.0f, 424.0f, sway * 4.0f, far, kOver);
        flat(kOver, x0, 423.0f, x1, bottom, far, far);
        const Rgba mist1 = {0.40f, 0.48f, 0.50f, 0.74f}, mist2 = {0.36f, 0.44f, 0.46f, 0.62f}, mist3 = {0.20f, 0.27f, 0.29f, 0.50f};
        mist(372.0f, 66.0f, whole(t / 40.0f), mist1);
        const float dm = sway * 9.0f;
        layer(kMid0, 2, 96.0f, 480.0f, dm, mid, kOver);
        flat(kOver, x0, 479.0f, x1, bottom, mid, mid);
        const float hx = kEdge + 905.0f + dm;
        rect(kHouse, kOver, hx - 212.0f, 238.0f, hx + 172.0f, 458.0f, 0.0f, 0.0f, 1.0f, 1.0f, wall, wall);
        // the windows: four panes each, and their light
        static const float kWindow[6][4] = {{-7, 344, 14, 30}, {62, 382, 9, 18}, {92, 382, 9, 18}, {122, 382, 9, 18}, {-168, 406, 15, 13}, {-128, 406, 11, 13}};
        for (int i = 0; i < 6; i++) {
            const float* w = kWindow[i];
            const float flick = 0.86f + 0.14f * sinf(kTau * whole(t * (0.21f + 0.05f * (float) i)) + (float) i * 1.7f);
            const Rgba pane = {0.98f * flick, 0.62f * flick, 0.27f * flick, 1.0f}, glow = {1.0f, 0.60f, 0.24f, 0.34f * flick};
            for (int k = 0; k < 4; k++) {
                const float pw = w[2] * 0.5f - 0.5f, ph = w[3] * 0.5f - 0.5f;
                const float px = hx + w[0] + (k & 1 ? pw + 1.0f : 0.0f), py = w[1] + (k & 2 ? ph + 1.0f : 0.0f);
                flat(kOver, px, py, px + pw, py + ph, pane, pane);
            }
            light(hx + w[0] + w[2] * 0.5f, w[1] + w[3] * 0.5f, 74.0f, glow);
        }
        mist(448.0f, 50.0f, -whole(t / 55.0f), mist2);
        // the lantern's light, the near ground with the fence (its upper edges lit), the lantern
        const float dn = sway * 17.0f, lx = kLampX + dn;
        const Rgba lampWide = {1.0f, 0.52f, 0.18f, 0.34f * lamp}, lampNear = {1.0f, 0.52f, 0.18f, 0.62f * lamp};
        light(lx, kLampY, 520.0f, lampWide);
        light(lx, kLampY, 130.0f, lampNear);
        const Rgba nearest = {0.012f, 0.017f, 0.020f, 1.0f};
        for (int i = 0; i < 2; i++) {  // the light on the edges: the same shape a little higher, then the dark one over it
            const float a = kWide * 0.5f * (float) i + dn, u = 1.0f / (kWide * 0.5f);
            for (int k = 0; k < 12; k++) {
                const float ax = a + 60.0f * (float) k, bx = ax + 60.0f;
                const float la = expf(-size(ax - lx) / 110.0f) * 0.75f * lamp, lb = expf(-size(bx - lx) / 110.0f) * 0.75f * lamp;
                if (la < 0.02f && lb < 0.02f) {
                    continue;
                }
                const Rgba ca = {0.9f, 0.45f, 0.15f, la}, cb = {0.9f, 0.45f, 0.15f, lb};
                const Corner c[4] = {{ax, 374.0f, 60.0f * k * u, 0.0f, ca}, {bx, 374.0f, 60.0f * (k + 1) * u, 0.0f, cb},
                                     {bx, 590.0f, 60.0f * (k + 1) * u, 1.0f, cb}, {ax, 590.0f, 60.0f * k * u, 1.0f, ca}};
                out(kNear0 + i, kAdd, c);
            }
        }
        layer(kNear0, 2, 376.0f, 592.0f, dn, nearest, kOver);
        flat(kOver, x0, 591.0f, x1, bottom, nearest, nearest);
        const Rgba flame = {1.0f, 0.76f, 0.40f, 1.0f}, halo = {1.0f, 0.60f, 0.24f, 0.55f * lamp};
        light(lx, kLampY, 34.0f, halo);
        flat(kOver, lx - 5.0f, kLampY - 9.0f, lx + 5.0f, kLampY + 9.0f, flame, flame);
        flat(kOver, lx - 6.5f, kLampY - 12.0f, lx + 6.5f, kLampY - 9.0f, nearest, nearest);
        flat(kOver, lx - 6.5f, kLampY + 9.0f, lx + 6.5f, kLampY + 11.0f, nearest, nearest);
        flat(kOver, lx - 0.6f, kLampY - 20.0f, lx + 0.6f, kLampY - 12.0f, nearest, nearest);
        mist(560.0f, 74.0f, whole(t / 36.0f + 0.4f), mist3);
        // crows past the moon, now and then
        const Rgba crow = {0.010f, 0.014f, 0.016f, 1.0f};
        for (unsigned i = 0; i < 9; i++) {
            const float a = dice(i * 2 + 101) * 2.0f - 1.0f, b = dice(i * 2 + 102) * 2.0f - 1.0f, z = whole(t / 19.0f) * 1.2f + a * 0.05f;
            const float x = kEdge + 1280.0f * (1.10f - 1.25f * z) + b * 70.0f, y = 118.0f + a * 46.0f + 40.0f * sinf(z * 3.0f);
            const float w = 6.0f + 2.0f * b, f = sinf(kTau * whole(t * 2.0f + a)) * w * 0.75f;
            for (int s = -1; s <= 1; s += 2) {
                const float ex = x + w * (float) s;
                const Corner c[4] = {{x, y - 1.3f, 0.5f, 0.5f, crow}, {ex, y - f - 0.5f, 0.5f, 0.5f, crow}, {ex, y - f + 0.5f, 0.5f, 0.5f, crow}, {x, y + 1.3f, 0.5f, 0.5f, crow}};
                out(kGlow, kOver, c);
            }
        }
        // motes in the air, warm near the lantern
        for (unsigned i = 0; i < 64; i++) {
            const float speed = 1.0f + floorf(dice(i * 5 + 1) * 2.0f), z = whole(dice(i * 5 + 2) + t * speed / 17.0f), ph = dice(i * 5 + 3);
            const float x = whole(dice(i * 5 + 4) + 0.03f * sinf(kTau * whole(t * speed / 17.0f + ph))) * kWide, y = kHigh * (1.05f - 1.1f * z);
            const float r = 2.0f + 3.4f * dice(i * 5 + 5);
            const float a = 0.62f * sinf(3.14159f * z) * (0.6f + 0.4f * sinf(kTau * whole(t * speed / 3.4f + ph))), w = expf(-size(x - lx) / 260.0f);
            const Rgba c = {0.30f + 0.70f * w, 0.36f + 0.19f * w, 0.38f - 0.18f * w, clamp01(a)};
            rect(kGlow, kAdd, x - r, y - r, x + r, y + r, 0.25f, 0.25f, 0.75f, 0.75f, c, c);
        }
        // leaves coming down, turning
        for (unsigned i = 0; i < 22; i++) {
            const float near = dice(i * 7 + 501), z = whole(dice(i * 7 + 502) + t * (0.045f + 0.05f * near)), ph = dice(i * 7 + 503);
            const float x = kWide * (dice(i * 7 + 504) * 1.2f - 0.25f * z) + 34.0f * sinf(kTau * whole(t * 0.17f + ph)), y = kHigh * (1.15f * z - 0.08f);
            const float turn = kTau * whole(t * (0.10f + 0.12f * ph) + ph), flap = 0.25f + 0.75f * size(sinf(kTau * whole(t * 0.31f + ph)));
            const float l = 3.0f + 5.5f * near, co = cosf(turn), si = sinf(turn), w = l * 0.42f * flap, lit = 0.05f + 0.20f * (1.0f - near);
            const Rgba c = {lit, lit, lit, 0.9f};
            const Corner q[4] = {{x + co * l, y + si * l, 0.5f, 0.5f, c}, {x - si * w, y + co * w, 0.5f, 0.5f, c},
                                 {x - co * l, y - si * l, 0.5f, 0.5f, c}, {x + si * w, y - co * w, 0.5f, 0.5f, c}};
            out(kGlow, kOver, q);
        }
        // the branches right before us, out of focus; darker towards the picture's edges
        const Rgba dark = {0.004f, 0.006f, 0.007f, 1.0f};
        layer(kBig, 1, 0.0f, kHigh, sway * 30.0f, dark, kOver);
        const float cx = (x0 + x1) * 0.5f, hw = (x1 - x0) * 0.5f;
        net(kGlow, kOver, 16, 8, x0, 0.0f, x1, kHigh, 0.0f, 0.0f, 0.0f, [cx, hw](float x, float y) {
            const float a = (x - cx) / (hw * 1.02f), b = (y - kHigh * 0.5f) / (kHigh * 0.62f), d = a * a + b * b;
            const Rgba c = {0.0f, 0.0f, 0.0f, 0.94f * clamp01(d * d * 0.55f + d * 0.30f)};
            return c;
        });
    }
};

}  // namespace titlescene

#endif
