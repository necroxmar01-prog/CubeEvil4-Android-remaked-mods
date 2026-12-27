// Draws the forest of the title menu (runtime/title_scene.cpp, 26.12.2026): a wood at night of this project's own, made up here
// from nothing but numbers (no picture or model of any game). Trunks, branches, leaves, ferns and grass stand in a real space
// before a camera; moonlight falls through gaps in the roof of leaves, in the mist and on whatever it meets.
//
//   g++ -O3 -march=native -ffast-math -o title_forest title_forest.cpp && ./title_forest OUTDIR
//
// writes, float32:
//   far.bin             1024 x 424 RGB: the wood from 22 m on, as it looks from the path
//   shaft0.bin, shaft1.bin   512 x 212, one value: the moonlight in the mist
//   stems.bin           1024 x 1024 RGBA: four trunks side by side, each 1 m of the wood wide and 4 m high
//   leaves.bin          1024 x 1024 RGBA: two crowns (4.6 m), under them two bushes, a fern and grass (2 m wide, 1 m high)
//   ground.bin          1024 x 1024 RGB: the path and its sides, 8 m wide (across), 12 m long, its end goes on in its start
// The game walks through them (runtime/title_scene_draw.h). port/tools/title_scene.py packs them.
#include <algorithm>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>

struct V {
    float x, y, z;
};
static V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static V unit(V a) { return a * (1.0f / std::max(1e-6f, sqrtf(dot(a, a)))); }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float ease(float a, float b, float v) { v = clampf((v - a) / (b - a), 0, 1); return v * v * (3 - 2 * v); }
static float mix(float a, float b, float t) { return a + (b - a) * t; }

static uint32_t hash(uint32_t n)
{
    n = (n ^ (n >> 15)) * 0x2C1B3C6Du;
    n = (n ^ (n >> 12)) * 0x297A2D39u;
    return n ^ (n >> 15);
}
struct Dice {
    uint32_t s;
    float u() { s = s * 1664525u + 1013904223u; return (hash(s) >> 8) / 16777216.0f; }
    float r(float a, float b) { return a + (b - a) * u(); }
    float n() { return (u() + u() + u() + u() - 2.0f) * 1.7f; }
};
static float lattice(int x, int y, int z) { return (hash(x * 73856093u ^ y * 19349663u ^ z * 83492791u) & 0xFFFF) / 65535.0f; }
static float noise(float x, float y, float z = 0)
{
    const int i = (int) floorf(x), j = (int) floorf(y), k = (int) floorf(z);
    float a = x - i, b = y - j, c = z - k;
    a = a * a * (3 - 2 * a), b = b * b * (3 - 2 * b), c = c * c * (3 - 2 * c);
    auto f = [&](int q) {
        return mix(mix(lattice(i, j, q), lattice(i + 1, j, q), a), mix(lattice(i, j + 1, q), lattice(i + 1, j + 1, q), a), b);
    };
    return mix(f(k), f(k + 1), c);
}
static float fbm(float x, float y, float z = 0, int o = 4)
{
    float s = 0, a = 0.5f, t = 0;
    for (int i = 0; i < o; i++) s += a * noise(x, y, z), t += a, a *= 0.5f, x = x * 2.03f + 11.3f, y = y * 2.03f + 5.7f, z *= 2.03f;
    return s / t;
}

