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
enum { kFar, kFarSoft, kStems, kStemShape, kLeaves, kLeafShape, kGround, kShaft0, kShaft1, kMist, kLogo, kLogoShape, kFilePics, kGlow = kFilePics, kRound, kRing, kWords, kOptionWords, kCardWords, kShots, kIcons, kDesk, kHudRing, kPics };
// What a quad is drawn with: a mask (its colour the corners', its alpha theirs times the mask's), the far wood (its detail times
// twice its soft light, times the corners' colour), a layer (its colour times the corners', its own shape), a thing in the wood
// (its colour going over into the mist's, the corners' colour, by their alpha; its own shape) or the floor (the same, whole)
enum { kMask, kFarWood, kLayer, kThing, kFloor };
struct Stuff {
    unsigned char kind, pic, second;
};
enum { kSFar, kSStem, kSLeaf, kSGround, kSShaft0, kSShaft1, kSMist, kSGlow, kSLogo, kSStemFar, kSLeafFar, kSRound, kSRing, kSWords, kSOptionWords, kSCardWords, kSShots, kSIcons, kSDesk, kSHud, kStuffs };
static const Stuff kStuff[kStuffs] = {{kFarWood, kFar, kFarSoft}, {kThing, kStems, kStemShape}, {kThing, kLeaves, kLeafShape}, {kFloor, kGround, 0},
    {kMask, kShaft0, 0}, {kMask, kShaft1, 0}, {kMask, kMist, 0}, {kMask, kGlow, 0}, {kLayer, kLogo, kLogoShape},
    {kMask, kStemShape, 0}, {kMask, kLeafShape, 0},
    {kMask, kRound, 0}, {kMask, kRing, 0}, {kMask, kWords, 0}, {kMask, kOptionWords, 0}, {kMask, kCardWords, 0}, {kFloor, kShots, 0}, {kMask, kIcons, 0}, {kFloor, kDesk, 0}, {kLayer, kHudRing, kHudRing}};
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
       kOHBack, kOHRetry, kOHLoad, kOHToTitle, kOHInvert, kOHVibra, kOHKnife, kOHLevel, kOHMode, kOAskRetry, kOAskToTitle, kOShortcut, kOPick, kOAssign, kOChange, kORemove, kOWordCount };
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

// The list of saved games beside the typewriter (DevJunior's picture of 27.12.2026: "te propongo esto para la máquina de
// escribir", "que se vea igual al concepto"); runtime/card_list.cpp fills it from the files' heads. The words: data/card-words.bin
enum { kCHead, kCBig, kCOpen = kCBig + 10, kCClose, kCChapter, kCFinal, kCEnded, kCTypewriter, kCCleared, kCTitle, kCDash = kCTitle + 10, kCTitleColon,
       kCLoad, kCSave, kCMission, kCPlace, kCSaves, kCTime, kCRound, kCLevel, kCGold, kCSlots, kCLastSave, kCMode, kCVillage, kCCastle, kCIsland,
       kCEasy, kCNormal, kCPro, kCBerserker, kCLast, kCEmpty, kCNoData, kCBad, kCHintLoad, kCHintSave, kCHintDelete, kCHintBack, kCHintDetails,
       kCMissions, kCSpots = kCMissions + 30, kCDate = kCSpots + 36, kCContinues, kCHealth, kCAsk, kCGone, kCYes, kCNo,
       kCAshley, kCThreat, kCAskLoad, kCAskSave, kCAskOver, kCAskQuit, kCPtas, kCSmall,
       kCColon = kCSmall + 10, kCSlash, kCComma, kCMinus, kCDot, kCOpenSmall, kCCloseSmall, kCA, kCB, kCX, kCY, kCMark, kCWordCount };
const int kSlots = 20;
struct Saved {
    signed char state;        // 0 empty, 1 a game, 2 damaged
    signed char chapter, section;  // (6: the final chapter)
    signed char kind;         // 1 at a typewriter, 2 the end of a chapter, 3 the game completed
    signed char place;        // 0 village, 1 castle, 2 island, -1 none of them
    signed char spot;         // 0..35 where there, -1 not known
    signed char mission;      // 0..29, -1 none
    signed char level;        // 0 easy, 1 normal, 2 professional, 3 berserker, -1 another
    signed char month, day, hour, minute;
    signed char threat;       // how hard the game is on him just now, 1..10
    bool shot;                // a picture of the game stands in the shots' picture, at the slot's place
    short year;
    int saves, seconds, round, gold, continues, health, healthMost, ashley, ashleyMost;  // (ashleyMost 0: she is not with him yet)
};
struct CardList {
    bool save;                // where to save, else what to load
    bool rtl;
    int cursor, last;         // the chosen slot; the newest game's, -1 none
    bool told;                // the game's own message stands over the list ("saving", "saved")
    int over;                 // over the list: 0 nothing, 1 the question before a game is deleted, 2 the chapter's details,
                              // 3 load it? 4 save here? 5 save over it? 6 leave?
    bool yes;                 // the question's answer as it stands
    float at, from;           // the light's place in slots; how far the list is moved up
    float wide, high;
    const Box* box;
    Saved slot[kSlots];
};
// a game's card is as high as in his picture, an empty place lower; `top`: from the list's beginning
const float kCardHigh = 85.0f, kEmptyHigh = 48.0f, kCardGap = 10.0f, kListTop = 123.0f, kListLow = 514.0f;
inline float cardHigh(const CardList& l, int i) { return l.slot[i].state ? kCardHigh : kEmptyHigh; }
inline float cardTop(const CardList& l, int i)
{
    float y = 0.0f;
    for (int k = 0; k < i; k++) {
        y += cardHigh(l, k) + kCardGap;
    }
    return y;
}
struct CardPlace {
    float x0, x1, mid;  // the cards; the screen's middle
};
// (to the right nearly to the edge: DevJunior, 27.12.2026, 13:50; in his first picture they ended at 0.8315)
inline CardPlace cardPlace(float left, float right)
{
    const float w = right - left;
    const CardPlace p = {left + w * 0.1685f, left + w * 0.9500f, left + w * 0.5f};
    return p;
}
// the places on the line of what the buttons do: how many, and which of them (kCA, kCX, kCB, kCY)
const int kHints = 4;
const float kHintY = 556.0f;

// The shortcut cross (DevJunior, 27.12.2026: "igual que en el remake"); runtime/shortcuts.cpp fills it. The shapes:
// data/shortcut-icons.bin or a mod's: 8 x 4 cells of 128 x 64, the figures in cells 28 to 30
struct Cross {
    float shown;              // how far it is faded in
    bool assign;              // large, with the weapon that is being put into a place
    bool placed;              // the weapon lies in a place already: the row says so
    bool remove;              // it lies in the chosen place: once more takes it out
    bool hint;                // only the row "set a shortcut" beside a weapon's commands in the case
    bool here;                // the cursor is on that row
    float row[4];             // where: left, top, right, bottom of the picture, 0..1
    int chosen;               // the place in light, -1 none
    short item;               // the shape of that weapon, -1 none
    struct {
        short cell, rounds;   // the shape and the rounds in it, -1 nothing there
    } place[8];               // up, right, down, left: the inner and the outer one each
    bool rtl;
    float wide, high;         // the words' picture (data/option-words.bin)
    const Box* box;
};
// the middle of place i, of the cross itself with 8, and its scale
inline void crossPlace(bool assign, float left, float right, int i, float* x, float* y, float* k)
{
    const float w = right - left, s = assign ? 1.28f : 0.92f, cx = left + w * (assign ? 0.5f : 0.66f), cy = assign ? 310.0f : 215.0f;
    const int dir = i / 2;
    const float out = (i & 1) ? 1.0f : 0.0f, dx = (84.0f + 91.0f * out) * s, dy = (62.0f + 57.0f * out) * s;
    *k = s;
    *x = i > 7 ? cx : cx + (dir == 1 ? dx : dir == 3 ? -dx : 0.0f);
    *y = i > 7 ? cy : cy + (dir == 0 ? -dy : dir == 2 ? dy : 0.0f);
}

