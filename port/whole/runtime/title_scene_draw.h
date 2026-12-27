// The title menu's forest at night as quads (runtime/title_scene.cpp, 26.12.2026): what moves where, without a word about the
// graphics chip, so the PC's preview (port/tools/title_scene_preview.cpp) draws the very same.
//
// Places are pixels of the design: 1440 x 592, y down; the pictures (port/tools/title_forest.cpp, title_scene.py) cover it.
#ifndef RE4_TITLE_SCENE_DRAW_H
#define RE4_TITLE_SCENE_DRAW_H

#include <math.h>

namespace titlescene {

// the pictures of data/title-scene.bin in their order, those made here (kGlow: a soft round light, solid in its middle; kRound: a
// square with round corners, kRing: its rim; re4_title_made) and the menu's words (data/title-words.bin, the language's)
enum { kFar, kFarSoft, kStems, kStemShape, kLeaves, kLeafShape, kGround, kShaft0, kShaft1, kMist, kLogo, kLogoShape, kFilePics, kGlow = kFilePics, kRound, kRing, kWords, kOptionWords, kPics };
// What a quad is drawn with: a mask (its colour the corners', its alpha theirs times the mask's), the far wood (its detail times
// twice its soft light, times the corners' colour), a layer (its colour times the corners', its own shape), a thing in the wood
// (its colour going over into the mist's, the corners' colour, by their alpha; its own shape) or the floor (the same, whole)
enum { kMask, kFarWood, kLayer, kThing, kFloor };
struct Stuff {
    unsigned char kind, pic, second;
};
enum { kSFar, kSStem, kSLeaf, kSGround, kSShaft0, kSShaft1, kSMist, kSGlow, kSLogo, kSStemFar, kSLeafFar, kSRound, kSRing, kSWords, kSOptionWords, kStuffs };
static const Stuff kStuff[kStuffs] = {{kFarWood, kFar, kFarSoft}, {kThing, kStems, kStemShape}, {kThing, kLeaves, kLeafShape}, {kFloor, kGround, 0},
    {kMask, kShaft0, 0}, {kMask, kShaft1, 0}, {kMask, kMist, 0}, {kMask, kGlow, 0}, {kLayer, kLogo, kLogoShape},
    {kMask, kStemShape, 0}, {kMask, kLeafShape, 0},
    {kMask, kRound, 0}, {kMask, kRing, 0}, {kMask, kWords, 0}, {kMask, kOptionWords, 0}};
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

// The way (DevJunior: "va avanzando hacia delante", "aumentar la velocidad", "casi no alcanza hacia delante"): the camera walks down
// an endless path, kPace metres a second. Trees, bushes, grass and the ground are things at their own places in the wood; those that
// pass behind are forgotten, new ones come out of the mist. A place in the wood shows at 893 / its distance pixels a metre from
// the point the way goes to (kAheadX, kAheadY); from kReach metres on the far wood stands as one picture.
const float kPace = 0.85f, kReach = 25.0f, kEye = 1.45f, kLens = 893.0f;
// Deep in the mist, from kPale metres on, a thing is nothing but its shape in the mist's colour, and that shape comes out of
// nothing over kPale .. kReach (DevJunior: "se ve feo como van apareciendo los árboles"): some twelve seconds of walking.
const float kPale = 14.0f;
// How much of the moon's light is left ("hazlo más de noche"): of the mist and the far wood, and what the dark takes of all of it.
const float kMoon = 0.56f, kDark = 0.22f;
const float kAheadX = 803.0f, kAheadY = 374.0f;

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

// the texel (x, y) of 64 x 64 of a picture made here; the square's corners are round by 26 texels, its rim 3 wide
inline unsigned char re4_title_made(int pic, int x, int y)
{
    if (pic == kGlow) {
        return re4_title_glow(x, y);
    }
    const float ax = size((float) x - 31.5f) - 5.0f, ay = size((float) y - 31.5f) - 5.0f;
    const float px = ax > 0.0f ? ax : 0.0f, py = ay > 0.0f ? ay : 0.0f, d = 26.0f - sqrtf(px * px + py * py);  // from the edge inwards
    return (unsigned char) (clamp01(pic == kRound ? d + 0.5f : (d < 1.5f ? d + 0.5f : 3.5f - d)) * 255.0f + 0.5f);
}

// The title's own menu (DevJunior, 27.12.2026, with a picture: a panel under the lettering, the chosen row in gold; port/tools/
// title_words.py has the words). What the game's menu is, runtime/title_menu.cpp says.
enum { kNew, kCoop, kAda, kMercs, kLoad, kMods, kOptions, kExit, kBerserker, kPro, kNormal, kEasy, kBadge, kLevel, kBy, kWordCount };
struct Box {
    unsigned short x, y, w, h;
};
struct Menu {
    int which;                // 0 none, 1 the main menu, 2 the difficulty
    int n;                    // its rows, as they are seen
    unsigned char word[9];    // what each says
    int cursor;               // the chosen one
    float at;                 // where the light over it is on its way there
    bool news;                // "new" beside the mods
    bool rtl;                 // from right to left
    float wide, high;         // the words' picture, texels
    const Box* box;           // their places in it
};
// where a row lies: its middle's height and the rows' distance; the panel's edges
struct MenuPlace {
    float x0, x1, y0, y1, first, step;
};
inline MenuPlace place(const Menu& m, float mid)
{
    const float head = m.which == 2 ? 34.0f : 0.0f, room = 512.0f - 226.0f - 22.0f - head, step = room / (float) m.n < 41.0f ? room / (float) m.n : 41.0f;
    const MenuPlace p = {mid - 192.0f, mid + 192.0f, 226.0f, 226.0f + 22.0f + head + step * (float) m.n, 226.0f + 11.0f + head + step * 0.5f, step};
    return p;
}

// The options in the same look (DevJunior, 27.12.2026: "mejorar la interfaz", "que más o menos todas siguieran ese formato"),
// from the title and over the paused game; what they are, runtime/options_menu.cpp says. The words: data/option-words.bin
enum { kOOptions, kORetryLoad, kORetry, kOLoad, kOPad, kOBright, kOSound, kOBack, kOToTitle, kOInvert, kOVibra, kOKnife, kOYes, kONo, kOType1,
       kOType2, kOStereo, kOMono, kODolby, kOMinus, kOPlus, kODigit, kOHelp = kODigit + 10, kOHRetryLoad = kOHelp, kOHPad, kOHBright, kOHSound,
       kOHBack, kOHRetry, kOHLoad, kOHToTitle, kOHInvert, kOHVibra, kOHKnife, kOHLevel, kOHMode, kOAskRetry, kOAskToTitle, kOWordCount };
enum { kTopScreen, kRetryScreen, kPadScreen, kBrightScreen, kSoundScreen };
struct Options {
    int screen;
    int n;                    // its rows, as they are seen
    unsigned char word[5];    // what each says
    signed char value[5];     // of the controller's rows: 0 the left choice, 1 the right one; of the sound's: 1 in use; else -1
    int cursor;               // the chosen one
    float at;                 // where the light over it is on its way there
    int help;                 // the line below
    int level, low, high;     // the brightness and its ends
    int ask;                  // the question before "yes" and "no", 0 none
    bool yes;                 // "yes" is chosen
    bool rtl;
    float wide, high_;        // the words' picture, texels
    const Box* box;
};
inline MenuPlace place(const Options& o, float mid)
{
    const float step = 44.0f, first = 128.0f + 74.0f + step * 0.5f, rows = o.ask ? 3.2f : o.screen == kBrightScreen ? 3.2f : (float) o.n;
    const MenuPlace p = {mid - 300.0f, mid + 300.0f, 128.0f, 128.0f + 74.0f + step * rows + 14.0f, first, step};
    return p;
}
// the middle of row i (or between two); the brightness' first is higher
inline float rowAt(const Options& o, const MenuPlace& p, float i)
{
    return o.screen == kBrightScreen ? p.first + p.step * (0.55f + 1.65f * i) : p.first + p.step * i;
}
// the two answers' and the two choices' middles, from the panel's middle, and their half width
const float kAnswer = 95.0f, kAnswerWide = 78.0f, kChoice0 = 92.0f, kChoice1 = 214.0f, kChoiceWide = 56.0f, kScale = 262.0f;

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

// Sink: void quad(int stuff, int blend, const Corner c[4]), the corners round the quad; void owner(int what): whose the quads
// after it are (kWho). At 60 pictures a second the app draws one between two of the game's, each draw halfway between its places:
// it finds a draw's place before by its owner, and corner by corner. So an owner has the same quads in the same order for as
// long as it is there, also those outside the screen (DevJunior: "Es normal que los árboles parpadeen?": taken by their count
// alone, a tree of one picture was paired with another one's of the next, and stood between the two for a sixtieth second).
enum { kWhoBack = 1, kWhoFloor, kWhoMist, kWhoLow, kWhoFront, kWhoShaft, kWhoStrip, kWhoMotes, kWhoFalling, kWhoRim, kWhoLogo, kWhoGlint, kWhoCover, kWhoMenu, kWhoOptions, kWhoCard };
inline int who(int what, int n = 0) { return what << 20 | (n & 0xFFFFF); }
template <class Sink>
struct Scene {
    Sink& to;
    float left, right, top, bottom;  // what the screen shows of the design
    float gone;                      // metres walked
    bool lettered;                   // with our lettering (false: the disc's own stands there)
    const Menu* menu;                // the title's own menu; 0: the game draws its own
    const Options* options;          // the options, 0: not open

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