// ---- the place
static const V kEye = {0, 1.45f, 0};
static const float kPitch = 0.045f;  // looking a little up
static const V kSun = {0.50f, 0.78f, 0.38f};  // towards the moon: from the right, ahead and high
static float pathX(float z) { return -0.9f + 0.115f * z + 1.5f * sinf(z * 0.13f + 0.5f); }
static float ground(float x, float z)
{
    const float off = fabsf(x - pathX(z));
    return 0.55f * ease(1.2f, 7.0f, off) * fbm(x * 0.23f + 9, z * 0.23f) + 0.10f * fbm(x * 0.9f, z * 0.9f + 40) + 0.10f * ease(0.8f, 2.2f, off);
}
// the moonlight that gets through the leaves at p (0..1): gaps in the roof, seen along its way
static float light(V p, int which = 0)
{
    const V s = unit(kSun);
    const float t = (9.0f - p.y) / s.y;
    const float x = p.x + s.x * t, z = p.z + s.z * t;
    const float open = 0.17f * expf(-powf((p.x - pathX(p.z)) / 3.4f, 2));
    const float g = fbm(x * 0.42f + 31.7f * which, z * 0.42f + 3.1f + 0.22f * which, 0, 3) + open;
    return ease(0.61f, 0.72f, g);
}
// the mist's own colour in the direction d (dim blue, the clearing at the path's end bright)
static V glowWay()
{
    return unit(V{pathX(46) - 0.4f, 3.2f, 46});
}
static V mist(V d)
{
    static const V g = glowWay();
    const float a = acosf(clampf(dot(d, g), -1, 1));
    const float near = expf(-a / 0.10f), wide = expf(-a / 0.34f);
    const float up = ease(-0.12f, 0.45f, d.y);
    V c = {0.0030f, 0.0105f, 0.0270f};
    c = c * (1.0f - 0.55f * up);
    return c + V{0.030f, 0.115f, 0.240f} * wide * 0.42f + V{0.090f, 0.220f, 0.360f} * near * 0.55f;
}
static const float kThick = 0.055f;  // of the mist, a metre

// ---- the pictures
static int W, H;
static float F;
struct Buf {
    std::vector<float> z;
    std::vector<V> c;
    void clear() { z.assign((size_t) W * H, 1e9f); c.assign((size_t) W * H, V{0, 0, 0}); }
};
static Buf B;
static float gFrom, gTo;  // the depth range that is drawn now
static const float cp = cosf(kPitch), sp = sinf(kPitch);
static V toCam(V p) { p = p - kEye; return {p.x, p.y * cp - p.z * sp, p.y * sp + p.z * cp}; }
static V wayOf(float px, float py)
{
    const V d = {(px - W * 0.5f) / F, (H * 0.56f - py) / F, 1};
    return unit(V{d.x, d.y * cp + sp, -d.y * sp + cp});
}
// (one thing by itself, seen straight from the path, without mist: kFlat pixels a metre, its place's lower left corner at gX, gY)
static float gFlat, gX, gY;
static float scaleAt(float z) { return gFlat > 0 ? gFlat : F / z; }
static bool project(V p, float& x, float& y, float& z)
{
    if (gFlat > 0) {
        x = (p.x - gX) * gFlat, y = H - (p.y - gY) * gFlat, z = p.z + 10;
        return true;
    }
    const V c = toCam(p);
    if (c.z < 0.25f) return false;
    x = W * 0.5f + c.x / c.z * F, y = H * 0.56f - c.y / c.z * F, z = c.z;
    return true;
}
static V fogged(V c, V p)
{
    if (gFlat > 0) return c;
    V d = p - kEye;
    const float l = sqrtf(dot(d, d));
    const float t = expf(-kThick * std::max(0.0f, l - 2.0f));
    return c * t + mist(d * (1 / l)) * (1 - t);
}
static void put(int x, int y, float z, V c)
{
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    const size_t i = (size_t) y * W + x;
    if (z < B.z[i]) B.z[i] = z, B.c[i] = c;
}
static V lit(V base, V p, V n, float through)
{
    // `through`: how much light a thin leaf lets pass
    const V s = unit(kSun), g = unit(V{pathX(46), 4, 46} - p);
    const float l = light(p);
    const float d = std::max(0.0f, dot(n, s)), back = std::max(0.0f, -dot(n, s)) * through;
    const float e = std::max(0.0f, dot(n, g)), eb = std::max(0.0f, -dot(n, g)) * through;
    const V moon = V{0.62f, 0.95f, 1.18f} * (1.9f * l * (d + back));
    const V clearing = V{0.22f, 0.50f, 0.80f} * (0.42f * (e + eb));
    const V sky = V{0.030f, 0.062f, 0.115f} * (0.55f + 0.45f * n.y);
    const V a = moon + clearing + sky;
    return {base.x * a.x, base.y * a.y, base.z * a.z};
}

