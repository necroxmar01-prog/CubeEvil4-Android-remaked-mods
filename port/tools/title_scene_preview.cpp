// Draws the title menu's forest (port/whole/runtime/title_scene_draw.h) as pictures on the PC, without the game:
//   g++ -O2 -o preview title_scene_preview.cpp && ./preview ../whole/data/title-scene.bin OUT WIDTH HEIGHT T0 STEP COUNT
// writes OUT0000.ppm ... The same quads as in the game; mixing and filtering as the graphics chip's.
#include "../whole/runtime/title_inflate.h"
#include "../whole/runtime/title_scene_draw.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

using namespace titlescene;
struct Pic {
    int w, h, f;
    std::vector<uint8_t> t;  // r g b a
    void at(float u, float v, bool wrap, float o[4]) const
    {
        const float x = u * w - 0.5f, y = v * h - 0.5f;
        const int xi = (int) floorf(x), yi = (int) floorf(y);
        const float fx = x - xi, fy = y - yi;
        for (int n = 0; n < 4; n++) o[n] = 0;
        for (int k = 0; k < 4; k++) {
            int a = xi + (k & 1), b = yi + (k >> 1);
            a = wrap ? ((a % w) + w) % w : a < 0 ? 0 : a >= w ? w - 1 : a;
            b = wrap ? ((b % h) + h) % h : b < 0 ? 0 : b >= h ? h - 1 : b;
            const float m = (k & 1 ? fx : 1 - fx) * (k >> 1 ? fy : 1 - fy) / 255.0f;
            for (int n = 0; n < 4; n++) o[n] += m * t[((size_t) b * w + a) * 4 + n];
        }
    }
    void open(const std::vector<uint8_t>& d)  // from the chip's order
    {
        t.assign((size_t) w * h * 4, 255);
        const int bw = f == 6 ? 4 : 8, bh = f == 1 || f == 6 ? 4 : 8, bytes = f == 6 ? 64 : 32;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const uint8_t* b = &d[(size_t) (y / bh * (w / bw) + x / bw) * bytes];
                uint8_t* o = &t[((size_t) y * w + x) * 4];
                const int i = x % bw, j = y % bh;
                if (f == 0) {
                    const int v = b[j * 4 + i / 2];
                    o[0] = o[1] = o[2] = o[3] = (uint8_t) ((i & 1 ? v & 15 : v >> 4) * 17);
                } else if (f == 1) {
                    o[0] = o[1] = o[2] = o[3] = b[j * 8 + i];
                } else if (f == 6) {
                    const uint8_t* q = b + (j * 4 + i) * 2;
                    o[3] = q[0], o[0] = q[1], o[1] = q[32], o[2] = q[33];
                } else {
                    const uint8_t* q = b + (j / 4 * 2 + i / 4) * 8;
                    const int k = q[4 + j % 4] >> (6 - 2 * (i % 4)) & 3;
                    int e[2][3];
                    for (int n = 0; n < 2; n++) {
                        const int c = q[n * 2] << 8 | q[n * 2 + 1], r = c >> 11, g = c >> 5 & 63, l = c & 31;
                        e[n][0] = r << 3 | r >> 2, e[n][1] = g << 2 | g >> 4, e[n][2] = l << 3 | l >> 2;
                    }
                    for (int n = 0; n < 3; n++) o[n] = (uint8_t) (k < 2 ? e[k][n] : (e[k - 2][n] * 5 + e[3 - k][n] * 3) / 8);
                }
            }
    }
};
Pic gPic[kPics];
int W, H, gQuads;
std::vector<float> gOut;
float gK, gLeft, gTop;