    // the mist's colour at a place of the picture: dim blue, bright where the path leads (title_forest.cpp mist, tone)
    static Rgba haze(float x, float y, float how)
    {
        const float dx = (x - kAheadX) / kLens, dy = (y - 350.0f) / kLens, d = sqrtf(dx * dx + dy * dy);
        const float near = 0.55f * expf(-d / 0.10f), wide = 0.42f * expf(-d / 0.34f), up = 1.0f - 0.55f * clamp01((0.10f - dy) / 0.55f);
        const float in[3] = {0.0030f * up + 0.030f * wide + 0.090f * near, 0.0105f * up + 0.115f * wide + 0.220f * near, 0.0270f * up + 0.240f * wide + 0.360f * near};
        float out[3];
        for (int i = 0; i < 3; i++) {
            const float v = in[i] * 1.22f * 2.15f;
            out[i] = kMoon * powf(v / (1.0f + v * 0.55f), 0.588f);
        }
        const Rgba c = {out[0], out[1], out[2], how};
        return c;
    }
    // how much of it lies before something z metres away; all of it from kPale on
    static float thick(float z)
    {
        const float f = 1.0f - expf(-0.062f * (z > 1.5f ? z - 1.5f : 0.0f)), end = clamp01((z - 6.0f) / (kPale - 6.0f));
        return f + (1.0f - f) * end * end * (3.0f - 2.0f * end);
    }
    // the path winds: where its middle lies at a place of the way
    static float bend(float way) { return 0.85f * wave(way / 61.0f) + 0.45f * wave(way / 27.0f + 0.3f); }