// a piece of trunk or branch between two rings; across it bark
static void limb(V a, V b, float ra, float rb, float seed, float along, bool bark)
{
    float ax, ay, az, bx, by, bz;
    if (!project(a, ax, ay, az) || !project(b, bx, by, bz)) return;
    const float zm = 0.5f * (az + bz);
    if (zm < gFrom || zm >= gTo) return;
    const float wa = ra * scaleAt(az), wb = rb * scaleAt(bz);
    float dx = bx - ax, dy = by - ay;
    const float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.01f) return;
    dx /= len, dy /= len;
    const float m = std::max(wa, wb) + 1.5f;
    const int x0 = (int) std::max(0.0f, std::min(ax, bx) - m), x1 = (int) std::min(W - 1.0f, std::max(ax, bx) + m);
    const int y0 = (int) std::max(0.0f, std::min(ay, by) - m), y1 = (int) std::min(H - 1.0f, std::max(ay, by) + m);
    const V axis = unit(b - a), view = gFlat > 0 ? V{0, 0, -1} : unit(kEye - a), side = unit(cross(axis, view)), front = cross(side, axis);
    const float L = sqrtf(dot(b - a, b - a));
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            const float qx = x + 0.5f - ax, qy = y + 0.5f - ay;
            const float t = qx * dx + qy * dy;
            if (t < -0.35f * wa || t > len + 0.35f * wb) continue;
            const float k = clampf(t / len, 0, 1), w = std::max(0.42f, mix(wa, wb, k));
            float s = (qx * -dy + qy * dx) / w;
            const V world = a + (b - a) * k;
            float rough = 0, edge = 0;
            const float r = mix(ra, rb, k);
            if (bark) {
                rough = fbm(s * 2.6f + seed * 7, (along + k * L) * 0.9f + seed, seed, 4);
                edge = (noise(seed * 3 + (s > 0 ? 9 : 0), (along + k * L) * 7.0f) - 0.5f) * 0.10f;
            }
            if (fabsf(s) > 1 + edge) continue;
            s = clampf(s, -0.995f, 0.995f);
            // (screen across: -dy, dx; its world side by sign)
            const float sgn = dot(side, V{-dy, -dx * 1.0f, 0}) >= 0 ? 1.0f : -1.0f;
            V n = side * (s * sgn) + front * sqrtf(1 - s * s);
            V base = {0.105f, 0.112f, 0.100f};
            if (bark) {
                const float crack = ease(0.30f, 0.62f, fbm(s * 5.5f + seed * 3, (along + k * L) * 1.7f + seed * 5, seed, 4));
                n = unit(n + side * ((rough - 0.5f) * 1.5f) + axis * ((noise(s * 9 + seed, (along + k * L) * 9) - 0.5f) * 0.5f));
                base = base * (0.35f + 1.05f * crack);
                const float moss = ease(0.50f, 0.72f, fbm(s * 1.7f + 20 + seed, (along + k * L) * 0.6f, seed, 3)) * ease(4.5f, 0.0f, world.y);
                base = base * (1 - moss) + V{0.060f, 0.115f, 0.050f} * moss;
            }
            const V p = world + n * r;
            put(x, y, mix(az, bz, k) - r * sqrtf(1 - s * s), fogged(lit(base, p, n, 0), p));
        }
    }
}

// a leaf: a small pointed oval turned any way
static void leaf(V p, float size, V n, V along, V base, float through)
{
    float px, py, z;
    if (!project(p, px, py, z) || z < gFrom || z >= gTo) return;
    const float r = size * scaleAt(z);
    if (px < -r || py < -r || px > W + r || py > H + r) return;
    const V a = along * size, b = unit(cross(n, along)) * (size * 0.42f);
    float ax, ay, bx, by, t;
    if (!project(p + a, ax, ay, t) || !project(p + b, bx, by, t)) return;
    ax -= px, ay -= py, bx -= px, by -= py;
    const V c = fogged(lit(base, p, n, through), p);
    float det = ax * by - ay * bx;
    if (r < 0.9f || fabsf(det) < 0.35f) {  // a point or edge on
        put((int) px, (int) py, z, c);
        if (r > 1.2f) for (float k = -1; k <= 1; k += 0.5f / r) put((int) (px + ax * k), (int) (py + ay * k), z, c);
        return;
    }
    const int m = (int) (r + 2);
    for (int y = (int) py - m; y <= (int) py + m; y++) {
        for (int x = (int) px - m; x <= (int) px + m; x++) {
            const float qx = x + 0.5f - px, qy = y + 0.5f - py;
            const float u = (qx * by - qy * bx) / det, v = (ax * qy - ay * qx) / det;
            const float lim = 1 - u * u;
            if (lim <= 0 || fabsf(v) > lim) continue;
            const float vein = 1.0f - 0.35f * ease(0.10f, 0.0f, fabsf(v)) + 0.18f * v;
            put(x, y, z, c * vein);
        }
    }
}

