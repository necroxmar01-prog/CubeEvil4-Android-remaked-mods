// Draws the forest of the title menu (runtime/title_scene.cpp, 26.12.2026): a wood at night of this project's own, made up here
// from nothing but numbers (no picture or model of any game). Trunks, branches, leaves, ferns and grass stand in a real space
// before a camera; moonlight falls through gaps in the roof of leaves, in the mist and on whatever it meets.
//
//   g++ -O3 -march=native -ffast-math -o title_forest title_forest.cpp && ./title_forest OUTDIR [SCALE]
//
// writes OUTDIR/far.bin (RGB), mid.bin, near.bin (RGBA: what stands nearer, by itself), shaft0.bin, shaft1.bin (one value: the
// light in the mist); float32, W x H (x SCALE / 2). port/tools/title_scene.py packs them.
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
static bool project(V p, float& x, float& y, float& z)
{
    const V c = toCam(p);
    if (c.z < 0.25f) return false;
    x = W * 0.5f + c.x / c.z * F, y = H * 0.56f - c.y / c.z * F, z = c.z;
    return true;
}
static V fogged(V c, V p)
{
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
    const float wa = ra / az * F, wb = rb / bz * F;
    float dx = bx - ax, dy = by - ay;
    const float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.01f) return;
    dx /= len, dy /= len;
    const float m = std::max(wa, wb) + 1.5f;
    const int x0 = (int) std::max(0.0f, std::min(ax, bx) - m), x1 = (int) std::min(W - 1.0f, std::max(ax, bx) + m);
    const int y0 = (int) std::max(0.0f, std::min(ay, by) - m), y1 = (int) std::min(H - 1.0f, std::max(ay, by) + m);
    const V axis = unit(b - a), view = unit(kEye - a), side = unit(cross(axis, view)), front = cross(side, axis);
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
    const float r = size / z * F;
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
            const float wa = std::max(0.45f, w * (1 - (k - 1.0f / n) * 0.9f) / az * F);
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

int main(int argc, char** argv)
{
    if (argc < 2) return 2;
    gDir = argv[1];
    const int ss = 2, scale = argc > 2 ? atoi(argv[2]) : 2;  // (scale 1: half the size, for a look)
    const int w = 1024 * scale, h = 424 * scale;
    W = w * ss, H = h * ss, F = W * 0.62f;
    for (int layer = 0; layer < 3; layer++) {
        gFrom = layer == 0 ? 10.5f : layer == 1 ? 4.6f : 0.3f;
        gTo = layer == 0 ? 1e8f : layer == 1 ? 10.5f : 4.6f;
        B.clear();
        if (layer == 0) groundPicture();
        Dice d = {20261226u};
        struct T { float x, z, r; };
        std::vector<T> ts;
        for (int k = 0; k < 20000 && ts.size() < 520; k++) {
            const float z = 3.4f + 58 * powf(d.u(), 0.8f), x = d.r(-1, 1) * (3 + z * 0.95f), r = d.r(0.045f, 0.17f) * (d.u() < 0.14f ? 1.6f : 1);
            if (fabsf(x - pathX(z)) < 1.55f + r + 0.02f * z) continue;
            bool ok = true;
            for (const T& t : ts) ok = ok && hypotf(t.x - x, t.z - z) > 0.50f + 1.8f * (r + t.r);
            if (ok) ts.push_back({x, z, r});
        }
        for (size_t k = 0; k < ts.size(); k++) {
            Dice q = {hash(777 + (uint32_t) k)};
            tree(q, ts[k].x, ts[k].z, ts[k].r, q.r(7.5f, 11), ts[k].z > 30 ? 0.9f : 1.5f);
        }
        Dice g = {99};
        for (int k = 0; k < 900; k++) {  // bushes and young trees between them
            const float z = 3.3f + 40 * powf(g.u(), 1.2f), x = g.r(-1, 1) * (3 + z * 0.9f), off = fabsf(x - pathX(z));
            const uint32_t s = hash(5000 + k);
            if (off < 1.7f) continue;
            Dice q = {s};
            if (q.u() < 0.62f) fern(q, x, z, q.r(0.45f, 0.95f));
            else {
                V o = {x, ground(x, z), z};
                for (int b = 0; b < 5; b++) branch(q, o, unit(V{q.n() * 0.6f, 1, q.n() * 0.6f}), q.r(0.5f, 1.4f), 0.010f, 1, 1.2f, 3);
            }
        }
        for (int k = 0; k < 230000; k++) {
            const float z = 2.1f + 34 * powf(g.u(), 1.5f), x = g.r(-1, 1) * (2.2f + z * 0.9f), off = fabsf(x - pathX(z));
            const float a = g.r(0, 6.2832f), hh = g.r(0.10f, 0.42f), b = g.r(0.05f, 0.35f), tone = g.r(0.6f, 1.3f), thin = g.u();
            const float grow = fbm(x * 0.5f + 60, z * 0.5f);
            if (thin > ease(0.75f, 2.0f, off) * ease(0.36f, 0.62f, grow) * 1.15f) continue;
            blade({x, ground(x, z), z}, {cosf(a), 0, sinf(a)}, hh * (0.5f + grow), 0.0075f, b, V{0.105f, 0.165f, 0.075f} * tone);
        }
        const bool own = layer > 0;
        std::vector<float> out((size_t) w * h * (own ? 4 : 3));
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                V c = {0, 0, 0};
                float n = 0;
                for (int j = 0; j < ss; j++)
                    for (int i = 0; i < ss; i++) {
                        const size_t at = (size_t) (y * ss + j) * W + x * ss + i;
                        if (!own || B.z[at] < 1e8f) c = c + B.c[at], n++;
                    }
                float* o = &out[((size_t) y * w + x) * (own ? 4 : 3)];
                if (n > 0) c = c * (1 / n);
                o[0] = c.x, o[1] = c.y, o[2] = c.z;
                if (own) o[3] = n / (ss * ss);
            }
        save(layer == 0 ? "far.bin" : layer == 1 ? "mid.bin" : "near.bin", out);
        if (layer == 0) {
            std::vector<float> s;
            shafts(s, w / 4, h / 4, 0, 24);
            save("shaft0.bin", s);
            shafts(s, w / 4, h / 4, 1, 24);
            save("shaft1.bin", s);
        }
    }
    printf("%d %d\n", w, h);
}