    // A thing with its feet at (x, `way`), `low` metres over the ground, w x h metres, its picture's part (u0, v0) to (u1, v1);
    // `give`: how far its top goes with the wind, in metres
    void thing(bool pale, int stuff, float x, float way, float low, float w, float h, float u0, float v0, float u1, float v1, float give, float t)
    {
        const float z = way - gone, k = kLens / z, mid = kAheadX + (x + bend(way) - bend(gone)) * k;
        float x0 = mid - w * 0.5f * k, x1 = mid + w * 0.5f * k, y1 = kAheadY + (kEye - low) * k, y0 = y1 - h * k;
        // beside the screen: it waits at its edge (its owner's quads stay the same, and none of them rushes)
        const float dx = x1 < left - 60.0f ? left - 60.0f - x1 : x0 > right + 60.0f ? right + 60.0f - x0 : 0.0f;
        const float dy = y1 < -60.0f ? -60.0f - y1 : y0 > kHigh + 60.0f ? kHigh + 60.0f - y0 : 0.0f;
        x0 += dx, x1 += dx, y0 += dy, y1 += dy;
        const float lean = give * k * wind(x * 90.0f + way * 40.0f, low * 200.0f, t);
        float f = thick(z);
        if (pale) {  // (its shape alone, thinner the farther)
            const float come = clamp01((kReach - z) / (kReach - kPale));
            f = come * come * (3.0f - 2.0f * come);
            stuff = stuff == kSStem ? kSStemFar : kSLeafFar;
        }
        const Corner c[4] = {{x0 + lean, y0, u0, v0, haze(x0, y0, f)}, {x1 + lean, y0, u1, v0, haze(x1, y0, f)},
                             {x1, y1, u1, v1, haze(x1, y1, f)}, {x0, y1, u0, v1, haze(x0, y1, f)}};
        to.quad(stuff, kOver, c);
    }

    // The ground: rows across the way, narrow ones near, each with the path's picture in its middle and more of its sides beyond
    void floor()
    {
        to.owner(who(kWhoFloor));
        static const float kAt[9] = {-26.0f, -11.2f, -7.6f, -4.0f, 0.0f, 4.0f, 7.6f, 11.2f, 26.0f}, kU[9] = {0.30f, 0.0f, 0.45f, 0.0f, 0.5f, 1.0f, 0.55f, 1.0f, 0.70f};
        float z = kReach + 1.0f;
        for (int j = 0; j < 30; j++) {
            const float near = z * 0.905f;
            const float za = z, zb = near;
            z = near;
            const float ya = kAheadY + kEye * kLens / za, yb = kAheadY + kEye * kLens / zb;
            if (ya > kHigh + 4.0f) {
                break;
            }
            const float turns = floorf(gone / 12.0f), va = (gone + za) / 12.0f - turns, vb = (gone + zb) / 12.0f - turns;
            const float ba = bend(gone + za) - bend(gone), bb = bend(gone + zb) - bend(gone), fa = thick(za), fb = thick(zb);
            for (int i = 0; i < 8; i++) {
                const float x0 = kAheadX + (kAt[i] + ba) * kLens / za, x1 = kAheadX + (kAt[i + 1] + ba) * kLens / za;
                const float x2 = kAheadX + (kAt[i + 1] + bb) * kLens / zb, x3 = kAheadX + (kAt[i] + bb) * kLens / zb;
                const Corner c[4] = {{x0, ya, kU[i], va, haze(x0, ya, fa)}, {x1, ya, kU[i + 1], va, haze(x1, ya, fa)},
                                     {x2, yb, kU[i + 1], vb, haze(x2, yb, fb)}, {x3, yb, kU[i], vb, haze(x3, yb, fb)}};
                to.quad(kSGround, kOver, c);
            }
        }
    }