// a blade of grass or a frond's stem: a thin bent strip
static void blade(V p, V way, float h, float w, float bend, V base)
{
    float x, y, z;
    if (!project(p, x, y, z) || z < gFrom || z >= gTo) return;
    const int n = 7;
    V q = p;
    for (int i = 0; i < n; i++) {
        const float k = (i + 1.0f) / n;
        const V next = p + V{way.x * bend * k * k, h * (k - 0.32f * bend / std::max(0.05f, h) * k * k * 0.6f), way.z * bend * k * k};
        float ax, ay, az, bx, by, bz;
        if (project(q, ax, ay, az) && project(next, bx, by, bz)) {
            const float wa = std::max(0.45f, w * (1 - (k - 1.0f / n) * 0.9f) * scaleAt(az));
            const V nn = unit(V{way.x * 0.4f, 0.55f, way.z * 0.4f} + (kEye - p) * (0.35f / z));
            const V c = fogged(lit(base * (0.45f + 0.75f * k), next, nn, 0.9f), next);
            const float l = std::max(fabsf(bx - ax), fabsf(by - ay));
            for (float s = 0; s <= l; s += 0.7f) {
                const float t = l > 0 ? s / l : 0, cx = mix(ax, bx, t), cy = mix(ay, by, t);
                for (float e = -wa * 0.5f; e <= wa * 0.5f; e += 0.8f) put((int) (cx + e), (int) cy, az, c);
            }
        }
        q = next;
    }
}

static void leaves(Dice& d, V at, float spread, int n, float size, bool light_)
{
    for (int i = 0; i < n; i++) {
        const V p = at + V{d.n() * spread, d.n() * spread * 0.6f, d.n() * spread};
        const V nn = unit(V{d.n() * 0.7f, d.r(0.1f, 1), d.n() * 0.7f}), al = unit(cross(nn, V{d.n(), d.n(), d.n()}));
        const float tone = d.r(0.6f, 1.25f);
        leaf(p, size * d.r(0.7f, 1.3f), nn, al, (light_ ? V{0.090f, 0.150f, 0.070f} : V{0.060f, 0.098f, 0.050f}) * tone, 0.75f);
    }
}

static void branch(Dice& d, V p, V way, float len, float r, int depth, float leafy, float seed)
{
    const int n = depth > 1 ? 7 : 4;
    float along = 0;
    for (int i = 0; i < n; i++) {
        const V next = p + way * (len / n);
        const float r2 = r * (1 - 0.62f / n);
        limb(p, next, r, r2, seed, along, r > 0.035f);
        along += len / n;
        p = next, r = r2;
        way = unit(way + V{d.n() * 0.20f, d.n() * 0.13f + 0.035f, d.n() * 0.20f});
        if (depth > 0 && i > 0 && d.u() < 0.80f) {
            const V sidew = unit(cross(way, V{d.n(), d.n(), d.n()}));
            branch(d, p, unit(way * 0.55f + sidew * 0.8f + V{0, 0.12f, 0}), len * d.r(0.40f, 0.62f), r * 0.58f, depth - 1, leafy, seed + i);
        }
        if (depth <= 1 && leafy > 0) leaves(d, p, 0.06f + len * 0.085f, (int) (leafy * d.r(7, 19)), 0.029f, false);
    }
}