// The life ring with the rounds, the weapon's shape and the knife beside it (DevJunior, 31.12.2026, with a mod's pictures: "traje
// añadidos para el hud"); runtime/hud_ring.cpp fills it. The ring itself is the pack's picture (ui/hud.dat), the rest is drawn here
// after that mod's measures; its unit is a 1080p screen's pixel times 1.45.
struct Hud {
    float shown;              // how far it is faded in
    float life;               // 0..1, as it glides there
    float heal;               // the light of a herb, 1 just taken
    float beat;               // seconds, for the red one's pulse
    int level;                // 0 fine, 1 caution, 2 danger
    float ashley;             // hers, -1 when she is not with him
    int ashleyLevel;
    int rounds, spare;        // in the weapon; in the case: -1 not shown, -2 endless
    int colour;               // of the rounds: 0 white, 1 full, 2 few, 3 none
    short cell;               // the weapon's shape, -1 none
    int knife;                // 0 not shown, 1 faint, 2 lit, 3 the moment to parry
    float flash;              // that moment's light
    float quick;              // the quick shot's charges, 0..3 with the part that is back; -1 not shown
    int step;                 // the shot of its burst that plays, -1 none
    float pair;               // 1: a pistol in each hand, two shapes side by side
    bool touch;               // the buttons on the screen show: the place between them
    float pic[4];             // what of the mod's 512 x 512 picture the file holds: x, y, width, height
};
const float kHudUnit = 1.16f, kHudRight = 112.0f, kHudLow = 88.0f;
inline void hudPlace(const Hud& h, float left, float right, float bottom, float* x, float* y)
{
    const float w = right - left;
    *x = (h.touch ? left + w * 0.575f : right - w * 0.022f) - (kHudRight + (h.ashley >= 0.0f ? 26.0f : 0.0f)) * kHudUnit;
    *y = bottom - 20.0f - kHudLow * kHudUnit;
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

// Sink: void quad(int stuff, int blend, const Corner c[4]), the corners round the quad; void owner(int what): whose the quads
// after it are (kWho). At 60 pictures a second the app draws one between two of the game's, each draw halfway between its places:
// it finds a draw's place before by its owner, and corner by corner. So an owner has the same quads in the same order for as
// long as it is there, also those outside the screen (DevJunior: "Es normal que los árboles parpadeen?": taken by their count
// alone, a tree of one picture was paired with another one's of the next, and stood between the two for a sixtieth second).
enum { kWhoBack = 1, kWhoFloor, kWhoMist, kWhoLow, kWhoFront, kWhoShaft, kWhoStrip, kWhoMotes, kWhoFalling, kWhoRim, kWhoLogo, kWhoGlint, kWhoCover, kWhoMenu, kWhoOptions, kWhoCard, kWhoCross, kWhoHud };
inline int who(int what, int n = 0) { return what << 20 | (n & 0xFFFFF); }
template <class Sink>
struct Scene {
    Sink& to;
    float left, right, top, bottom;  // what the screen shows of the design
    float gone;                      // metres walked
    bool lettered;                   // with our lettering (false: the disc's own stands there)
    const Menu* menu;                // the title's own menu; 0: the game draws its own
    const Options* options;          // the options, 0: not open
    const CardList* saved;           // the saved games, 0: not shown
    const Cross* shortcuts;          // the shortcut cross, 0: not shown
    const Hud* ring;                 // the life ring, 0: not shown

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

    // A line of words and figures, put together first, then set from x on (from right to left: up to x), at most `most` wide
    struct Line {
        unsigned char word[96], tone[96], part[96];  // a part stays in its order also from right to left
        float gap[96];
        int n, parts;
    };
    static void say(Line& l, int word, int tone, float gap)
    {
        if (l.n < 96) {
            l.word[l.n] = (unsigned char) word, l.tone[l.n] = (unsigned char) tone, l.gap[l.n] = gap, l.part[l.n] = (unsigned char) l.parts++;
            l.n++;
        }
    }
    static void more(Line& l, int word, int tone)  // goes on with the part before
    {
        l.parts--;
        say(l, word, tone, 0.0f);
    }
    static void figures(Line& l, int first, int value, int least, int tone, float gap, bool goesOn = false, bool thousands = false)
    {
        int digit[10], n = 0;
        for (value = value < 0 ? 0 : value; n < 10 && (value > 0 || n < least); value /= 10) {
            digit[n++] = value % 10;
        }
        for (int i = n - 1; i >= 0; i--) {
            if (i == n - 1 && !goesOn) say(l, first + digit[i], tone, gap);
            else more(l, first + digit[i], tone);
            if (thousands && i > 0 && i % 3 == 0) more(l, kCComma, tone);
        }
    }
    // (the words' picture has a texel for 1.25 of what the scales below count in: title_words.py)
    static constexpr float kCardTexel = 1.25f;
    float wordWide(int which) const { return (float) saved->box[which].w * kCardTexel; }
    float lineWide(const Line& l, float k) const
    {
        float w = 0.0f;
        for (int i = 0; i < l.n; i++) {
            w += wordWide(l.word[i]) * k + l.gap[i];
        }
        return w;
    }
    void letters(int which, float x, float y, float k, Rgba c)
    {
        const Box& b = saved->box[which];
        const float w = (float) b.w * kCardTexel * k, h = (float) b.h * kCardTexel * k * 0.5f;
        rect(kSCardWords, kOver, x, y - h, x + w, y + h, (float) b.x / saved->wide, (float) b.y / saved->high, (float) (b.x + b.w) / saved->wide, (float) (b.y + b.h) / saved->high, c, c);
    }
    // `side`: -1 from x on in the direction one reads, 0 round x, 1 up to x
    void line(const Line& l, float x, float y, float k, int side, float most, const Rgba* tones, float a)
    {
        const float all = lineWide(l, k), f = all > most ? most / all : 1.0f;
        const bool back = saved->rtl;
        float at = side == 0 ? x - all * f * 0.5f : (side < 0) != back ? x : x - all * f;
        if (back) at += all * f;
        for (int i = 0; i < l.n;) {
            int end = i + 1;
            float w = wordWide(l.word[i]) * k;
            while (end < l.n && l.part[end] == l.part[i]) {
                w += wordWide(l.word[end++]) * k;
            }
            at += back ? -(l.gap[i] + w) * f : l.gap[i] * f;
            float in = at;
            for (int j = i; j < end; j++) {
                Rgba c = tones[l.tone[j]];
                c.a *= a;
                letters(l.word[j], in, y, k * f, c);
                in += wordWide(l.word[j]) * k * f;
            }
            if (!back) at += w * f;
            i = end;
        }
    }

    void card(float x0, float y0, float x1, float y1, float a, float near, float breath)
    {
        const bool back = saved->rtl;
        const Rgba plain = {0.060f, 0.082f, 0.092f, 0.86f * a}, plain1 = {0.075f, 0.095f, 0.104f, 0.80f * a}, warm = {0.335f, 0.245f, 0.120f, 0.95f * a}, warm1 = {0.115f, 0.100f, 0.075f, 0.93f * a};
        const Rgba rim = {0.52f + 0.46f * near, 0.58f + 0.20f * near, 0.60f - 0.15f * near, (0.30f + 0.68f * near) * a};
        for (int i = 0; i < 3; i++) {  // the light round the chosen one
            const float out = 2.0f + 3.0f * (float) i;
            const Rgba c = {1.0f, 0.74f, 0.36f, 0.115f * near * breath * a};
            rounded(kSRound, kAdd, x0 - out, y0 - out, x1 + out, y1 + out, 9.0f + out, c, c);
        }
        const Rgba in = mix(plain, warm, near), out = mix(plain1, warm1, near);
        rounded(kSRound, kOver, x0, y0, x1, y1, 7.0f, back ? out : in, back ? in : out);
        rounded(kSRing, kOver, x0, y0, x1, y1, 7.0f, rim, rim);
        rounded(kSRing, kOver, x0 + 0.6f, y0 + 0.6f, x1 - 0.6f, y1 - 0.6f, 7.0f, rim, rim);
    }
    static Rgba mix(Rgba a, Rgba b, float f)
    {
        const Rgba c = {a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, a.a + (b.a - a.a) * f};
        return c;
    }
    // a place that is free: a dashed line round it
    void dashed(float x0, float y0, float x1, float y1, float a, float near)
    {
        const Rgba fill = mix(Rgba{0.050f, 0.070f, 0.080f, 0.55f * a}, Rgba{0.200f, 0.150f, 0.080f, 0.85f * a}, near), c = mix(Rgba{0.55f, 0.60f, 0.62f, 0.42f * a}, Rgba{0.98f, 0.78f, 0.45f, 0.95f * a}, near);
        rounded(kSRound, kOver, x0, y0, x1, y1, 7.0f, fill, fill);
        const int n = 58;
        const float step = (x1 - x0 - 10.0f) / (float) n;
        for (int i = 0; i < n; i++) {
            const float x = x0 + 5.0f + step * ((float) i + 0.2f);
            flat(kOver, x, y0 - 0.5f, x + step * 0.6f, y0 + 0.6f, c, c);
            flat(kOver, x, y1 - 0.6f, x + step * 0.6f, y1 + 0.5f, c, c);
        }
        for (int i = 0; i < 4; i++) {
            const float y = y0 + 5.0f + (y1 - y0 - 10.0f) * ((float) i + 0.2f) / 4.0f, h = (y1 - y0 - 10.0f) * 0.15f;
            flat(kOver, x0 - 0.5f, y, x0 + 0.6f, y + h, c, c);
            flat(kOver, x1 - 0.6f, y, x1 + 0.5f, y + h, c, c);
        }
    }
    // the game's own picture; a frame with a small camera without one
    void sight(int slot, float x0, float y0, float x1, float y1, float a, float near)
    {
        const Saved& g = saved->slot[slot];
        if (g.shot) {
            const float u = (float) (slot % 4) / 4.0f, v = (float) (slot / 4) / 5.0f;
            const Rgba c = {0.050f, 0.070f, 0.080f, 1.0f - a};
            rect(kSShots, kOver, x0, y0, x1, y1, u + 0.001f, v + 0.001f, u + 0.249f, v + 0.199f, c, c);
        } else {
            const Rgba fill = {0.030f, 0.042f, 0.048f, 0.92f * a}, low = {0.060f, 0.075f, 0.082f, 0.92f * a}, c = {0.62f, 0.66f, 0.67f, 0.38f * a};
            flat(kOver, x0, y0, x1, y1, fill, low);
            const float x = (x0 + x1) * 0.5f, y = (y0 + y1) * 0.5f, s = (y1 - y0) * 0.16f;
            rounded(kSRing, kOver, x - s * 1.5f, y - s * 0.9f, x + s * 1.5f, y + s * 1.1f, s * 0.3f, c, c);
            rect(kSRing, kOver, x - s * 0.62f, y - s * 0.52f, x + s * 0.62f, y + s * 0.72f, 0.0f, 0.0f, 1.0f, 1.0f, c, c);
            flat(kOver, x - s * 0.5f, y - s * 1.2f, x + s * 0.5f, y - s * 0.9f, c, c);
        }
        const Rgba glow = {1.0f, 0.74f, 0.36f, 0.16f * near * a}, rim = mix(Rgba{0.60f, 0.64f, 0.65f, 0.55f * a}, Rgba{1.0f, 0.80f, 0.48f, a}, near);
        rounded(kSRing, kAdd, x0 - 4.0f, y0 - 4.0f, x1 + 4.0f, y1 + 4.0f, 8.0f, glow, glow);
        rounded(kSRing, kOver, x0 - 1.8f, y0 - 1.8f, x1 + 1.8f, y1 + 1.8f, 6.0f, rim, rim);
        rounded(kSRing, kOver, x0 - 1.2f, y0 - 1.2f, x1 + 1.2f, y1 + 1.2f, 6.0f, rim, rim);
    }
    // a button's letter in its ring
    void button(int which, float x, float y, float r, Rgba c)
    {
        rect(kSRing, kOver, x - r, y - r, x + r, y + r, 0.0f, 0.0f, 1.0f, 1.0f, c, c);
        rect(kSRing, kOver, x - r + 0.5f, y - r + 0.5f, x + r - 0.5f, y + r - 0.5f, 0.0f, 0.0f, 1.0f, 1.0f, c, c);
        letters(which, x - wordWide(which) * 0.25f, y, 0.50f, c);
    }

    void titleOf(Line& l, const Saved& g, int tone)
    {
        l.n = l.parts = 0;
        if (g.chapter >= 1 && g.chapter <= 5) {
            say(l, kCChapter, tone, 0.0f);
            figures(l, kCTitle, g.chapter, 1, tone, 5.0f);
            more(l, kCDash, tone);
            figures(l, kCTitle, g.section, 1, tone, 0.0f, true);
            more(l, kCTitleColon, tone);
        } else if (g.kind != 3) {
            say(l, kCFinal, tone, 0.0f);
            more(l, kCTitleColon, tone);
        }
        say(l, g.kind == 3 ? kCCleared : g.kind == 2 ? kCEnded : kCTypewriter, tone, l.n ? 6.0f : 0.0f);
    }
    void placeOf(Line& l, const Saved& g)
    {
        l.n = l.parts = 0;
        if (g.place >= 0) {
            say(l, kCPlace, 1, 0.0f);
            say(l, kCVillage + g.place, 0, 4.0f);
            if (g.spot >= 0) {
                say(l, kCMinus, 0, 4.0f);
                say(l, kCSpots + g.spot, 0, 4.0f);
            }
        }
    }
    void dateOf(Line& l, const Saved& g, int tone, float gap)
    {
        figures(l, kCSmall, g.day, 2, tone, gap);
        more(l, kCSlash, tone);
        figures(l, kCSmall, g.month, 2, tone, 0.0f, true);
        more(l, kCSlash, tone);
        figures(l, kCSmall, g.year, 4, tone, 0.0f, true);
        figures(l, kCSmall, g.hour, 2, tone, 5.0f);
        more(l, kCColon, tone);
        figures(l, kCSmall, g.minute, 2, tone, 0.0f, true);
    }
    void timeOf(Line& l, const Saved& g)
    {
        say(l, kCTime, 2, l.n ? 7.0f : 0.0f);
        figures(l, kCSmall, g.seconds / 3600, 2, 0, 4.0f);
        more(l, kCColon, 0);
        figures(l, kCSmall, g.seconds / 60 % 60, 2, 0, 0.0f, true);
        more(l, kCColon, 0);
        figures(l, kCSmall, g.seconds % 60, 2, 0, 0.0f, true);
    }

    // the desk with the typewriter under its lamp (DevJunior's picture), whole over the game's, from the left; the lamp lives
    void desk(float t)
    {
        const float w = right - left, wide = 1454.0f / 672.0f, high = w / wide > kHigh ? w / wide : kHigh, y0 = (kHigh - high) * 0.5f;
        const Rgba dark = {0.018f, 0.026f, 0.030f, 1.0f}, none = {0.0f, 0.0f, 0.0f, 0.0f};
        to.owner(who(kWhoCard, 1));
        flat(kOver, left, top, right, bottom, dark, dark);
        rect(kSDesk, kOver, left, y0, left + high * wide, y0 + high, 0.0f, 0.0f, 1.0f, 1.0f, none, none);
        const float flick = 0.5f + 0.30f * wave(t / 4.7f) + 0.20f * wave(t / 1.3f), x = left + high * wide * 0.064f, y = y0 + 8.0f;
        const Rgba c = {1.0f, 0.62f, 0.28f, 0.05f + 0.05f * flick}, far = {0.85f, 0.50f, 0.22f, 0.02f + 0.03f * flick};
        rect(kSGlow, kAdd, x - 170.0f, y - 130.0f, x + 170.0f, y + 130.0f, 0.0f, 0.0f, 1.0f, 1.0f, c, c);
        rect(kSGlow, kAdd, x - 480.0f, y - 420.0f, x + 480.0f, y + 420.0f, 0.0f, 0.0f, 1.0f, 1.0f, far, far);
    }

    // the saved games over it
    void savedGames(float t)
    {
        const CardList& m = *saved;
        const CardPlace p = cardPlace(left, right);
        // tones: 0 light, 1 gold, 2 quiet, 3 faint, 4 the A, 5 the B, 6 the heading's
        static const Rgba kTone[7] = {{0.92f, 0.92f, 0.90f, 0.97f}, {0.90f, 0.70f, 0.38f, 1.0f}, {0.70f, 0.73f, 0.74f, 0.95f}, {0.62f, 0.66f, 0.67f, 0.80f}, {0.42f, 0.78f, 0.40f, 1.0f}, {0.86f, 0.33f, 0.31f, 1.0f}, {0.93f, 0.85f, 0.70f, 1.0f}};
        static const Rgba kBlue = {0.33f, 0.55f, 0.92f, 1.0f}, kYellow = {0.93f, 0.74f, 0.30f, 1.0f};
        const float start = m.rtl ? p.x1 : p.x0, stop = m.rtl ? p.x0 : p.x1, way = m.rtl ? -1.0f : 1.0f, breath = 0.88f + 0.12f * wave(t / 3.2f), all = p.x1 - p.x0;
        Line l;
        l.n = l.parts = 0;
        say(l, kCHead, 6, 0.0f);
        line(l, start + way * 12.0f, 58.0f, 0.50f, -1, all * 0.50f, kTone, 1.0f);
        l.n = l.parts = 0;
        say(l, m.save ? kCSave : kCLoad, 2, 0.0f);
        line(l, start + way * 12.0f, 87.0f, 0.46f, -1, all * 0.42f, kTone, 1.0f);
        const Rgba thread = {0.62f, 0.62f, 0.58f, 0.30f};
        flat(kOver, p.x0 + 12.0f, 100.4f, p.x1, 101.4f, thread, thread);
        // how many places are taken, when the last game was saved and how hard it is
        int taken = 0;
        for (int i = 0; i < kSlots; i++) {
            taken += m.slot[i].state != 0;
        }
        to.owner(who(kWhoCard, 2));
        l.n = l.parts = 0;
        say(l, kCSlots, 1, 0.0f);
        figures(l, kCSmall, taken, 2, 0, 4.0f);
        say(l, kCSlash, 2, 3.0f);
        figures(l, kCSmall, kSlots, 2, 0, 3.0f);
        if (m.last >= 0) {
            say(l, kCDot, 1, 7.0f);
            say(l, kCLastSave, 1, 7.0f);
            dateOf(l, m.slot[m.last], 0, 4.0f);
            if (m.slot[m.last].level >= 0) {
                say(l, kCDot, 1, 7.0f);
                say(l, kCMode, 1, 7.0f);
                say(l, kCEasy + m.slot[m.last].level, 0, 4.0f);
            }
        }
        const float beside = all - wordWide(kCHead) * 0.50f - 56.0f, room = beside < all * 0.50f ? beside : all * 0.50f, k0 = 0.46f, need = lineWide(l, k0), pill = (need > room ? room : need) + 26.0f, px1 = m.rtl ? stop + pill : stop, px0 = px1 - pill;
        const Rgba glass0 = {0.085f, 0.105f, 0.112f, 0.88f}, glassRim = {0.60f, 0.64f, 0.65f, 0.42f};
        rounded(kSRound, kOver, px0, 61.0f, px1, 88.0f, 12.0f, glass0, glass0);
        rounded(kSRing, kOver, px0, 61.0f, px1, 88.0f, 12.0f, glassRim, glassRim);
        line(l, (px0 + px1) * 0.5f, 74.5f, k0, 0, room, kTone, 1.0f);

        const bool pictures = all > 620.0f;
        for (int i = 0; i < kSlots; i++) {
            const Saved& g = m.slot[i];
            const float high = cardHigh(m, i), y0 = kListTop + cardTop(m, i) - m.from, y1 = y0 + high, y = (y0 + y1) * 0.5f;
            const float over = y < (kListTop + kListLow) * 0.5f ? kListTop - y0 : y1 - kListLow, a = clamp01(1.0f - (over - 2.0f) / (high * 0.65f));
            if (a <= 0.0f) {
                continue;
            }
            const float near = clamp01(1.0f - size((float) i - m.at));
            to.owner(who(kWhoCard, 16 + i));
            if (g.state) card(p.x0, y0, p.x1, y1, a, near, breath);
            else dashed(p.x0, y0, p.x1, y1, a, near);
            // the number, on a tab that points at the chosen game
            if (g.state) {
                const float tab = start + way * 107.0f, tip = start + way * 119.0f;
                const Rgba c = {0.62f, 0.44f, 0.20f, 0.34f * near * a}, edge = {1.0f, 0.80f, 0.48f, 0.85f * near * a};
                for (int k = 0; k < 2; k++) {
                    const float ya = k ? y : y0 + 1.5f, yb = k ? y1 - 1.5f : y, xa = k ? tip : tab, xb = k ? tab : tip;
                    const Corner q[4] = {{start + way * 2.0f, ya, 0.5f, 0.5f, c}, {xa, ya, 0.5f, 0.5f, c}, {xb, yb, 0.5f, 0.5f, c}, {start + way * 2.0f, yb, 0.5f, 0.5f, c}};
                    to.quad(kSGlow, kOver, q);
                    const Corner e[4] = {{xa - 0.9f, ya, 0.5f, 0.5f, edge}, {xa + 0.9f, ya, 0.5f, 0.5f, edge}, {xb + 0.9f, yb, 0.5f, 0.5f, edge}, {xb - 0.9f, yb, 0.5f, 0.5f, edge}};
                    to.quad(kSGlow, kOver, e);
                }
            }
            const Rgba bar = {0.60f, 0.64f, 0.65f, 0.40f * (1.0f - (g.state ? near : 0.0f)) * a};
            flat(kOver, start + way * 114.0f - 0.6f, y0 + 7.0f, start + way * 114.0f + 0.6f, y1 - 7.0f, bar, bar);
            l.n = l.parts = 0;
            const int mark = near > 0.5f || g.state ? 1 : 3;
            say(l, kCOpen, mark, 0.0f);
            figures(l, kCBig, i + 1, 2, mark, 0.0f, true);
            more(l, kCClose, mark);
            // (a little room inside the brackets)
            l.gap[1] = 5.0f, l.gap[l.n - 1] = 5.0f;
            spaced(l, start + way * 57.0f, y, g.state ? 0.56f : 0.50f, kTone, near > 0.5f ? a : 0.86f * a);
            float x = start + way * (pictures ? 285.0f : 130.0f);
            const float most = size(stop - x) - 14.0f;
            if (g.state != 1) {
                l.n = l.parts = 0;
                if (g.state) {
                    say(l, kCBad, 5, 0.0f);
                } else {
                    say(l, kCOpenSmall, 2, 0.0f);
                    say(l, kCEmpty, 2, 4.0f);
                    say(l, kCCloseSmall, 2, 4.0f);
                }
                line(l, x, g.state ? y : y - 8.5f, 0.50f, -1, most, kTone, a);
                if (!g.state) {
                    l.n = l.parts = 0;
                    say(l, kCNoData, 3, 0.0f);
                    line(l, x, y + 9.0f, 0.47f, -1, most, kTone, a);
                }
                continue;
            }
            if (pictures) {
                const float xa = start + way * 143.0f, xb = start + way * 268.0f;
                sight(i, xa < xb ? xa : xb, y - 33.5f, xa < xb ? xb : xa, y + 33.5f, a, near);
            }
            titleOf(l, g, 0);
            line(l, x, y - 25.5f, 0.475f, -1, i == m.last ? most - 158.0f : most, kTone, a);
            if (i == m.last) {
                l.n = l.parts = 0;
                say(l, kCLast, 1, 0.0f);
                const float wide = lineWide(l, 0.46f), f = wide > 130.0f ? 130.0f : wide, sx = stop - way * (14.0f + f + 11.0f), sy = y - 25.5f;
                line(l, stop - way * 14.0f, sy, 0.46f, 1, 130.0f, kTone, a);
                Rgba c = kTone[1], ink = {0.10f, 0.07f, 0.03f, a};
                c.a *= a;
                const Corner q[4] = {{sx - 0.6f, sy - 6.0f, 0.5f, 0.5f, c}, {sx + 0.6f, sy - 6.0f, 0.5f, 0.5f, c}, {sx + 6.8f, sy + 5.2f, 0.5f, 0.5f, c}, {sx - 6.8f, sy + 5.2f, 0.5f, 0.5f, c}};
                to.quad(kSGlow, kOver, q);
                flat(kOver, sx - 0.7f, sy - 2.2f, sx + 0.7f, sy + 1.6f, ink, ink);
                flat(kOver, sx - 0.7f, sy + 2.6f, sx + 0.7f, sy + 3.9f, ink, ink);
            }
            l.n = l.parts = 0;
            if (g.mission >= 0) {
                say(l, kCMission, 1, 0.0f);
                say(l, kCMissions + g.mission, 0, 4.0f);
                line(l, x, y - 6.5f, 0.50f, -1, most, kTone, a);
            }
            placeOf(l, g);
            line(l, x, y + 9.5f, 0.50f, -1, most, kTone, a);
            l.n = l.parts = 0;
            figures(l, kCSmall, g.saves, 3, 2, 0.0f);
            say(l, kCSaves, 2, 4.0f);
            say(l, kCDot, 2, 7.0f);
            timeOf(l, g);
            say(l, kCDot, 2, 7.0f);
            say(l, kCRound, 2, 7.0f);
            figures(l, kCSmall, g.round, 2, 0, 4.0f);
            if (g.level >= 0) {
                say(l, kCDot, 2, 7.0f);
                say(l, kCLevel, 2, 7.0f);
                say(l, kCEasy + g.level, 0, 4.0f);
            }
            say(l, kCDot, 2, 7.0f);
            say(l, kCGold, 2, 7.0f);
            figures(l, kCSmall, g.gold, 1, 0, 4.0f, false, true);
            say(l, kCPtas, 0, 4.0f);
            line(l, x, y + 26.0f, 0.50f, -1, most, kTone, a);
        }
        // how far down the list is
        to.owner(who(kWhoCard, 3));
        const float rail = stop + way * 14.5f, long_ = cardTop(m, kSlots), high = kListLow - kListTop, y0 = kListTop + high * m.from / long_, y1 = y0 + high * (long_ > high ? high / long_ : 1.0f);
        const Rgba faint = {0.55f, 0.60f, 0.62f, 0.15f}, bright = {0.66f, 0.66f, 0.62f, 0.75f};
        rounded(kSRound, kOver, rail - 2.0f, kListTop, rail + 2.0f, kListLow, 2.0f, faint, faint);
        rounded(kSRound, kOver, rail - 2.0f, y0, rail + 2.0f, y1, 2.0f, bright, bright);
        // what the buttons do
        to.owner(who(kWhoCard, 4));
        float hint[kHints + 1];
        hints(hint);
        const Rgba bar = {0.070f, 0.088f, 0.095f, 0.94f};
        const float low = m.rtl ? hint[kHints] : hint[0], top_ = m.rtl ? hint[0] : hint[kHints];
        rounded(kSRound, kOver, low, kHintY - 18.0f, top_, kHintY + 18.0f, 16.0f, bar, bar);
        rounded(kSRing, kOver, low, kHintY - 18.0f, top_, kHintY + 18.0f, 16.0f, glassRim, glassRim);
        static const unsigned char kLetter[kHints] = {kCA, kCX, kCB, kCY};
        const Rgba kColour[kHints] = {kTone[4], kBlue, kTone[5], kYellow};
        for (int i = 0; i < kHints; i++) {
            const bool off = i == 0 ? !m.save && m.slot[m.cursor].state != 1 : i == 1 ? !m.slot[m.cursor].state : i == 3 && m.slot[m.cursor].state != 1;
            Rgba c = kColour[i];
            c.a = off ? 0.35f : 1.0f;
            button(kLetter[i], hint[i] + way * 27.0f, kHintY, 9.5f, c);
            l.n = l.parts = 0;
            say(l, hintWord(i), 0, 0.0f);
            line(l, hint[i] + way * 43.0f, kHintY, 0.52f, -1, 400.0f, kTone, off ? 0.40f : 1.0f);
        }
        if (m.told) {  // (its words are the game's, in the middle: they stood across the cards' own)
            const Rgba dark = {0.0f, 0.0f, 0.0f, 0.80f};
            to.owner(who(kWhoCard, 40));
            flat(kOver, left, top, right, bottom, dark, dark);
        }
        if (m.over == 1 || m.over > 2) question(kTone, breath);
        if (m.over == 2) details(kTone);
    }
    int hintWord(int i) const { return i == 0 ? (saved->save ? kCHintSave : kCHintLoad) : i == 1 ? kCHintDelete : i == 2 ? kCHintBack : kCHintDetails; }
    // where each of them begins, and the last one ends
    void hints(float* x) const
    {
        const CardPlace p = cardPlace(left, right);
        const float way = saved->rtl ? -1.0f : 1.0f;
        float all = 0.0f, wide[kHints];
        for (int i = 0; i < kHints; i++) {
            wide[i] = 43.0f + wordWide(hintWord(i)) * 0.52f + (i == kHints - 1 ? 20.0f : -6.0f);
            all += wide[i];
        }
        x[0] = (p.x0 + p.x1) * 0.5f - way * all * 0.5f;
        for (int i = 0; i < kHints; i++) {
            x[i + 1] = x[i] + way * wide[i];
        }
    }
    // a line whose gaps count also inside a part (the slot's number in its brackets), round x
    void spaced(const Line& l, float x, float y, float k, const Rgba* tones, float a)
    {
        float at = x - lineWide(l, k) * 0.5f;
        for (int i = 0; i < l.n; i++) {
            Rgba c = tones[l.tone[i]];
            c.a *= a;
            at += l.gap[i];
            letters(l.word[i], at, y, k, c);
            at += wordWide(l.word[i]) * k;
        }
    }
    void sheet(float x0, float y0, float x1, float y1)
    {
        const Rgba dark = {0.0f, 0.0f, 0.0f, 0.58f}, fill = {0.055f, 0.070f, 0.075f, 0.98f}, gold = {0.95f, 0.76f, 0.44f, 0.85f};
        flat(kOver, left, top, right, bottom, dark, dark);
        rounded(kSRound, kOver, x0, y0, x1, y1, 11.0f, fill, fill);
        rounded(kSRing, kOver, x0, y0, x1, y1, 11.0f, gold, gold);
    }
    // "delete this game?", "load this game?" ...
    void question(const Rgba* tones, float breath)
    {
        const CardList& m = *saved;
        const float mid = cardPlace(left, right).mid, way = m.rtl ? -1.0f : 1.0f;
        const bool grave = m.over == 1 || m.over == 5;  // (a game is lost)
        static const unsigned char kAsks[7] = {kCAsk, kCAsk, kCAsk, kCAskLoad, kCAskSave, kCAskOver, kCAskQuit};
        to.owner(who(kWhoCard, 40));
        sheet(mid - 230.0f, 196.0f, mid + 230.0f, 396.0f);
        Line l;
        l.n = l.parts = 0;
        say(l, kAsks[m.over], 6, 0.0f);
        line(l, mid, m.over == 6 ? 266.0f : 232.0f, 0.66f, 0, 420.0f, tones, 1.0f);
        const Saved& g = m.slot[m.cursor];
        if (m.over != 6) {
            if (g.state == 1) titleOf(l, g, 1);
            else {
                l.n = l.parts = 0;
                say(l, g.state ? kCBad : kCEmpty, g.state ? 5 : 2, 0.0f);
            }
            line(l, mid, 266.0f, g.state == 1 ? 0.44f : 0.52f, 0, 420.0f, tones, 1.0f);
            l.n = l.parts = 0;
            if (grave) say(l, kCGone, 2, 0.0f);
            else if (g.state == 1) placeOf(l, g);
            line(l, mid, 294.0f, 0.50f, 0, 420.0f, tones, 1.0f);
        }
        for (int i = 0; i < 2; i++) {
            const bool on = m.yes == (i == 0);
            const float x = mid + way * (i ? 95.0f : -95.0f);
            const Rgba c = (i == 0) == grave ? (grave ? Rgba{0.90f, 0.36f, 0.32f, 1.0f} : Rgba{0.62f, 0.68f, 0.70f, 1.0f}) : Rgba{0.93f, 0.74f, 0.41f, 1.0f}, back = {c.r, c.g, c.b, on ? 0.30f * breath : 0.04f}, rim = {c.r, c.g, c.b, on ? 0.95f : 0.30f};
            rounded(kSRound, kOver, x - 78.0f, 334.0f, x + 78.0f, 366.0f, 9.0f, back, back);
            rounded(kSRing, kOver, x - 78.0f, 334.0f, x + 78.0f, 366.0f, 9.0f, rim, rim);
            l.n = l.parts = 0;
            say(l, i ? kCNo : kCYes, on ? 0 : 3, 0.0f);
            line(l, x, 350.0f, 0.56f, 0, 140.0f, tones, 1.0f);
        }
    }
    // the chosen game larger, with what has no room on its card
    void details(const Rgba* tones)
    {
        const CardList& m = *saved;
        const Saved& g = m.slot[m.cursor];
        const float mid = cardPlace(left, right).mid, way = m.rtl ? -1.0f : 1.0f, half = (right - left) * 0.5f - 30.0f < 400.0f ? (right - left) * 0.5f - 30.0f : 400.0f;
        const bool wide = half > 380.0f;
        to.owner(who(kWhoCard, 41));
        sheet(mid - half, 146.0f, mid + half, 446.0f);
        float x = mid - way * (half - 28.0f);
        Line l;
        titleOf(l, g, 6);
        line(l, x, 182.0f, 0.60f, -1, half * 2.0f - 56.0f, tones, 1.0f);
        const Rgba thread = {0.90f, 0.70f, 0.38f, 0.45f};
        flat(kOver, mid - half + 28.0f, 204.0f, mid + half - 28.0f, 205.2f, thread, thread);
        if (wide) {
            const float xb = x + way * 340.0f;
            sight(m.cursor, x < xb ? x : xb, 224.0f, x < xb ? xb : x, 411.0f, 1.0f, 1.0f);
            x += way * 364.0f;
        }
        const float most = size(mid + way * (half - 24.0f) - x);
        float y = 234.0f;
        for (int i = 0; i < 8; i++) {
            l.n = l.parts = 0;
            if (i == 0 && g.mission >= 0) say(l, kCMission, 1, 0.0f), say(l, kCMissions + g.mission, 0, 4.0f);
            if (i == 1) placeOf(l, g);
            if (i == 2) say(l, kCDate, 1, 0.0f), dateOf(l, g, 0, 4.0f);
            if (i == 3) {
                figures(l, kCSmall, g.saves, 3, 0, 0.0f);
                say(l, kCSaves, 2, 4.0f);
                say(l, kCDot, 2, 7.0f);
                timeOf(l, g);
            }
            if (i == 4) {
                say(l, kCRound, 1, 0.0f), figures(l, kCSmall, g.round, 2, 0, 4.0f);
                if (g.level >= 0) say(l, kCDot, 2, 7.0f), say(l, kCLevel, 1, 7.0f), say(l, kCEasy + g.level, 0, 4.0f);
            }
            if (i == 5) say(l, kCGold, 1, 0.0f), figures(l, kCSmall, g.gold, 1, 0, 4.0f, false, true), say(l, kCPtas, 0, 4.0f);
            if (i == 6) {
                say(l, kCHealth, 1, 0.0f), figures(l, kCSmall, g.health, 1, 0, 4.0f), say(l, kCSlash, 2, 3.0f), figures(l, kCSmall, g.healthMost, 1, 0, 3.0f);
                if (g.ashleyMost > 0) say(l, kCDot, 2, 7.0f), say(l, kCAshley, 1, 7.0f), figures(l, kCSmall, g.ashley, 1, 0, 4.0f), say(l, kCSlash, 2, 3.0f), figures(l, kCSmall, g.ashleyMost, 1, 0, 3.0f);
            }
            if (i == 7) {
                say(l, kCContinues, 1, 0.0f), figures(l, kCSmall, g.continues, 1, 0, 4.0f);
                if (g.threat > 0) say(l, kCDot, 2, 7.0f), say(l, kCThreat, 1, 7.0f), figures(l, kCSmall, g.threat, 1, 0, 4.0f), say(l, kCSlash, 2, 3.0f), figures(l, kCSmall, 10, 2, 0, 3.0f);
            }
            if (l.n) {
                line(l, x, y, 0.54f, -1, most, tones, 1.0f);
                y += 24.0f;
            }
        }
    }

    float crossWord(int which, float x, float y, float k, float most, Rgba c)
    {
        const Cross& m = *shortcuts;
        const Box& b = m.box[which];
        const float f = (float) b.w * k > most ? most / (float) b.w : k, w = (float) b.w * f, h = (float) b.h * f * 0.5f;
        rect(kSOptionWords, kOver, x - w * 0.5f, y - h, x + w * 0.5f, y + h, (float) b.x / m.wide, (float) b.y / m.high, (float) (b.x + b.w) / m.wide, (float) (b.y + b.h) / m.high, c, c);
        return w;
    }
    void shape(int cell, float x, float y, float w, float h, Rgba c)
    {
        const float u = (float) (cell % 8) / 8.0f, v = (float) (cell / 8) / 4.0f;
        rect(kSIcons, kOver, x - w * 0.5f, y - h * 0.5f, x + w * 0.5f, y + h * 0.5f, u + 0.0005f, v + 0.002f, u + 0.1245f, v + 0.248f, c, c);
    }
    void cross()
    {
        const Cross& m = *shortcuts;
        const float a = clamp01(m.shown);
        const Rgba gold = {0.95f, 0.76f, 0.44f, a};
        if (m.hint) {
            if (!m.box) return;
            to.owner(who(kWhoCross, 40));
            const float x0 = left + (right - left) * m.row[0], x1 = left + (right - left) * m.row[2], y0 = top + (bottom - top) * m.row[1], y1 = top + (bottom - top) * m.row[3];
            const float y = (y0 + y1) * 0.5f, half = (y1 - y0) * 0.5f;
            const Rgba back = {0.045f, 0.060f, 0.068f, 0.95f}, on = {0.42f, 0.30f, 0.12f, 0.97f}, rim = {gold.r, gold.g, gold.b, m.here ? 1.0f : 0.70f}, blue = {0.40f, 0.62f, 0.98f, 1.0f}, light = {0.95f, 0.94f, 0.90f, 1.0f};
            rounded(kSRound, kOver, x0, y0, x1, y1, 6.0f, m.here ? on : back, back);
            rounded(kSRing, kOver, x0, y0, x1, y1, 6.0f, rim, rim);
            // (the X as two strokes in its ring)
            const float r = half * 0.60f, bx = x0 + half + 2.0f, d0 = r * 0.38f, h0 = r * 0.46f;
            rect(kSRing, kOver, bx - r, y - r, bx + r, y + r, 0.0f, 0.0f, 1.0f, 1.0f, blue, blue);
            for (int i = 0; i < 2; i++) {
                const float d = i ? -d0 : d0;
                const Corner q[4] = {{bx - d - 1.1f, y - h0, 0.5f, 0.5f, blue}, {bx - d + 1.1f, y - h0, 0.5f, 0.5f, blue}, {bx + d + 1.1f, y + h0, 0.5f, 0.5f, blue}, {bx + d - 1.1f, y + h0, 0.5f, 0.5f, blue}};
                to.quad(kSGlow, kOver, q);
            }
            const float from = bx + r + 6.0f;
            crossWord(m.placed ? kOChange : kOAssign, (from + x1 - 8.0f) * 0.5f, y, half * 0.032f, x1 - 8.0f - from, m.here ? gold : light);
            return;
        }
        float cx, cy, k;
        crossPlace(m.assign, left, right, 8, &cx, &cy, &k);
        if (m.assign) {
            to.owner(who(kWhoCross, 41));
            const Rgba dark = {0.0f, 0.004f, 0.008f, 0.74f}, light = {0.88f, 0.90f, 0.90f, 0.95f};
            flat(kOver, left, top, right, bottom, dark, dark);
            if (m.box) {
                crossWord(kOShortcut, cx, 50.0f, 0.56f, 600.0f, gold);
                crossWord(m.remove ? kORemove : kOPick, cx, 556.0f, 0.58f, right - left - 60.0f, light);
            }
            if (m.item >= 0) shape(m.item, cx, 88.0f, 104.0f, 52.0f, light);
        }
        // the middle: the D-pad's four points, the chosen direction in white
        to.owner(who(kWhoCross, 1));
        const Rgba disc = {0.055f, 0.070f, 0.085f, 0.74f * a}, rim = {0.80f, 0.84f, 0.88f, 0.75f * a};
        const float r = 29.0f * k;
        rect(kSGlow, kOver, cx - r * 2.3f, cy - r * 2.3f, cx + r * 2.3f, cy + r * 2.3f, 0.0f, 0.0f, 1.0f, 1.0f, Rgba{0.0f, 0.0f, 0.0f, 0.45f * a}, Rgba{0.0f, 0.0f, 0.0f, 0.45f * a});
        disk(cx, cy, r, rim);
        disk(cx, cy, r - 1.6f, Rgba{disc.r, disc.g, disc.b, 0.96f * a});
        for (int d = 0; d < 4; d++) {
            const float sx = d == 1 ? 1.0f : d == 3 ? -1.0f : 0.0f, sy = d == 2 ? 1.0f : d == 0 ? -1.0f : 0.0f;
            const bool on = m.chosen >= 0 && m.chosen / 2 == d;
            const Rgba c = {1.0f, 1.0f, 1.0f, (on ? 1.0f : 0.38f) * a};
            const float n = 7.0f * k, f = 18.0f * k, h = 4.6f * k;  // near, far, half wide: a five-cornered point towards the middle
            const Corner q[4] = {{cx + sx * f - sy * h, cy + sy * f + sx * h, 0.5f, 0.5f, c}, {cx + sx * f + sy * h, cy + sy * f - sx * h, 0.5f, 0.5f, c},
                                 {cx + sx * (n + h) + sy * h, cy + sy * (n + h) - sx * h, 0.5f, 0.5f, c}, {cx + sx * (n + h) - sy * h, cy + sy * (n + h) + sx * h, 0.5f, 0.5f, c}};
            to.quad(kSGlow, kOver, q);
            const Corner t[4] = {{cx + sx * (n + h) + sy * h, cy + sy * (n + h) - sx * h, 0.5f, 0.5f, c}, {cx + sx * (n + h) - sy * h, cy + sy * (n + h) + sx * h, 0.5f, 0.5f, c},
                                 {cx + sx * n, cy + sy * n, 0.5f, 0.5f, c}, {cx + sx * n, cy + sy * n, 0.5f, 0.5f, c}};
            to.quad(kSGlow, kOver, t);
        }
        for (int i = 0; i < 8; i++) {
            float x, y, s;
            crossPlace(m.assign, left, right, i, &x, &y, &s);
            const bool here = i == m.chosen, some = m.place[i].cell >= 0 || m.place[i].rounds >= 0;
            const float hw = 41.0f * s, hh = 25.0f * s;
            to.owner(who(kWhoCross, 8 + i));
            const Rgba fill = here ? Rgba{0.42f, 0.43f, 0.43f, 0.80f * a} : Rgba{0.045f, 0.058f, 0.072f, (some ? 0.70f : 0.42f) * a};
            const Rgba edge = here ? Rgba{1.0f, 0.98f, 0.90f, a} : Rgba{0.72f, 0.76f, 0.80f, (some ? 0.55f : 0.25f) * a};
            for (int g = 0; here && g < 2; g++) {
                const float o = 3.0f + 3.5f * (float) g;
                const Rgba glow = {1.0f, 0.96f, 0.84f, 0.16f * a};
                rounded(kSRound, kAdd, x - hw - o, y - hh - o, x + hw + o, y + hh + o, 5.0f + o, glow, glow);
            }
            flat(kOver, x - hw, y - hh, x + hw, y + hh, fill, fill);
            const float e = here ? 1.5f : 0.8f;
            flat(kOver, x - hw, y - hh, x + hw, y - hh + e, edge, edge);
            flat(kOver, x - hw, y + hh - e, x + hw, y + hh, edge, edge);
            flat(kOver, x - hw, y - hh, x - hw + e, y + hh, edge, edge);
            flat(kOver, x + hw - e, y - hh, x + hw, y + hh, edge, edge);
            const int n = m.place[i].rounds;
            const Rgba white = {1.0f, 1.0f, 1.0f, (here ? 1.0f : 0.80f) * a}, red = {0.92f, 0.22f, 0.20f, a};
            if (m.place[i].cell >= 0) shape(m.place[i].cell, x, y - 4.0f * s, 74.0f * s, 37.0f * s, n == 0 && !here ? Rgba{0.60f, 0.62f, 0.64f, 0.70f * a} : white);
            if (n >= 0) {
                int digit[5], c = 0;
                for (int v = n > 9999 ? 9999 : n; c < 5 && (v > 0 || c == 0); v /= 10) digit[c++] = v % 10;
                for (int q = 0; q < c; q++) {
                    const float dx = x + hw - (7.0f + 6.6f * (float) q) * s, dy = y + hh - 9.0f * s, u = (512.0f + 32.0f * (float) digit[q]) / 1024.0f, dw = 4.7f * s, dh = 9.4f * s;
                    rect(kSIcons, kOver, dx - dw, dy - dh, dx + dw, dy + dh, u, 0.75f, u + 31.5f / 1024.0f, 0.998f, n ? white : red, n ? white : red);
                }
            }
        }
    }
    // a line of light on a circle, from `a0` for `sweep` turns, `wide` across; always kArc quads
    static const int kArc = 40;
    void arc(int stuff, int blend, float cx, float cy, float r, float wide, float a0, float sweep, Rgba c)
    {
        for (int i = 0; i < kArc; i++) {
            const float a = kTau * (a0 + sweep * (float) i / (float) kArc), b = kTau * (a0 + sweep * (float) (i + 1) / (float) kArc);
            const float in = r - wide * 0.5f, out = r + wide * 0.5f, ca = cosf(a), sa = sinf(a), cb = cosf(b), sb = sinf(b);
            const Corner q[4] = {{cx + ca * in, cy + sa * in, 0.5f, 0.0f, c}, {cx + cb * in, cy + sb * in, 0.5f, 0.0f, c}, {cx + cb * out, cy + sb * out, 0.5f, 1.0f, c}, {cx + ca * out, cy + sa * out, 0.5f, 1.0f, c}};
            to.quad(stuff, blend, q);
        }
    }
    static Rgba argb(unsigned c, float a) { return Rgba{(float) (c >> 16 & 255) / 255.0f, (float) (c >> 8 & 255) / 255.0f, (float) (c & 255) / 255.0f, (float) (c >> 24) / 255.0f * a}; }
    // a life's line: `s` the unit's size
    void lifeLine(float cx, float cy, float s, float life, int level, float beat, float a)
    {
        static const unsigned kTone[3][4] = {{0x226CC48Eu, 0x5284CFA6u, 0xE690D4AAu, 0x68CBEED8u}, {0x22D8A840u, 0x52E0B858u, 0xE6E2C46Au, 0x68F5E8C6u}, {0x24D84848u, 0x54E06666u, 0xEAE47A7Au, 0x6EFFCCCCu}};
        const unsigned* t = kTone[level < 0 || level > 2 ? 0 : level];
        const float r = 34.4f * s, sweep = 276.0f / 360.0f * (life > 0.052f ? clamp01(life) : life > 0.0f ? 0.052f : 0.0f);
        arc(kSRound, kOver, cx, cy, r, 5.2f * s, 0.25f, 276.0f / 360.0f, argb(0xCC0A130Fu, a * 0.6f));
        arc(kSGlow, kAdd, cx, cy, r, 24.0f * s, 0.25f, sweep, argb(t[0] | 0xFF000000u, a * (level == 2 ? 0.22f + 0.30f * (0.5f + 0.5f * wave(beat * 1.1f)) : 0.20f)));
        arc(kSRound, kOver, cx, cy, r, 6.2f * s, 0.25f, sweep, argb(t[1], a));
        arc(kSRound, kOver, cx, cy, r, 4.6f * s, 0.25f, sweep, argb(t[2], a));
        arc(kSRound, kOver, cx, cy, r - 0.6f * s, 1.7f * s, 0.25f, sweep, argb(t[3], a));
    }
    // a number whose last figure ends at x, its middle at y; `high` its cell's height; always `most` quads. Where it begins
    float number(int n, float x, float y, float high, int most, Rgba c)
    {
        const float pitch = high * 0.425f, w = high * 0.25f;
        for (int k = 0, v = n; k < most; k++, v /= 10) {
            const bool there = n >= 0 && (k == 0 || v > 0);
            const float u = (512.0f + 32.0f * (float) (there ? v % 10 : 0)) / 1024.0f, mid = x - pitch * ((float) k + 0.5f), half = there ? w : 0.0f;
            rect(kSIcons, kOver, mid - half, y - high * 0.5f, mid + half, y + high * 0.5f, u, 0.75f, u + 31.5f / 1024.0f, 0.998f, c, c);
        }
        int figures = 1;
        for (int v = n; v > 9; v /= 10) figures++;
        return x - pitch * (float) figures;
    }
    void hud()
    {
        const Hud& h = *ring;
        const float a = clamp01(h.shown), s = kHudUnit;
        float cx, cy;
        hudPlace(h, left, right, bottom, &cx, &cy);
        to.owner(who(kWhoHud, h.touch ? 1 : 0));
        // a little shade under all of it, so that it reads over snow and fire
        const Rgba shade = {0.0f, 0.0f, 0.0f, 0.38f * a};
        rect(kSGlow, kOver, cx - 95.0f * s, cy - 95.0f * s, cx + 150.0f * s, cy + 125.0f * s, 0.0f, 0.0f, 1.0f, 1.0f, shade, shade);
        const Rgba plain = {1.0f, 1.0f, 1.0f, a};
        const float k = 0.5f * s, px = cx + (h.pic[0] - 276.0f) * k, py = cy + (h.pic[1] - 248.0f) * k;
        rect(kSHud, kOver, px, py, px + h.pic[2] * k, py + h.pic[3] * k, 0.0f, 0.0f, 1.0f, 1.0f, plain, plain);
        lifeLine(cx, cy, s, h.life, h.level, h.beat, a);
        const Rgba green = {0.45f, 1.0f, 0.65f, 0.55f * clamp01(h.heal) * a};
        rect(kSGlow, kAdd, cx - 80.0f * s, cy - 80.0f * s, cx + 80.0f * s, cy + 80.0f * s, 0.0f, 0.0f, 1.0f, 1.0f, green, green);
        // the rounds, the case's behind a stroke
        to.owner(who(kWhoHud, 2 + (h.touch ? 1 : 0)));
        static const Rgba kRounds[4] = {{0.95f, 0.97f, 0.96f, 1.0f}, {0.56f, 0.83f, 0.67f, 1.0f}, {0.90f, 0.77f, 0.42f, 1.0f}, {0.92f, 0.30f, 0.28f, 1.0f}};
        Rgba c = kRounds[h.colour & 3];
        c.a = h.rounds >= 0 ? a : 0.0f;
        const bool spare = h.spare != -1;
        const float end = cx + (spare ? 76.0f : 88.0f) * s;
        number(h.rounds > 999 ? 999 : h.rounds, end, cy + 3.0f * s, 32.0f * s, 3, c);
        const Rgba grey = {0.70f, 0.74f, 0.73f, h.rounds >= 0 && spare ? 0.95f * a : 0.0f};
        const Corner stroke[4] = {{end + 6.4f * s, cy - 1.0f * s, 0.5f, 0.5f, grey}, {end + 7.6f * s, cy - 1.0f * s, 0.5f, 0.5f, grey}, {end + 3.6f * s, cy + 12.0f * s, 0.5f, 0.5f, grey}, {end + 2.4f * s, cy + 12.0f * s, 0.5f, 0.5f, grey}};
        to.quad(kSGlow, kOver, stroke);
        const int n = h.spare > 999 ? 999 : h.spare;
        number(n, end + (7.0f + 8.3f * (n > 99 ? 3.0f : n > 9 ? 2.0f : 1.0f)) * s, cy + 6.5f * s, 19.5f * s, 3, grey);
        const Rgba ever = {grey.r, grey.g, grey.b, h.spare == -2 ? grey.a : 0.0f};  // (endless: two rings side by side)
        for (int i = 0; i < 2; i++) {
            const float x = end + (12.0f + 7.0f * (float) i) * s;
            arc(kSRound, kOver, x, cy + 6.5f * s, 3.2f * s, 1.3f * s, 0.0f, 1.0f, ever);
        }
        if (h.cell >= 0) {
            to.owner(who(kWhoHud, 8 + h.cell));
            // (the quick shot's two: the right hand's as always but smaller, the left hand's its mirror image; the one that fires in gold)
            const float p = clamp01(h.pair), w = (66.0f - 18.0f * p) * s, off = 21.0f * p * s;
            for (int i = 0; i < 4; i++) {
                const bool left_ = i > 1, shade_ = (i & 1) == 0, fires = p > 0.3f && h.step >= 0 && (h.step == 1) == left_;
                const float x = cx + 63.0f * s + (left_ ? -off : off) + (shade_ ? 1.0f : 0.0f), y = cy + 36.0f * s + (shade_ ? 1.0f : 0.0f), by = a * (left_ ? p : 1.0f);
                shape(h.cell, x, y, left_ ? -w : w, w * 0.5f, shade_ ? Rgba{0.0f, 0.0f, 0.0f, 0.55f * by} : fires ? Rgba{1.0f, 0.84f, 0.50f, by} : Rgba{0.90f, 0.93f, 0.92f, 0.95f * by});
            }
        }
        if (h.quick >= 0.0f) {  // three marks: right, left, right; an empty one fills up again
            to.owner(who(kWhoHud, 7));
            for (int i = 0; i < 3; i++) {
                const float x = cx + (41.0f + 15.5f * (float) i) * s, y = cy + 58.0f * s, w = 13.0f * s, high = 3.4f * s, full = h.step < 0 ? clamp01(h.quick - (float) i) : i <= h.step ? 0.0f : clamp01(h.quick - (float) (i - h.step - 1));  // (in a burst: fired, firing, to come)
                const bool now = h.step == i;
                const Rgba back = {0.35f, 0.38f, 0.38f, 0.55f * a}, on = now ? Rgba{1.0f, 0.84f, 0.50f, a} : full >= 1.0f ? Rgba{0.90f, 0.93f, 0.92f, 0.92f * a} : Rgba{0.62f, 0.66f, 0.65f, 0.75f * a};
                const Rgba glow = {1.0f, 0.80f, 0.40f, now ? 0.60f * a : 0.0f};
                rect(kSGlow, kAdd, x - 6.0f * s, y - 8.0f * s, x + w + 6.0f * s, y + high + 8.0f * s, 0.0f, 0.0f, 1.0f, 1.0f, glow, glow);
                flat(kOver, x, y, x + w, y + high, back, back);
                flat(kOver, x, y, x + w * (now ? 1.0f : full), y + high, on, on);
            }
        }
        if (h.knife > 0) {
            to.owner(who(kWhoHud, 6));
            const float f = clamp01(h.flash), x = cx + 63.0f * s, y = cy + 73.0f * s, g = (1.0f + 0.16f * f) * s;
            const Rgba glow = {1.0f, 0.88f, 0.62f, 0.85f * f * a};
            const Rgba steel = {0.90f + 0.10f * f, 0.93f + 0.05f * f, 0.92f, (h.knife >= 3 || f > 0.0f ? 1.0f : h.knife == 2 ? 0.95f : 0.42f) * a};
            rect(kSGlow, kAdd, x - 52.0f * g, y - 26.0f * g, x + 52.0f * g, y + 26.0f * g, 0.0f, 0.0f, 1.0f, 1.0f, glow, glow);
            // the grip, the guard, the blade and its point
            rounded(kSRound, kOver, x - 27.0f * g, y - 3.0f * g, x - 7.0f * g, y + 3.0f * g, 1.6f * g, steel, steel);
            flat(kOver, x - 6.4f * g, y - 5.0f * g, x - 4.6f * g, y + 5.0f * g, steel, steel);
            const Corner blade[4] = {{x - 4.0f * g, y - 3.0f * g, 0.5f, 0.5f, steel}, {x + 17.0f * g, y - 3.0f * g, 0.5f, 0.5f, steel}, {x + 28.0f * g, y + 1.6f * g, 0.5f, 0.5f, steel}, {x - 4.0f * g, y + 3.0f * g, 0.5f, 0.5f, steel}};
            to.quad(kSGlow, kOver, blade);
            // the light along the ring in that moment
            const Rgba rim = {1.0f, 0.93f, 0.78f, f * a};
            arc(kSGlow, kAdd, cx, cy, 58.0f * s, 14.0f * s, 0.25f, 276.0f / 360.0f, rim);
        }
        if (h.ashley >= 0.0f) {
            to.owner(who(kWhoHud, 4 + (h.touch ? 1 : 0)));
            const float x = cx + 118.0f * s, y = cy + 66.0f * s, m = 0.40f * s;
            const Rgba back = {0.02f, 0.03f, 0.03f, 0.45f * a};
            rect(kSGlow, kOver, x - 26.0f * s, y - 26.0f * s, x + 26.0f * s, y + 26.0f * s, 0.0f, 0.0f, 1.0f, 1.0f, back, back);
            lifeLine(x, y, m, h.ashley, h.ashleyLevel, h.beat, a);
            disk(x, y - 3.2f * s, 2.7f * s, Rgba{0.90f, 0.93f, 0.92f, 0.9f * a});  // (a head and shoulders)
            rounded(kSRound, kOver, x - 4.6f * s, y + 0.4f * s, x + 4.6f * s, y + 6.2f * s, 2.6f * s, Rgba{0.90f, 0.93f, 0.92f, 0.9f * a}, Rgba{0.90f, 0.93f, 0.92f, 0.9f * a});
        }
    }
    // a round disc of one colour (the round corners' picture is too square for it)
    void disk(float cx, float cy, float r, Rgba c)
    {
        for (int i = 0; i < 12; i++) {
            const float a0 = kTau * (float) i / 12.0f, a1 = kTau * ((float) i + 0.5f) / 12.0f, a2 = kTau * ((float) i + 1.0f) / 12.0f;
            const Corner q[4] = {{cx, cy, 0.5f, 0.5f, c}, {cx + cosf(a0) * r, cy + sinf(a0) * r, 0.5f, 0.5f, c}, {cx + cosf(a1) * r, cy + sinf(a1) * r, 0.5f, 0.5f, c}, {cx + cosf(a2) * r, cy + sinf(a2) * r, 0.5f, 0.5f, c}};
            to.quad(kSGlow, kOver, q);
        }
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