    // what stands in the half metre number `n` of the way, the same whenever one comes there
    void strip(int n, float t)
    {
        const unsigned s = (unsigned) n * 97u;
        const float way = 0.5f * (float) n;
        const bool pale = way + 0.25f - gone > kPale;  // (all of it at once)
        to.owner(who(kWhoStrip, n));
        for (int leaves = 0; leaves < 2; leaves++) {  // the trees: their stems, then their leaves
            for (unsigned j = 0; j < 3; j++) {
                const float side = dice(s + j * 11 + 1) < 0.5f ? -1.0f : 1.0f, a = dice(s + j * 11 + 2), big = 0.85f + 0.45f * dice(s + j * 11 + 3);
                const float x = side * (1.95f + 13.0f * a * sqrtf(a)), at = way + 0.5f * dice(s + j * 11 + 4);
                const int kind = (int) (dice(s + j * 11 + 5) * 3.999f);
                const bool turned = dice(s + j * 11 + 6) < 0.5f;
                if (!leaves) {
                    const float u0 = 0.25f * (float) (kind + (turned ? 1 : 0)), u1 = 0.25f * (float) (kind + (turned ? 0 : 1));
                    thing(pale, kSStem, x, at, -0.06f, big, 4.0f * big, u0, 0.0f, u1, 1.0f, 0.004f, t);
                    continue;
                }
                for (int k = 0; k < 2; k++) {
                    const float cu = 0.5f * (float) ((kind + k) & 1), w = (4.4f + 1.3f * dice(s + j * 11 + 7)) * big, c0 = cu + (turned ? 0.5f : 0.0f), c1 = cu + (turned ? 0.0f : 0.5f);
                    thing(pale, kSLeaf, x + (k ? 0.5f * side : 0.0f), at - 0.02f * (float) (k + 1), (k ? 5.6f : 2.9f) * big, w, w, c0, 0.0f, c1, 0.5f, 0.05f, t);
                }
            }
        }
        for (unsigned j = 0; j < 2; j++) {  // bushes, a fern
            const float a = dice(s + j * 7 + 40), side = j ? 1.0f : -1.0f, big = 0.95f + 0.75f * dice(s + j * 7 + 41), at = way + 0.5f * dice(s + j * 7 + 42);
            const float u = dice(s + j * 7 + 43) < 0.5f ? 0.0f : 0.5f, x = side * (1.75f + 0.45f * big + 9.0f * a * a);
            if (dice(s + j * 7 + 44) < 0.86f) thing(pale, kSLeaf, x, at, -0.10f, 2.0f * big, big, u, 0.5f, u + 0.5f, 0.75f, 0.035f, t);
            if (dice(s + j * 7 + 45) < 0.40f) thing(pale, kSLeaf, side * (1.45f + 4.0f * a), at - 0.1f, -0.06f, 1.7f, 0.85f, 0.0f, 0.75f, 0.5f, 1.0f, 0.012f, t);
        }
        for (unsigned j = 0; j < 4; j++) {  // grass, thickest along the path
            const float a = dice(s + j * 5 + 70), side = (j & 1) ? 1.0f : -1.0f, big = 0.65f + 0.60f * dice(s + j * 5 + 71);
            thing(pale, kSLeaf, side * (1.10f + 0.55f * big + 7.0f * a * a), way + 0.125f * (float) j, -0.05f, 2.0f * big, big, 0.5f, 0.75f, 1.0f, 1.0f, 0.045f, t);
        }
    }