static void tree(Dice& d, float x, float z, float r, float h, float leafy)
{
    V p = {x, ground(x, z) - 0.15f, z}, way = unit(V{d.n() * 0.05f, 1, d.n() * 0.04f});
    const float seed = d.r(0, 60);
    const int n = 26;
    float along = 0;
    for (int i = 0; i < n; i++) {  // roots spread, then the stem
        const float k = (float) i / n, flare = 1 + 0.9f * expf(-k * n * h / n / 0.28f), flare2 = 1 + 0.9f * expf(-(k + 1.0f / n) * h / 0.28f);
        const V next = p + way * (h / n);
        limb(p, next, r * (1 - 0.55f * k) * flare, r * (1 - 0.55f * (k + 1.0f / n)) * flare2, seed, along, true);
        along += h / n;
        p = next;
        way = unit(way + V{d.n() * 0.030f, 0.02f, d.n() * 0.030f});
        const float up = k * h;
        if (up > 1.7f && d.u() < (up > 3.2f ? 0.85f : 0.35f)) {
            const float a = d.r(0, 6.2832f);
            branch(d, p, unit(V{cosf(a), d.r(0.05f, 0.75f), sinf(a)}), d.r(0.9f, 2.4f) * (0.7f + r * 1.6f), r * d.r(0.16f, 0.34f), up > 3 ? 2 : 1, up > 2.6f ? leafy : leafy * 0.35f, seed + i);
        }
    }
}

static void fern(Dice& d, float x, float z, float s)
{
    const V o = {x, ground(x, z), z};
    const int n = 7 + (int) (d.u() * 6);
    for (int i = 0; i < n; i++) {
        const float a = d.r(0, 6.2832f), len = s * d.r(0.6f, 1.1f);
        const V w = {cosf(a), 0, sinf(a)};
        const V green = V{0.075f, 0.150f, 0.062f} * d.r(0.7f, 1.3f);
        V p = o;
        const int m = 16;
        for (int k = 1; k <= m; k++) {
            const float t = (float) k / m;
            const V q = o + V{w.x * len * t, len * (0.95f * t - 0.85f * t * t), w.z * len * t};
            limb(p, q, 0.006f, 0.005f, 0, 0, false);
            const V sd = {-w.z, 0, w.x};
            const float ll = len * 0.24f * sinf(3.1416f * std::min(1.0f, t * 0.92f + 0.08f));
            for (int e = -1; e <= 1; e += 2) {
                const V al = unit(sd * (float) e + w * 0.45f + V{0, -0.15f, 0});
                leaf(q + al * (ll * 0.5f), ll * 0.55f, unit(V{w.x * 0.3f, 1, w.z * 0.3f}), al, green, 0.8f);
            }
            p = q;
        }
    }
}

static void groundPicture()
{
#pragma omp parallel for schedule(dynamic, 8)
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            const V d = wayOf(x + 0.5f, y + 0.5f);
            V col = mist(d);
            const size_t i = (size_t) y * W + x;
            if (d.y < 0.02f) {
                float t = 0.8f, step = 0.05f;
                bool hit = false;
                for (int k = 0; k < 260 && t < 90; k++) {
                    const V p = kEye + d * t;
                    const float over = p.y - ground(p.x, p.z);
                    if (over < 0.004f * t) {
                        hit = true;
                        break;
                    }
                    step = std::max(0.02f, over * 0.75f);
                    t += std::min(step, 1.5f);
                }
                if (hit) {
                    const V p = kEye + d * t;
                    const float e = 0.03f + 0.004f * t;
                    const float off = fabsf(p.x - pathX(p.z)), way = ease(1.9f, 0.5f, off + 0.5f * (fbm(p.x * 1.3f, p.z * 1.3f) - 0.5f));
                    const float litter = fbm(p.x * 11, p.z * 11, 0, 4), stone = fbm(p.x * 3.1f + 8, p.z * 3.1f, 0, 4);
                    V n = unit(V{ground(p.x - e, p.z) - ground(p.x + e, p.z) + (litter - 0.5f) * 0.09f, 2 * e, ground(p.x, p.z - e) - ground(p.x, p.z + e) + (stone - 0.5f) * 0.09f});
                    V base = V{0.115f, 0.118f, 0.088f} * (0.30f + 1.25f * litter * litter * 1.6f) * (1 - way) + V{0.170f, 0.165f, 0.150f} * (0.50f + 0.8f * stone) * way;
                    const float rut = expf(-powf((off - 0.55f) / 0.16f, 2)) * way;
                    base = base * (1 - 0.45f * rut);
                    col = fogged(lit(base, p, n, 0), p);
                    if (t >= gFrom) B.z[i] = toCam(p).z;
                }
            }
            B.c[i] = col;
        }
    }
}

