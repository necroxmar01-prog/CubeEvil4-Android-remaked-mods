// Draws the title menu's night scene (port/whole/runtime/title_scene_draw.h) as pictures on the PC, without the game:
//   g++ -O2 -o preview title_scene_preview.cpp && ./preview ../whole/data/title-scene.bin OUT WIDTH HEIGHT T0 STEP COUNT
// writes OUT0000.ppm ... The same quads as in the game; blending and filtering as the graphics chip's.
#include "../whole/runtime/title_scene_draw.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

using namespace titlescene;
struct Pic {
    int w, h;
    std::vector<uint8_t> t;
    float at(float u, float v, bool wrap) const
    {
        const float x = u * w - 0.5f, y = v * h - 0.5f;
        const int xi = (int) floorf(x), yi = (int) floorf(y);
        const float fx = x - xi, fy = y - yi;
        auto g = [&](int a, int b) {
            a = wrap ? ((a % w) + w) % w : a < 0 ? 0 : a >= w ? w - 1 : a;
            b = wrap ? ((b % h) + h) % h : b < 0 ? 0 : b >= h ? h - 1 : b;
            return (float) t[(size_t) b * w + a];
        };
        return ((g(xi, yi) * (1 - fx) + g(xi + 1, yi) * fx) * (1 - fy) + (g(xi, yi + 1) * (1 - fx) + g(xi + 1, yi + 1) * fx) * fy) / 255.0f;
    }
};
Pic gPic[kPics];
int W, H, gQuads;
std::vector<float> gOut;
float gK, gLeft, gTop;

struct Screen {
    static float q8(float v) { return floorf((v < 0 ? 0 : v > 1 ? 1 : v) * 255.0f + 0.5f) / 255.0f; }
    void tri(int pic, int blend, const Corner& a, const Corner& b, const Corner& c)
    {
        const float ax = (a.x - gLeft) * gK, ay = (a.y - gTop) * gK, bx = (b.x - gLeft) * gK, by = (b.y - gTop) * gK, cx = (c.x - gLeft) * gK, cy = (c.y - gTop) * gK;
        const float det = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
        if (fabsf(det) < 1e-6f) return;
        const int x0 = (int) fmaxf(0, floorf(fminf(ax, fminf(bx, cx)))), x1 = (int) fminf(W - 1, ceilf(fmaxf(ax, fmaxf(bx, cx))));
        const int y0 = (int) fmaxf(0, floorf(fminf(ay, fminf(by, cy)))), y1 = (int) fminf(H - 1, ceilf(fmaxf(ay, fmaxf(by, cy))));
        const bool wrap = pic == kCloud || pic == kMist;
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                const float px = x + 0.5f, py = y + 0.5f;
                const float j = ((px - ax) * (cy - ay) - (cx - ax) * (py - ay)) / det, k = ((bx - ax) * (py - ay) - (px - ax) * (by - ay)) / det, i = 1 - j - k;
                if (i < 0 || j < 0 || k <= 0) continue;
                const float m = gPic[pic].at(a.u * i + b.u * j + c.u * k, a.v * i + b.v * j + c.v * k, wrap);
                const float al = q8(m * q8(a.c.a * i + b.c.a * j + c.c.a * k));
                const float col[3] = {q8(a.c.r * i + b.c.r * j + c.c.r * k), q8(a.c.g * i + b.c.g * j + c.c.g * k), q8(a.c.b * i + b.c.b * j + c.c.b * k)};
                float* o = &gOut[(size_t) (y * W + x) * 3];
                for (int n = 0; n < 3; n++) o[n] = q8(col[n] * al + o[n] * (blend == kAdd ? 1.0f : 1.0f - al));
            }
    }
    void quad(int pic, int blend, const Corner c[4])
    {
        gQuads++;
        tri(pic, blend, c[0], c[1], c[2]);
        tri(pic, blend, c[0], c[2], c[3]);
    }
};

int main(int argc, char** argv)
{
    if (argc < 8) return 2;
    FILE* f = fopen(argv[1], "rb");
    uint32_t n = 0;
    char magic[4];
    if (!f || fread(magic, 4, 1, f) != 1 || fread(&n, 4, 1, f) != 1 || n != kFilePics) return 1;
    for (uint32_t i = 0; i < n; i++) {
        uint16_t s[2];
        uint32_t len;
        if (fread(s, 4, 1, f) != 1 || fread(&len, 4, 1, f) != 1) return 1;
        std::vector<uint8_t> d(len);
        if (fread(d.data(), len, 1, f) != 1) return 1;
        Pic& p = gPic[i];
        p.w = s[0], p.h = s[1];
        if (len == (uint32_t) p.w * p.h) p.t = d;
        else
            for (size_t k = 0; k < d.size();) {
                const int v = d[k] & 15, r = d[k++] >> 4;
                size_t run = r + 1;
                if (r == 15) for (;;) { const int e = d[k++]; run += e; if (e != 255) break; }
                p.t.insert(p.t.end(), run, (uint8_t) (v * 17));
            }
        if (p.t.size() != (size_t) p.w * p.h) return 1;
    }
    Pic& g = gPic[kGlow];
    g.w = g.h = 128;
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) g.t.push_back(re4_title_glow(x, y));
    W = atoi(argv[3]), H = atoi(argv[4]);
    const float t0 = atof(argv[5]), step = atof(argv[6]);
    for (int i = 0; i < atoi(argv[7]); i++) {
        gOut.assign((size_t) W * H * 3, 0.0f);
        Screen s;
        Scene<Screen> scene = {s, 0, 0, 0, 0};
        view(&scene.left, &scene.right, &scene.top, &scene.bottom, (float) W / H, 0.0f, 0.0f);
        gK = W / (scene.right - scene.left), gLeft = scene.left, gTop = scene.top;
        gQuads = 0;
        scene.draw(t0 + step * i);
        char name[512];
        snprintf(name, sizeof(name), "%s%04d.ppm", argv[2], i);
        FILE* o = fopen(name, "wb");
        fprintf(o, "P6\n%d %d\n255\n", W, H);
        for (float v : gOut) fputc((int) (v * 255.0f + 0.5f), o);
        fclose(o);
    }
    printf("%d quads\n", gQuads);
}