    // The moonlight in the mist, pattern p of two that take turns, brighter and dimmer as leaves pass above
    void shafts(int owner, int p, float strength, float dx, float t)
    {
        to.owner(owner);
        {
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
                    const Rgba c = {0.150f, 0.400f, 0.660f, strength * leaves * (0.38f + 0.62f * turn)};
                    q[k].c = c;
                }
                to.quad(kSShaft0 + p, kAdd, q);
            }
        }
    }

    // a band of mist round the height y, s its half height, drifting; thickest where the path goes away
    void mist(int owner, float y, float s, float shift, float wide, Rgba c)
    {
        to.owner(owner);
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
                    q[k].c.a = c.a * expf(-b * b) * expf(-off * off);
                }
                to.quad(kSMist, kOver, q);
            }
        }
    }

    // the low mist and the second light, near the camera
    void veil(int place, float part, float sway, float t)
    {
        const Rgba low = {0.085f * kMoon, 0.200f * kMoon, 0.330f * kMoon, 0.26f * part};
        mist(who(kWhoLow, place), 452.0f, 52.0f, -whole(t / 120.0f), 560.0f, low);
        shafts(who(kWhoShaft, place), 1, 0.65f * kMoon * part, sway * 2.0f, t + 40.0f);
    }

    // The lettering in the upper part, a glint of the moon going over it now and then
    void lettering(float t)
    {
        const float wide = (right - left) * 0.60f, w = menu ? 432.0f : wide < 770.0f ? wide : 770.0f, h = w * 0.25f;
        const float x0 = (left + right) * 0.5f - w * 0.5f, y0 = (menu ? 142.0f : 196.0f) - h * 0.5f;
        const Rgba one = {1.0f, 1.0f, 1.0f, 1.0f};
        to.owner(who(kWhoLogo));
        rect(kSLogo, kOver, x0, y0, x0 + w, y0 + h, 0.0f, 0.0f, 1.0f, 1.0f, one, one);
        const float at = whole(t / 11.0f) * 3.2f - 0.4f;  // (over it in a third of the time)
        if (at > 1.4f) {
            return;
        }
        to.owner(who(kWhoGlint));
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

    // a picture with round corners of `c` over a rectangle, its colours from the left to the right
    void rounded(int stuff, int blend, float x0, float y0, float x1, float y1, float c, Rgba a, Rgba b)
    {
        const float x[4] = {x0, x0 + c, x1 - c, x1}, y[4] = {y0, y0 + c, y1 - c, y1}, k[4] = {0.0f, 0.5f, 0.5f, 1.0f};
        for (int j = 0; j < 3; j++) {
            for (int i = 0; i < 3; i++) {
                Corner q[4];
                for (int n = 0; n < 4; n++) {
                    const int u = i + (n == 1 || n == 2), v = j + (n >= 2);
                    const float f = (x[u] - x0) / (x1 - x0);
                    const Rgba m = {a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, a.a + (b.a - a.a) * f};
                    const Corner p = {x[u], y[v], k[u], k[v], m};
                    q[n] = p;
                }
                to.quad(stuff, blend, q);
            }
        }
    }

    // a word of the menu, its line's middle at y, from x on (`end`: up to x); at most `most` wide
    float word(int which, float x, float y, bool end, float most, Rgba c)
    {
        const Box& b = menu->box[which];
        const float k = 0.46f, w = (float) b.w * k, f = w > most ? most / w : 1.0f, x0 = end ? x - w * f : x, h = (float) b.h * k * f;
        const float u0 = (float) b.x / menu->wide, u1 = (float) (b.x + b.w) / menu->wide, v0 = (float) b.y / menu->high, v1 = (float) (b.y + b.h) / menu->high;
        // (the baseline lies at 0.72 of the box, a capital is 0.44 of it high: its middle at 0.50)
        rect(kSWords, kOver, x0, y - h * 0.50f, x0 + w * f, y + h * 0.50f, u0, v0, u1, v1, c, c);
        return w * f;
    }

    // one of the options' words: from x on, up to it (`where` 1) or round it (0)
    float option(int which, float x, float y, int where, float most, Rgba c)
    {
        const Box& b = options->box[which];
        const float k = which < kOHelp ? 0.46f : 0.58f, w = (float) b.w * k, f = w > most ? most / w : 1.0f, x0 = where < 0 ? x : where > 0 ? x - w * f : x - w * f * 0.5f, h = (float) b.h * k * f;
        const float u0 = (float) b.x / options->wide, u1 = (float) (b.x + b.w) / options->wide, v0 = (float) b.y / options->high_, v1 = (float) (b.y + b.h) / options->high_;
        rect(kSOptionWords, kOver, x0, y - h * 0.50f, x0 + w * f, y + h * 0.50f, u0, v0, u1, v1, c, c);
        return w * f;
    }
    // the dark glass with its thin rim
    void glass(float x0, float y0, float x1, float y1, float dark)
    {
        const Rgba dark0 = {0.030f, 0.050f, 0.075f, dark}, dark1 = {0.045f, 0.080f, 0.125f, dark - 0.12f}, rim0 = {0.55f, 0.68f, 0.80f, 0.34f}, rim1 = {0.55f, 0.68f, 0.80f, 0.20f};
        rounded(kSRound, kOver, x0, y0, x1, y1, 13.0f, dark0, dark1);
        rounded(kSRing, kOver, x0, y0, x1, y1, 13.0f, rim0, rim1);
    }
    // a choice: in gold when it is the one, brighter under the cursor
    void choice(int which, float x, float y, float half, bool on, bool here)
    {
        const Rgba gold = {0.93f, 0.74f, 0.41f, 1.0f}, light = {0.88f, 0.91f, 0.93f, 0.90f}, quiet = {0.66f, 0.72f, 0.77f, 0.55f};
        const Rgba back = {gold.r, gold.g, gold.b, on ? (here ? 0.34f : 0.15f) : 0.0f}, line = {on ? gold.r : 0.55f, on ? gold.g : 0.68f, on ? gold.b : 0.80f, on ? (here ? 0.95f : 0.60f) : 0.22f};
        rounded(kSRound, kOver, x - half, y - 14.0f, x + half, y + 14.0f, 9.0f, back, back);
        rounded(kSRing, kOver, x - half, y - 14.0f, x + half, y + 14.0f, 9.0f, line, line);
        option(which, x, y, 0, half * 2.0f - 14.0f, on ? (here ? gold : light) : quiet);
    }

    void optionsPanel(float t)
    {
        const Options& o = *options;
        const float mid = (left + right) * 0.5f, way = o.rtl ? -1.0f : 1.0f;
        const MenuPlace p = place(o, mid);
        const Rgba gold = {0.93f, 0.74f, 0.41f, 1.0f}, light = {0.88f, 0.91f, 0.93f, 0.94f}, quiet = {0.66f, 0.72f, 0.77f, 0.92f}, none = {gold.r, gold.g, gold.b, 0.0f};
        const float a = p.x0 + 16.0f, b = p.x1 - 16.0f, start = o.rtl ? b : a, breath = 0.86f + 0.14f * wave(t / 3.2f);
        const int from = o.rtl ? 1 : -1;
        to.owner(who(kWhoOptions, o.screen * 64 + o.n * 2 + (o.ask ? 1 : 0)));
        glass(p.x0, p.y0, p.x1, p.y1, 0.80f);
        static const unsigned char kHead[5] = {kOOptions, kORetryLoad, kOPad, kOBright, kOSound};
        option(kHead[o.screen], start + way * 14.0f, p.y0 + 34.0f, from, 500.0f, gold);
        const Rgba lineIn = {gold.r, gold.g, gold.b, 0.75f};
        for (int i = 0; i < 2; i++) {  // the line below the heading fades out
            const float x0 = i ? mid : a + 14.0f, x1 = i ? b - 14.0f : mid;
            const float f0 = (x0 - a) / (b - a), f1 = (x1 - a) / (b - a);
            const Rgba c0 = {gold.r, gold.g, gold.b, lineIn.a * (o.rtl ? f0 : 1.0f - f0)}, c1 = {gold.r, gold.g, gold.b, lineIn.a * (o.rtl ? f1 : 1.0f - f1)};
            const Corner q[4] = {{x0, p.y0 + 58.0f, 0.5f, 0.5f, c0}, {x1, p.y0 + 58.0f, 0.5f, 0.5f, c1}, {x1, p.y0 + 59.5f, 0.5f, 0.5f, c1}, {x0, p.y0 + 59.5f, 0.5f, 0.5f, c0}};
            to.quad(kSGlow, kOver, q);
        }
        if (o.ask) {
            option(o.ask, mid, p.first + 16.0f, 0, 540.0f, light);
            const float y = p.first + p.step * 1.75f;
            choice(kOYes, mid - way * kAnswer, y, kAnswerWide, o.yes, true);
            choice(kONo, mid + way * kAnswer, y, kAnswerWide, !o.yes, true);
            return;
        }
        // the light over the chosen row
        const bool bright = o.screen == kBrightScreen;
        const float y = rowAt(o, p, o.at), half = bright ? 18.0f + 24.0f * clamp01(1.0f - o.at) : 18.0f;
        const Rgba in = {gold.r, gold.g, gold.b, 0.26f * breath}, out = {gold.r, gold.g, gold.b, 0.05f}, edge = {gold.r, gold.g, gold.b, 0.90f * breath}, thin = {gold.r, gold.g, gold.b, 0.26f};
        rounded(kSRound, kOver, a, y - half, b, y + half, 6.0f, o.rtl ? out : in, o.rtl ? in : out);
        rounded(kSRing, kOver, a, y - half, b, y + half, 6.0f, o.rtl ? thin : edge, o.rtl ? edge : thin);
        const float bar = o.rtl ? b - 3.0f : a;
        flat(kOver, bar, y - half + 2.0f, bar + 3.0f, y + half - 2.0f, gold, gold);
        for (int i = 0; i < o.n; i++) {
            const float near = clamp01(1.0f - size((float) i - o.at)), yi = rowAt(o, p, (float) i);
            const Rgba c = {light.r + (gold.r - light.r) * near, light.g + (gold.g - light.g) * near, light.b + (gold.b - light.b) * near, light.a};
            if (bright && i == 0) {
                // steps from black to white, so the darkest ones tell where the picture drowns
                for (int k = 0; k < 16; k++) {
                    const float x0 = mid - kScale + kScale * 2.0f * (float) k / 16.0f, v = (float) k / 15.0f;
                    const Rgba grey = {v, v, v, 1.0f};
                    flat(kOver, x0, yi - 4.0f, x0 + kScale / 8.0f, yi + 26.0f, grey, grey);
                }
                const float x = mid - kScale + kScale * 2.0f * (float) (o.level - o.low) / (float) (o.high - o.low);
                const Rgba black = {0.0f, 0.0f, 0.0f, 0.80f};
                flat(kOver, x - 3.5f, yi - 9.0f, x + 3.5f, yi + 31.0f, black, black);
                flat(kOver, x - 2.0f, yi - 9.0f, x + 2.0f, yi + 31.0f, gold, gold);
                // the level: a sign and two figures
                const int v = o.level < 0 ? -o.level : o.level;
                const float n = x < mid - kScale + 24.0f ? mid - kScale + 24.0f : x > mid + kScale - 24.0f ? mid + kScale - 24.0f : x;
                option(o.level < 0 ? kOMinus : kOPlus, n - 14.0f, yi - 23.0f, 0, 40.0f, o.level ? c : none);
                option(kODigit + v / 10 % 10, n + (v > 9 ? 0.0f : -100.0f), yi - 23.0f, 0, 40.0f, v > 9 ? c : none);
                option(kODigit + v % 10, n + (v > 9 ? 14.0f : 0.0f), yi - 23.0f, 0, 40.0f, c);
                continue;
            }
            option(o.word[i], start + way * (18.0f + 8.0f * near), yi, from, o.screen == kPadScreen ? 300.0f : 500.0f, c);
            if (o.screen == kPadScreen && o.value[i] >= 0) {
                const bool knife = o.word[i] == kOKnife;
                choice(knife ? kOType1 : kOYes, mid + way * kChoice0, yi, kChoiceWide, o.value[i] == 0, near > 0.5f);
                choice(knife ? kOType2 : kONo, mid + way * kChoice1, yi, kChoiceWide, o.value[i] == 1, near > 0.5f);
            }
            if (o.screen == kSoundScreen && o.value[i] >= 0) {
                const float x = o.rtl ? a + 24.0f : b - 24.0f;
                const Rgba rim = {gold.r, gold.g, gold.b, o.value[i] ? 0.95f : 0.35f};
                rect(kSRing, kOver, x - 9.0f, yi - 9.0f, x + 9.0f, yi + 9.0f, 0.0f, 0.0f, 1.0f, 1.0f, rim, rim);
                rect(kSRound, kOver, x - 4.5f, yi - 4.5f, x + 4.5f, yi + 4.5f, 0.0f, 0.0f, 1.0f, 1.0f, o.value[i] ? gold : none, o.value[i] ? gold : none);
            }
        }
        to.owner(who(kWhoOptions, 0x10000 + o.help));
        option(o.help, start + way * 14.0f, p.y1 + 22.0f, from, 560.0f, quiet);
    }

    // the options over the game's picture, `shown` of the way in
    void over(float t, float shown)
    {
        const Rgba dark = {0.004f, 0.012f, 0.026f, 0.66f * clamp01(shown)};
        to.owner(who(kWhoBack));
        flat(kOver, left, top, right, bottom, dark, dark);
        if (options) optionsPanel(t);
    }

    void panel(float t)
    {
        const Menu& m = *menu;
        const float mid = (left + right) * 0.5f;
        const MenuPlace p = place(m, mid);
        const Rgba gold = {0.93f, 0.74f, 0.41f, 1.0f}, light = {0.88f, 0.91f, 0.93f, 0.94f}, quiet = {0.66f, 0.72f, 0.77f, 0.85f};
        // one owner a menu: its quads stay the same while it is there
        to.owner(who(kWhoMenu, m.which * 64 + m.n * 2 + (m.news ? 1 : 0)));
        word(kBy, m.rtl ? p.x1 - 6.0f : p.x0 + 6.0f, 207.0f, m.rtl, 370.0f, quiet);
        const Rgba dark0 = {0.030f, 0.050f, 0.075f, 0.70f}, dark1 = {0.045f, 0.080f, 0.125f, 0.58f}, rim0 = {0.55f, 0.68f, 0.80f, 0.34f}, rim1 = {0.55f, 0.68f, 0.80f, 0.20f};
        rounded(kSRound, kOver, p.x0, p.y0, p.x1, p.y1, 13.0f, dark0, dark1);
        rounded(kSRing, kOver, p.x0, p.y0, p.x1, p.y1, 13.0f, rim0, rim1);
        if (m.which == 2) {
            word(kLevel, m.rtl ? p.x1 - 24.0f : p.x0 + 24.0f, p.y0 + 26.0f, m.rtl, 330.0f, quiet);
        }
        // the light over the chosen row
        const float y = p.first + p.step * m.at, half = p.step * 0.44f < 17.0f ? p.step * 0.44f : 17.0f, a = p.x0 + 13.0f, b = p.x1 - 13.0f, breath = 0.86f + 0.14f * wave(t / 3.2f);
        const Rgba in = {gold.r, gold.g, gold.b, 0.30f * breath}, out = {gold.r, gold.g, gold.b, 0.07f}, edge = {gold.r, gold.g, gold.b, 0.92f * breath}, thin = {gold.r, gold.g, gold.b, 0.30f};
        rounded(kSRound, kOver, a, y - half, b, y + half, 6.0f, m.rtl ? out : in, m.rtl ? in : out);
        rounded(kSRing, kOver, a, y - half, b, y + half, 6.0f, m.rtl ? thin : edge, m.rtl ? edge : thin);
        const Rgba glow = {gold.r, gold.g, gold.b, 0.20f * breath};
        rect(kSGlow, kAdd, m.rtl ? b - 170.0f : a - 30.0f, y - half * 1.9f, m.rtl ? b + 30.0f : a + 170.0f, y + half * 1.9f, 0.0f, 0.0f, 1.0f, 1.0f, glow, glow);
        const float bar = m.rtl ? b - 3.0f : a;
        flat(kOver, bar, y - half + 2.0f, bar + 3.0f, y + half - 2.0f, gold, gold);
        // the words; the chosen one steps aside for its dash
        for (int i = 0; i < m.n; i++) {
            const float near = clamp01(1.0f - size((float) i - m.at)), step = 12.0f + 18.0f * near, yi = p.first + p.step * (float) i;
            const Rgba c = {light.r + (gold.r - light.r) * near, light.g + (gold.g - light.g) * near, light.b + (gold.b - light.b) * near, light.a};
            word(m.word[i], m.rtl ? b - step : a + step, yi, m.rtl, 300.0f, c);
            if (m.news && m.word[i] == kMods) {
                const float w = (float) m.box[kBadge].w * 0.46f + 32.0f, x1 = m.rtl ? a + 10.0f + w : b - 10.0f, x0 = x1 - w;
                const Rgba back = {gold.r, gold.g, gold.b, 0.16f}, line = {gold.r, gold.g, gold.b, 0.75f};
                rounded(kSRound, kOver, x0, yi - 10.0f, x1, yi + 10.0f, 9.0f, back, back);
                rounded(kSRing, kOver, x0, yi - 10.0f, x1, yi + 10.0f, 9.0f, line, line);
                const float dot = m.rtl ? x1 - 13.0f : x0 + 13.0f;
                rect(kSRound, kOver, dot - 3.5f, yi - 3.5f, dot + 3.5f, yi + 3.5f, 0.0f, 0.0f, 1.0f, 1.0f, gold, gold);
                word(kBadge, m.rtl ? dot - 8.0f : dot + 8.0f, yi, m.rtl, w - 26.0f, gold);
            }
        }
        const float dash = m.rtl ? b - 23.0f : a + 11.0f;
        flat(kOver, dash, y - 1.0f, dash + 12.0f, y + 1.0f, gold, gold);
    }

    // the scene `t` seconds on
    void draw(float t)
    {
        const Rgba black = {0.0f, 0.0f, 0.0f, 1.0f}, front = {0.060f * kMoon, 0.145f * kMoon, 0.245f * kMoon, 0.20f}, night = {0.0f, 0.004f, 0.016f, kDark};
        to.owner(who(kWhoBack));
        flat(kOver, left, top, right, bottom, black, black);
        gone = kPace * t;
        const float sway = 5.0f * wave(t / 23.0f);
        const Rgba moon = {kMoon, kMoon, kMoon, 1.0f}, haze1 = {0.115f * kMoon, 0.265f * kMoon, 0.420f * kMoon, 0.30f};
        rect(kSFar, kOver, -14.0f + sway, -8.0f, kWide + 14.0f + sway, 600.0f, 0.0f, 0.0f, 1.0f, 1.0f, moon, moon);
        floor();
        mist(who(kWhoMist), 390.0f, 44.0f, whole(t / 95.0f), 520.0f, haze1);
        // from the farthest to the nearest; the light in the mist lies between them
        const int first = (int) ((gone + kReach) * 2.0f), last = (int) ((gone + 0.85f) * 2.0f) + 1;
        const int far = (int) ((gone + 9.0f) * 2.0f), near = (int) ((gone + 3.6f) * 2.0f);
        const float farPart = whole((gone + 9.0f) * 2.0f), nearPart = whole((gone + 3.6f) * 2.0f);
        for (int n = first; n >= last; n--) {
            // what passes a layer of light comes out of it bit by bit: a part of the light before it, the rest behind
            if (n == far) shafts(who(kWhoShaft, 4 * n), 0, 1.25f * kMoon * farPart, sway, t);
            if (n == near) veil(4 * n + 2, nearPart, sway, t);
            strip(n, t);
            if (n == far) shafts(who(kWhoShaft, 4 * n + 1), 0, 1.25f * kMoon * (1.0f - farPart), sway, t);
            if (n == near) veil(4 * n + 3, 1.0f - nearPart, sway, t);
        }
        // motes, brighter where the light falls
        to.owner(who(kWhoMotes));
        for (unsigned i = 0; i < 54; i++) {
            const float speed = 0.6f + 0.9f * dice(i * 5 + 1), z = whole(dice(i * 5 + 2) + t * speed / 34.0f), ph = dice(i * 5 + 3);
            const float x = 340.0f + 960.0f * (dice(i * 5 + 4) + 0.02f * wave(t * speed / 13.0f + ph)), y = kHigh * (0.95f - 0.85f * z);
            const float r = 1.5f + 2.3f * dice(i * 5 + 5), off = (x - 830.0f) / 330.0f;
            const float a = 0.75f * sinf(3.14159f * z) * (0.55f + 0.45f * wave(t * speed / 4.3f + ph)) * (0.25f + 0.75f * expf(-off * off));
            const Rgba c = {0.40f, 0.62f, 0.78f, clamp01(a)};
            rect(kSGlow, kAdd, x - r, y - r, x + r, y + r, 0.2f, 0.2f, 0.8f, 0.8f, c, c);
        }
        // leaves coming down, turning
        to.owner(who(kWhoFalling));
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
        mist(who(kWhoFront), 560.0f, 60.0f, whole(t / 80.0f + 0.4f), 700.0f, front);
        to.owner(who(kWhoRim));
        flat(kOver, left, 0.0f, right, kHigh, night, night);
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
        if (menu) panel(t);
        if (options) optionsPanel(t);
        to.owner(who(kWhoCover));
        if (top < 0.0f) flat(kOver, left, top, right, 0.0f, black, black);
        if (bottom > kHigh) flat(kOver, left, kHigh, right, bottom, black, black);
    }
};

}  // namespace titlescene

#endif