// the light in the mist along each view
static void shafts(std::vector<float>& out, int w, int h, int which, float to)
{
    out.assign((size_t) w * h, 0);
    const float s = (float) W / w;
#pragma omp parallel for schedule(dynamic, 4)
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const V d = wayOf((x + 0.5f) * s, (y + 0.5f) * s);
            float most = to;
            if (d.y < -0.01f) most = std::min(most, (kEye.y + 0.1f) / -d.y);
            float sum = 0;
            const float step = 0.14f;
            for (float t = 1.2f + step * (hash(x * 7919 + y * 104729) & 255) / 255.0f; t < most; t += step) {
                const V p = kEye + d * t;
                if (p.y > 9) break;
                sum += light(p, which) * expf(-kThick * t) * step * (0.55f + 0.45f * expf(-p.y / 3.5f));
            }
            const float a = dot(d, unit(kSun));
            out[(size_t) y * w + x] = sum * (0.55f + 0.6f * std::max(0.0f, a) * std::max(0.0f, a));
        }
    }
}

static std::string gDir;
static void save(const char* name, const std::vector<float>& v)
{
    FILE* f = fopen((gDir + "/" + name).c_str(), "wb");
    if (!f || fwrite(v.data(), 4, v.size(), f) != v.size()) exit(1);
    fclose(f);
}

static const int kFine = 2;  // pictures drawn that much larger

// what was drawn, in a w x h part at (x0, y0) of a picture `wide` across; with how much it covers when `own`
static void take(std::vector<float>& out, int wide, int x0, int y0, int w, int h, bool own)
{
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            V c = {0, 0, 0};
            float n = 0;
            for (int j = 0; j < kFine; j++)
                for (int i = 0; i < kFine; i++) {
                    const size_t at = (size_t) (y * kFine + j) * W + x * kFine + i;
                    if (!own || B.z[at] < 1e8f) c = c + B.c[at], n++;
                }
            float* o = &out[((size_t) (y0 + y) * wide + x0 + x) * (own ? 4 : 3)];
            if (n > 0) c = c * (1 / n);
            o[0] = c.x, o[1] = c.y, o[2] = c.z;
            if (own) o[3] = n / (kFine * kFine);
        }
}

// one thing by itself: `wide` metres and `w` x `h` pixels, its feet in the middle below
static void alone(float wide, int w, int h, float x, float y)
{
    W = w * kFine, H = h * kFine;
    gFlat = W / wide, gX = x - wide / 2, gY = y;
    gFrom = -1e8f, gTo = 1e8f;
    B.clear();
}