struct Screen {
    static float q8(float v) { return floorf((v < 0 ? 0 : v > 1 ? 1 : v) * 255.0f + 0.5f) / 255.0f; }
    void tri(int stuff, int blend, const Corner& a, const Corner& b, const Corner& c)
    {
        const float ax = (a.x - gLeft) * gK, ay = (a.y - gTop) * gK, bx = (b.x - gLeft) * gK, by = (b.y - gTop) * gK, cx = (c.x - gLeft) * gK, cy = (c.y - gTop) * gK;
        const float det = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
        if (fabsf(det) < 1e-6f) return;
        const Stuff& s = kStuff[stuff];
        const int x0 = (int) fmaxf(0, floorf(fminf(ax, fminf(bx, cx)))), x1 = (int) fminf(W - 1, ceilf(fmaxf(ax, fmaxf(bx, cx))));
        const int y0 = (int) fmaxf(0, floorf(fminf(ay, fminf(by, cy)))), y1 = (int) fminf(H - 1, ceilf(fmaxf(ay, fmaxf(by, cy))));
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                const float px = x + 0.5f, py = y + 0.5f;
                const float j = ((px - ax) * (cy - ay) - (cx - ax) * (py - ay)) / det, k = ((bx - ax) * (py - ay) - (px - ax) * (by - ay)) / det, i = 1 - j - k;
                if (i < 0 || j < 0 || k <= 0) continue;
                const float u = a.u * i + b.u * j + c.u * k, v = a.v * i + b.v * j + c.v * k;
                float m[4], n[4];
                gPic[s.pic].at(u, v, s.pic == kMist || s.pic == kGround, m);
                float col[3] = {q8(a.c.r * i + b.c.r * j + c.c.r * k), q8(a.c.g * i + b.c.g * j + c.c.g * k), q8(a.c.b * i + b.c.b * j + c.c.b * k)};
                float al = q8(a.c.a * i + b.c.a * j + c.c.a * k);
                if (s.kind == kMask) {
                    al = q8(al * m[3]);
                } else if (s.kind == kThing || s.kind == kFloor) {
                    for (int q = 0; q < 3; q++) col[q] = q8(m[q] + (col[q] - m[q]) * al);
                    al = 1.0f;
                    if (s.kind == kThing) gPic[s.second].at(u, v, false, n), al = n[3];
                } else {
                    gPic[s.second].at(u, v, false, n);
                    for (int q = 0; q < 3; q++) col[q] = s.kind == kFarWood ? q8(q8(m[q] * col[q]) * n[q] * 2) : q8(m[q] * col[q]);
                    if (s.kind == kLayer) al = q8(al * n[3]);
                }
                float* o = &gOut[(size_t) (y * W + x) * 3];
                for (int q = 0; q < 3; q++) o[q] = q8(col[q] * al + o[q] * (blend == kAdd ? 1.0f : 1.0f - al));
            }
    }
    void owner(int) {}
    void quad(int stuff, int blend, const Corner c[4])
    {
        gQuads++;
        tri(stuff, blend, c[0], c[1], c[2]);
        tri(stuff, blend, c[0], c[2], c[3]);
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
        uint16_t s[4];
        uint32_t len[2];
        if (fread(s, 8, 1, f) != 1 || fread(len, 8, 1, f) != 1) return 1;
        std::vector<uint8_t> d(len[1]), raw(len[0]);
        if (fread(d.data(), len[1], 1, f) != 1 || !inflate(d.data(), len[1], raw.data(), len[0])) return 1;
        gPic[i].f = s[0], gPic[i].w = s[1], gPic[i].h = s[2];
        gPic[i].open(raw);
    }
    for (int k = kGlow; k <= kRing; k++) {
        gPic[k].w = gPic[k].h = 64;
        for (int i = 0; i < 64 * 64 * 4; i++) gPic[k].t.push_back(re4_title_made(k, i / 4 % 64, i / 256));
    }
    // MENU=main | hard | level, MENU_LANG=es, MENU_WORDS=title-words.bin: with the title's own menu
    static Box boxes[kWordCount];
    Menu menu = {};
    const char *kindOf = getenv("MENU"), *lang = getenv("MENU_LANG") ? getenv("MENU_LANG") : "es", *words = getenv("MENU_WORDS");
    if (kindOf && words) {
        FILE* w = fopen(words, "rb");
        uint32_t h[2];
        if (!w || fread(magic, 4, 1, w) != 1 || fread(h, 8, 1, w) != 1 || h[1] != kWordCount) return 1;
        for (uint32_t i = 0; i < h[0]; i++) {
            char code[5] = {};
            uint16_t wh[2];
            uint32_t len[3];
            Box b[kWordCount];
            if (fread(code, 4, 1, w) != 1 || fread(wh, 4, 1, w) != 1 || fread(len, 12, 1, w) != 1 || fread(b, sizeof(b), 1, w) != 1) return 1;
            std::vector<uint8_t> d(len[1]), raw(len[0]);
            if (fread(d.data(), len[1], 1, w) != 1 || !inflate(d.data(), len[1], raw.data(), len[0])) return 1;
            if (strcmp(code, lang)) continue;
            memcpy(boxes, b, sizeof(b));
            gPic[kWords].f = 0, gPic[kWords].w = wh[0], gPic[kWords].h = wh[1];
            gPic[kWords].open(raw);
            menu.rtl = len[2] != 0, menu.wide = wh[0], menu.high = wh[1], menu.box = boxes;
        }
        fclose(w);
        static const unsigned char kMain[] = {kNew, kCoop, kLoad, kMods, kOptions, kExit}, kHard[] = {kNew, kCoop, kAda, kMercs, kLoad, kMods, kOptions, kExit},
            kLevels[] = {kBerserker, kPro, kNormal, kEasy};
        const bool hard = !strcmp(kindOf, "hard"), level = !strcmp(kindOf, "level");
        menu.which = level ? 2 : 1, menu.n = level ? 4 : hard ? 8 : 6;
        memcpy(menu.word, level ? kLevels : hard ? kHard : kMain, (size_t) menu.n);
        menu.cursor = level ? 2 : hard ? 5 : 0, menu.at = (float) menu.cursor, menu.news = !level;
    }
    // OPTIONS=0..4 (the screen; ASK=1 with its question), OPTION_WORDS=option-words.bin: the options
    static Box optionBoxes[kOWordCount];
    Options options = {};
    const char *screen = getenv("OPTIONS"), *optionWords = getenv("OPTION_WORDS");
    if (screen && optionWords) {
        FILE* w = fopen(optionWords, "rb");
        uint32_t h[2];
        if (!w || fread(magic, 4, 1, w) != 1 || fread(h, 8, 1, w) != 1 || h[1] != kOWordCount) return 1;
        for (uint32_t i = 0; i < h[0]; i++) {
            char code[5] = {};
            uint16_t wh[2];
            uint32_t len[3];
            Box b[kOWordCount];
            if (fread(code, 4, 1, w) != 1 || fread(wh, 4, 1, w) != 1 || fread(len, 12, 1, w) != 1 || fread(b, sizeof(b), 1, w) != 1) return 1;
            std::vector<uint8_t> d(len[1]), raw(len[0]);
            if (fread(d.data(), len[1], 1, w) != 1 || !inflate(d.data(), len[1], raw.data(), len[0])) return 1;
            if (strcmp(code, lang)) continue;
            memcpy(optionBoxes, b, sizeof(b));
            gPic[kOptionWords].f = 0, gPic[kOptionWords].w = wh[0], gPic[kOptionWords].h = wh[1];
            gPic[kOptionWords].open(raw);
            options.rtl = len[2] != 0, options.wide = wh[0], options.high_ = wh[1], options.box = optionBoxes;
        }
        fclose(w);
        static const struct { int n, cursor, help; unsigned char word[5]; signed char value[5]; } kScreens[5] = {
            {4, 0, kOHPad, {kOPad, kOBright, kOSound, kOBack}, {-1, -1, -1, -1}}, {4, 0, kOHRetry, {kORetry, kOLoad, kOToTitle, kOBack}, {-1, -1, -1, -1}},
            {4, 1, kOHVibra, {kOInvert, kOVibra, kOKnife, kOBack}, {1, 0, 0, -1}}, {2, 0, kOHLevel, {kOBright, kOBack}, {-1, -1}},
            {4, 2, kOHMode, {kOStereo, kOMono, kODolby, kOBack}, {1, 0, 0, -1}}};
        options.screen = atoi(screen);
        const auto& k = kScreens[options.screen];
        options.n = k.n, options.cursor = k.cursor, options.at = (float) k.cursor, options.help = k.help;
        memcpy(options.word, k.word, 5), memcpy(options.value, k.value, 5);
        options.level = 12, options.low = -30, options.high = 50, options.ask = getenv("ASK") ? kOAskToTitle : 0, options.yes = true;
    }
    // SAVED=1, CARD_WORDS=card-words.bin: the list of saved games, over CARD_PICTURE (a raw picture as large as this one)
    static Box cardBoxes[kCWordCount];
    CardList saved = {};
    if (const char* cardWords = getenv("CARD_WORDS")) {
        FILE* w = fopen(cardWords, "rb");
        uint32_t h[2];
        if (!w || fread(magic, 4, 1, w) != 1 || fread(h, 8, 1, w) != 1 || h[1] != kCWordCount) return 1;
        for (uint32_t i = 0; i < h[0]; i++) {
            char code[5] = {};
            uint16_t wh[2];
            uint32_t len[3];
            Box b[kCWordCount];
            if (fread(code, 4, 1, w) != 1 || fread(wh, 4, 1, w) != 1 || fread(len, 12, 1, w) != 1 || fread(b, sizeof(b), 1, w) != 1) return 1;
            std::vector<uint8_t> d(len[1]), raw(len[0]);
            if (fread(d.data(), len[1], 1, w) != 1 || !inflate(d.data(), len[1], raw.data(), len[0])) return 1;
            if (strcmp(code, lang)) continue;
            memcpy(cardBoxes, b, sizeof(b));
            gPic[kCardWords].f = 0, gPic[kCardWords].w = wh[0], gPic[kCardWords].h = wh[1];
            gPic[kCardWords].open(raw);
            saved.rtl = len[2] != 0, saved.wide = wh[0], saved.high = wh[1], saved.box = cardBoxes;
        }
        fclose(w);
        // (state, chapter, section, kind, where, spot, task, level, month, day, hour, minute, threat, own picture, year, saves ...)
        static const Saved kGames[] = {{1, 1, 1, 1, 0, 0, 0, 1, 12, 15, 22, 5, 3, true, 2026, 1, 168, 1, 1500, 0, 1200, 1200}, {1, 1, 1, 1, 0, 2, 14, 1, 12, 15, 23, 5, 4, true, 2026, 2, 918, 1, 14300, 0, 1000, 1200},
            {1, 1, 1, 1, 0, 19, 15, 1, 12, 15, 23, 30, 5, true, 2026, 3, 1591, 1, 18100, 0, 900, 1200}, {1, 1, 1, 2, 0, 17, 16, 1, 12, 16, 0, 5, 5, true, 2026, 4, 1661, 1, 19100, 0, 1200, 1200},
            {1, 1, 2, 1, 0, 17, 16, 1, 12, 16, 1, 40, 5, true, 2026, 5, 1722, 1, 19100, 2, 700, 1200}, {1, 1, 2, 2, 0, 18, 17, 1, 12, 16, 2, 32, 6, true, 2026, 6, 2918, 1, 11500, 0, 976, 1200},
            {0}, {0}, {1, 3, 2, 1, 1, 10, 7, 2, 12, 27, 2, 10, 7, false, 2026, 26, 32910, 2, 214200, 3, 900, 1600, 600, 720},
            {1, 5, 3, 2, 2, 27, 12, 3, 12, 20, 18, 9, 10, false, 2026, 61, 61210, 1, 98000, 0, 1, 2}, {2}, {1, 2, 2, 1, 0, 9, 4, 0, 12, 20, 18, 9, 2, false, 2026, 61, 61210, 1, 98000, 0, 1, 2}};
        const int first = getenv("SAVED") ? atoi(getenv("SAVED")) : 0, chosen = getenv("CHOSEN") ? atoi(getenv("CHOSEN")) : first;
        for (int i = 0; i < 12 && i + first < kSlots; i++) saved.slot[i + first] = kGames[i];
        saved.cursor = chosen, saved.at = (float) chosen, saved.from = cardTop(saved, getenv("FIRST") ? atoi(getenv("FIRST")) : first), saved.last = first + 5;
        saved.over = getenv("OVER") ? atoi(getenv("OVER")) : 0;
        if (FILE* shots = getenv("SHOTS") ? fopen(getenv("SHOTS"), "rb") : nullptr) {  // (640 x 440, RGBA)
            gPic[kShots].f = 6, gPic[kShots].w = 640, gPic[kShots].h = 440;
            gPic[kShots].t.resize(640 * 440 * 4);
            if (fread(gPic[kShots].t.data(), 1, 640 * 440 * 4, shots) != 640 * 440 * 4) return 1;
            fclose(shots);
        }
    }
    // CARD_SCENE=card-scene.bin: the desk behind that list
    if (FILE* w = getenv("CARD_SCENE") ? fopen(getenv("CARD_SCENE"), "rb") : nullptr) {
        uint32_t len;
        if (fread(magic, 4, 1, w) != 1 || fread(&len, 4, 1, w) != 1) return 1;
        std::vector<uint8_t> d(len), raw(1024 * 472 * 2);
        if (fread(d.data(), len, 1, w) != 1 || !inflate(d.data(), len, raw.data(), (unsigned) raw.size())) return 1;
        gPic[kDesk].f = 6, gPic[kDesk].w = 1024, gPic[kDesk].h = 472, gPic[kDesk].t.assign(1024 * 472 * 4, 255);
        for (int y = 0; y < 472; y++)
            for (int x = 0; x < 1024; x++) {
                const uint8_t* q = &raw[(size_t) (y / 4 * 256 + x / 4) * 32 + (y % 4 * 4 + x % 4) * 2];
                const int c = q[0] << 8 | q[1];
                uint8_t* o = &gPic[kDesk].t[((size_t) y * 1024 + x) * 4];
                o[0] = (uint8_t) ((c >> 11) * 255 / 31), o[1] = (uint8_t) ((c >> 5 & 63) * 255 / 63), o[2] = (uint8_t) ((c & 31) * 255 / 31);
            }
        fclose(w);
    }
    // CROSS=1 | 2 (in the case), SHORTCUTS=shortcut-icons.bin or a mod's ui/shortcuts.dat: the shortcut cross
    Cross cross = {};
    if (const char* icons = getenv("SHORTCUTS")) {
        FILE* w = fopen(icons, "rb");
        uint32_t n2 = 0, packed = 0;
        if (!w || fread(magic, 4, 1, w) != 1 || fread(&n2, 4, 1, w) != 1) return 1;
        std::vector<uint16_t> t(n2 * 2);
        if (fread(t.data(), 4, n2, w) != n2 || fread(&packed, 4, 1, w) != 1) return 1;
        std::vector<uint8_t> d(packed), raw(1024 * 256 / 2);
        if (fread(d.data(), packed, 1, w) != 1 || !inflate(d.data(), packed, raw.data(), raw.size())) return 1;
        fclose(w);
        gPic[kIcons].f = 0, gPic[kIcons].w = 1024, gPic[kIcons].h = 256;
        gPic[kIcons].open(raw);
        static const int kItem[8] = {0x25, 0x37, 0x2C, 0x30, 0x2E, 0x2F, 0x01, 0x0E}, kRounds[8] = {10, 6, 5, 30, 4, 0, 3, 1};
        const auto cellOf = [&](int id) { for (uint32_t i = 0; i < n2; i++) if (t[i * 2] == id) return (short) t[i * 2 + 1]; return (short) -1; };
        for (int i = 0; i < 8; i++) cross.place[i].cell = cellOf(kItem[i]), cross.place[i].rounds = (short) kRounds[i];
        cross.shown = 1.0f, cross.assign = atoi(getenv("CROSS")) == 2, cross.chosen = cross.assign ? 5 : 2, cross.item = cellOf(0x2F);
        cross.box = options.box, cross.wide = options.wide, cross.high = options.high_;
    }
    // HUD=ui/hud.dat of a pack, HUD_STATE="life level rounds spare colour item knife ashley touch": the life ring
    Hud hud = {};
    if (FILE* w = getenv("HUD") ? fopen(getenv("HUD"), "rb") : nullptr) {
        uint16_t b[6];
        uint32_t len[2];
        if (fread(magic, 4, 1, w) != 1 || fread(b, 12, 1, w) != 1 || fread(len, 8, 1, w) != 1) return 1;
        std::vector<uint8_t> d(len[1]), raw(len[0]);
        if (fread(d.data(), len[1], 1, w) != 1 || !inflate(d.data(), len[1], raw.data(), len[0])) return 1;
        fclose(w);
        gPic[kHudRing].f = 6, gPic[kHudRing].w = b[4], gPic[kHudRing].h = b[5];
        gPic[kHudRing].open(raw);
        for (int i = 0; i < 4; i++) hud.pic[i] = b[i];
        int item = 0, touch = 0;
        hud.quick = getenv("HUD_QUICK") ? (float) atof(getenv("HUD_QUICK")) : -1.0f, hud.step = getenv("HUD_STEP") ? atoi(getenv("HUD_STEP")) : -1, hud.pair = hud.step >= 0 ? 1.0f : 0.0f;
        sscanf(getenv("HUD_STATE") ? getenv("HUD_STATE") : "1 0 10 72 1 0 1 -1 0", "%f %d %d %d %d %d %d %f %d", &hud.life, &hud.level, &hud.rounds, &hud.spare, &hud.colour, &item, &hud.knife, &hud.ashley, &touch);
        hud.cell = (short) item, hud.touch = touch != 0, hud.shown = 1.0f, hud.flash = hud.knife >= 3 ? 1.0f : 0.0f;
    }
    W = atoi(argv[3]), H = atoi(argv[4]);
    const float t0 = atof(argv[5]), step = atof(argv[6]);
    for (int i = 0; i < atoi(argv[7]); i++) {
        gOut.assign((size_t) W * H * 3, 0.0f);
        Screen s;
        Scene<Screen> scene = {s, 0, 0, 0, 0, 0, getenv("NO_LOGO") == nullptr && !options.box, menu.which ? &menu : nullptr, options.box ? &options : nullptr, saved.box ? &saved : nullptr, cross.shown > 0.0f ? &cross : nullptr, hud.shown > 0.0f ? &hud : nullptr};
        view(&scene.left, &scene.right, &scene.top, &scene.bottom, (float) W / H, 0.0f, 0.0f);
        gK = W / (scene.right - scene.left), gLeft = scene.left, gTop = scene.top;
        gQuads = 0;
        if (saved.box || cross.shown > 0.0f || hud.shown > 0.0f) {
            FILE* back = getenv("CARD_PICTURE") ? fopen(getenv("CARD_PICTURE"), "rb") : nullptr;
            for (size_t k = 0; back && k < gOut.size(); k++) gOut[k] = (float) fgetc(back) / 255.0f;
            if (back) fclose(back);
            if (hud.shown > 0.0f) scene.hud(); else if (cross.shown > 0.0f) scene.cross(); else scene.desk(t0), scene.savedGames(t0);
        } else scene.draw(t0 + step * i);
        char name[512];
        snprintf(name, sizeof(name), "%s%04d.ppm", argv[2], i);
        FILE* o = fopen(name, "wb");
        fprintf(o, "P6\n%d %d\n255\n", W, H);
        for (float v : gOut) fputc((int) (v * 255.0f + 0.5f), o);
        fclose(o);
    }
    printf("%d quads\n", gQuads);
}