static void stem(Dice& d, float at, float r)
{
    const float seed = d.r(0, 60), lean = d.r(-0.05f, 0.05f), wave = d.r(0, 6), h = 4.3f;
    const int n = 30;
    V p = {at, -0.2f, 0};
    float along = 0;
    for (int i = 0; i < n; i++) {
        const float k = (i + 1.0f) / n, y = -0.2f + (h + 0.2f) * k;
        const float up = sinf(k * 3.1416f);  // (bent between its feet and its top, both in the middle)
        const V next = {at + up * (lean + 0.018f * sinf(wave + k * 7)), y, up * 0.03f * sinf(wave * 2 + k * 5)};
        const float ra = r * (1 - 0.24f * (k - 1.0f / n)) * (1 + 0.95f * expf(-(p.y + 0.2f) / 0.26f)), rb = r * (1 - 0.24f * k) * (1 + 0.95f * expf(-(y + 0.2f) / 0.26f));
        limb(p, next, ra, rb, seed, along, true);
        along += h / n;
        p = next;
        if (y > 1.3f && y < 3.9f && d.u() < 0.30f) {  // the stump of a branch, ivy
            const float side = d.u() < 0.5f ? -1.0f : 1.0f;
            V a = p, w = unit(V{side, d.r(0.1f, 0.8f), d.r(-0.6f, 0.2f)});
            const float len = d.r(0.06f, 0.20f);
            for (int q = 0; q < 3; q++) {
                const V b = a + w * (len / 2 + r * 0.35f);
                limb(a, b, r * (0.20f - q * 0.05f), r * (0.15f - q * 0.05f), seed + i, 0, true);
                a = b, w = unit(w + V{d.n() * 0.2f, d.n() * 0.2f, 0});
            }
        }
    }
    for (int i = 0; i < 70; i++) {
        const float y = 1.9f * powf(d.u(), 1.6f), x = d.n() * r * 0.8f;
        const V nn = unit(V{d.n() * 0.5f, 0.7f, -0.6f});
        leaf({at + x, y, -r * 0.9f}, d.r(0.016f, 0.034f), nn, unit(cross(nn, V{d.n(), d.n(), d.n()})), V{0.055f, 0.100f, 0.048f} * d.r(0.6f, 1.3f), 0.6f);
    }
}

static void crown(Dice& d, float at)
{
    const float seed = d.r(0, 60);
    V p = {at, -0.1f, 0};
    float r = 0.105f, along = 0;
    for (int i = 0; i < 16; i++) {
        const V next = {at + 0.10f * sinf(i * 0.6f + seed), p.y + 0.27f, 0.05f * sinf(i * 0.9f)};
        limb(p, next, r, r * 0.92f, seed, along, true);
        r *= 0.92f, along += 0.27f, p = next;
        const int n = 2 + (d.u() < 0.6f);
        for (int b = 0; b < n; b++) {
            const float a = d.r(0, 6.2832f), len = d.r(1.05f, 1.75f) * (1.0f - 0.40f * i / 16);
            branch(d, p, unit(V{cosf(a) * 1.3f, d.r(0.0f, 0.6f), sinf(a)}), len, r * 0.42f, 2, 1.5f, seed + i);
        }
    }
}

int main(int argc, char** argv)
{
    if (argc < 2) return 2;
    gDir = argv[1];
    {  // the wood far away
        const int w = 1024, h = 424;
        W = w * kFine, H = h * kFine, F = W * 0.62f;
        gFrom = 22, gTo = 1e8f;
        B.clear();
        groundPicture();
        Dice d = {20261226u};
        for (int k = 0; k < 420; k++) {
            const float z = 22 + 45 * d.u(), x = d.r(-1, 1) * (3 + z * 0.95f), r = d.r(0.05f, 0.18f) * (d.u() < 0.14f ? 1.6f : 1);
            if (fabsf(x - pathX(z)) < 1.9f + 0.02f * z) continue;
            Dice q = {hash(777 + (uint32_t) k)};
            tree(q, x, z, r, q.r(8, 12), z > 34 ? 0.8f : 1.3f);
        }
        std::vector<float> out((size_t) w * h * 3), s;
        take(out, w, 0, 0, w, h, false);
        save("far.bin", out);
        for (int k = 0; k < 2; k++) {
            shafts(s, w / 2, h / 2, k, 24);
            save(k ? "shaft1.bin" : "shaft0.bin", s);
        }
    }
    {
        std::vector<float> out((size_t) 1024 * 1024 * 4);
        const float thick[4] = {0.115f, 0.165f, 0.085f, 0.205f};
        for (int k = 0; k < 4; k++) {
            const float at = 3.1f + 5.3f * k;
            alone(1.0f, 256, 1024, at, 0);
            Dice d = {hash(4100 + k)};
            stem(d, at, thick[k]);
            take(out, 1024, k * 256, 0, 256, 1024, true);
        }
        save("stems.bin", out);
    }
    {
        std::vector<float> out((size_t) 1024 * 1024 * 4);
        for (int k = 0; k < 2; k++) {
            const float at = 4.0f + 7.1f * k;
            alone(4.6f, 512, 512, at, 0);
            Dice d = {hash(5200 + k)};
            crown(d, at);
            take(out, 1024, k * 512, 0, 512, 512, true);
        }
        for (int k = 0; k < 4; k++) {
            const float at = 2.6f + 3.7f * k;
            alone(2.0f, 512, 256, at, -0.03f);
            Dice d = {hash(6300 + k)};
            for (int i = 0; k < 2 && i < 9; i++) {  // (a bush: thin stems from the middle)
                branch(d, {at + d.r(-0.35f, 0.35f), 0, d.r(-0.3f, 0.3f)}, unit(V{d.n() * 0.75f, 1.0f, d.n() * 0.5f}), d.r(0.45f, 0.72f), 0.010f, 1, 2.2f, 3);
            }
            if (k == 2) {
                for (int f = 0; f < 3; f++) {
                    gY = ground(at + (f - 1) * 0.38f, 0.1f * f) - 0.03f;  // (fern() stands on the wood's ground)
                    fern(d, at + (f - 1) * 0.38f, 0.1f * f, f == 1 ? 0.62f : 0.46f);
                }
            }
            for (int i = 0; i < (k == 3 ? 900 : 260); i++) {
                const float x = d.n() * (k == 3 ? 0.46f : 0.40f), a = d.r(0, 6.2832f);
                if (k == 2) break;
                gY = -0.03f;
                blade({at + x, 0, d.r(-0.3f, 0.3f)}, {cosf(a), 0, sinf(a)}, d.r(0.10f, 0.46f) * (1 - fabsf(x) * 0.6f), 0.0075f, d.r(0.04f, 0.30f), V{0.105f, 0.165f, 0.075f} * d.r(0.6f, 1.3f));
            }
            take(out, 1024, k % 2 * 512, 512 + k / 2 * 256, 512, 256, true);
        }
        save("leaves.bin", out);
    }
    {  // the ground from above; what its light and its stones were 12 m on melts into its start
        const int n = 1024;
        std::vector<float> out((size_t) n * n * 3);
#pragma omp parallel for
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                V sum = {0, 0, 0};
                const float along = 12.0f * (y + 0.5f) / n, melt = ease(9.6f, 12.0f, along);
                for (int k = 0; k < 2; k++) {
                    const float share = k ? melt : 1 - melt;
                    if (share <= 0) continue;
                    const float z = 40 + along - 12.0f * k, off = 8.0f * ((x + 0.5f) / n - 0.5f);
                    const V p = {off + pathX(z), 0, z};
                    const float side = fabsf(off), way = ease(1.55f, 0.55f, side + 0.55f * (fbm(p.x * 1.3f, p.z * 1.3f) - 0.5f));
                    const float litter = fbm(p.x * 11, p.z * 11, 0, 4), stone = fbm(p.x * 3.4f + 8, p.z * 3.4f, 0, 4), grit = fbm(p.x * 30, p.z * 30, 0, 3);
                    const float e = 0.02f;
                    auto up = [&](float a, float b) { return 0.055f * fbm(a * 9, b * 9, 0, 3) + 0.05f * fbm(a * 2.6f, b * 2.6f, 0, 3); };
                    const V nn = unit(V{up(p.x - e, p.z) - up(p.x + e, p.z), 2 * e, up(p.x, p.z - e) - up(p.x, p.z + e)});
                    V base = V{0.100f, 0.105f, 0.080f} * (0.30f + 0.95f * litter) * (1 - way) + V{0.170f, 0.165f, 0.150f} * (0.35f + 0.75f * stone + 0.35f * grit) * way;
                    base = base * (1 - 0.40f * expf(-powf((side - 0.50f) / 0.15f, 2)) * way);
                    const float moss = ease(0.48f, 0.66f, fbm(p.x * 0.9f + 3, p.z * 0.9f, 0, 3)) * (1 - way);
                    base = base * (1 - 0.6f * moss) + V{0.050f, 0.100f, 0.045f} * (0.6f * moss * (0.5f + litter));
                    sum = sum + lit(base, p, nn, 0) * share;
                }
                float* o = &out[((size_t) y * n + x) * 3];
                o[0] = sum.x, o[1] = sum.y, o[2] = sum.z;
            }
        save("ground.bin", out);
    }
}
