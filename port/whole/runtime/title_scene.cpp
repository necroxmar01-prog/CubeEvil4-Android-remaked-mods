// The title menu's living picture (DevJunior, 26.12.2026: "quitar este efecto del menú, quiero que se parezca al remake, pero sin
// serlo, un gift interminable que abarque ser un Remaster"; the scene shown to him as a film the same day: "Me parece
// bien"), compiled with the game's flags into libre4_main; patch 1047 asks it.
//
// Behind the title's logo and menu the game moves five copies of one painted picture sideways (title.cpp titleLoop: the
// units 1..5 of the class IDC_TITLE, unit 6 what they hang on). While the main menu runs (titleMain), the first of them to be drawn draws a
// forest at night instead (runtime/title_scene_draw.h: a path between trees, moonlight in the mist, leaves and grass in the wind;
// an own work, made by port/tools/title_forest.cpp and title_scene.py, in data/title-scene.bin) and the others nothing. (Until his
// "es muy diferente" the same evening flat shapes in brown: a chapel, a lantern, crows.) The menu, the
// copyright line and the logos before them stay the disc's. It fades with the units it stands for.
//
// (26.12.2026, his report: "no aparece el menú nuevo") That moving picture is the title of who has finished the game
// (EXT_HARD_MODE: title.dat's layout 7); before, the title has another layout (6) with a still picture, whose units the code
// does not name, and titleLoop never runs. With the scene the title always takes layout 7 (re4_title_scene_wanted). The
// title's units are told to the log once, with what each shows.
//
// The pictures (4 MB as the graphics chip reads them) lie in the mods' place (runtime/mod_place.cpp) from the title's first
// picture until kKeep frames after its last. Without room there the title shows the game's own picture.
//   RE4_TITLE_SCENE=0   the game's own picture
#include "types.h"
#include "global.h"
#include "id_sys.h"
#include "light.h"
#include "gx.h"
#include "camera.h"
#include "trans_ot.h"
#include "title_inflate.h"
#include "title_scene_draw.h"
#include "title_menu.h"

#include <atomic>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern "C" void re4_card_watch(void);  // card_list.cpp
extern "C" void re4_log(const char* fmt, ...);
extern "C" void re4_title_menu_tick(void);  // title_menu.cpp
extern "C" void re4_title_menu_off(void);
extern "C" int re4_title_menu_main(int hard, int* load);
extern "C" int re4_title_menu_frame(int cursor, int state);
extern "C" void* re4_mod_place_alloc(unsigned long size, const char* what);  // runtime/mod_place.cpp
extern "C" int re4_mod_em_release(const void* p);
extern "C" void re4_add_frame_hook(void (*hook)(unsigned));                   // runtime/pad.cpp
extern "C" int re4_hud_corner_rows(int* top, int* bottom);                     // runtime/picture.cpp
extern "C" float re4_view_camera_aspect(void);
extern "C" int re4_gx_wide_now(void);
extern "C" float re4_hud_stretch(void);                                         // runtime/picture.cpp

extern "C" int re4_card_desk(unsigned char* to);                                 // runtime/card_list.cpp
extern "C" void re4_card_shots(unsigned char* to);                               // runtime/card_list.cpp
extern "C" int re4_card_screen_open(void);                                       // runtime/memcard.cpp

extern "C" const unsigned char* re4_title_scene_data(unsigned* size);           // runtime/title_scene_file.cpp

namespace {

using namespace titlescene;

const int kKeep = 60;  // frames the masks stay after the last picture (the graphics thread may still read them)

struct Pic {
    int w, h, format;
    GXTexObj tex;
};
// The forest lies apart from the other screens' pictures (DevJunior, 27.12.2026: "cuando regreso de la pantalla de cargar ahora
// tarda un poco"): with one place for both, each change unpacked all of it anew, twice a frame while both were still drawn
struct Place {
    u8* at;
    int set;          // which pictures lie there: load's
    bool refused;     // no place for it: the game's own picture
    int idle;         // frames since its last picture
    Pic pic[kPics];
} gPlaces[3];         // the forest's; the others'; the life ring's, which stands beside the others
Place& placeOf(int set);
Pic* gPic = gPlaces[0].pic;   // of the pictures loaded or drawn now
int gHold;        // frames the scene still stands though titleMain does not run
int gKeepOpen;    // frames the options or the card screen still count as shown
int gLoop;        // frames the title's menu still counts as running
unsigned gFrame, gDrawn = ~0u;
time_t gStart;

unsigned word(const unsigned char* p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (unsigned) p[3] << 24;
}

bool gHaveWords;
u8* gShots;       // the saved games' pictures, 0 without
bool gShotsOld;   // they are to be read anew
float gAt;  // the scene's seconds as drawn last
float gView[4] = {195.0f, 1245.0f, 0.0f, kHigh};  // what of the design the screen showed last

// the file's pictures and the soft light in the place `to` (0: only their size); the bytes, 0 when the file is not whole.
// `set`: which pictures; the soft light and the round corners go with each
enum { kPanel, kForest, kCard, kCrossOnly, kCrossSet, kLifeRing };
Place& placeOf(int set) { return gPlaces[set == kForest ? 0 : set == kLifeRing ? 2 : 1]; }
unsigned load(u8* to, int set = kForest)
{
    gPic = placeOf(set).pic;
    unsigned size = 0;
    const unsigned char* p = re4_title_scene_data(&size);
    if (size < 8 || memcmp(p, "TSC2", 4) || word(p + 4) != kFilePics) {
        return 0;
    }
    unsigned at = 8, out = 0;
    for (int i = 0; i < kPics; i++) {
        Pic& m = gPic[i];
        unsigned bytes = 64 * 64, packed = 0;
        int ww = 8, wh = 8;
        const bool cross = set == kCrossOnly || set == kCrossSet || set == kLifeRing;
        if ((set != kForest && (i < kFilePics || i == kWords)) || ((i == kCardWords || i == kShots || i == kDesk) && set != kCard) ||
            (i == kOptionWords && (set == kCard || set == kCrossOnly || set == kLifeRing)) || (i == kIcons && !cross) || (i == kHudRing) != (set == kLifeRing && i >= kHudRing)) {
            continue;
        }
        if (i < kFilePics) {
            if (size - at < 16) {
                return 0;
            }
            m.format = p[at] | p[at + 1] << 8;
            m.w = p[at + 2] | p[at + 3] << 8;
            m.h = p[at + 4] | p[at + 5] << 8;
            bytes = word(p + at + 8);
            packed = word(p + at + 12);
            at += 16;
            const unsigned texels = (unsigned) (m.w * m.h);
            const unsigned want = m.format == 0 || m.format == 0xE ? texels / 2 : m.format == 1 ? texels : m.format == 6 ? texels * 4 : 0;
            if (m.w <= 0 || m.w > 1024 || m.h <= 0 || m.h > 1024 || (m.w & 7) || (m.h & 7) || !want || bytes != want || packed > size - at) {
                return 0;
            }
        } else if (i == kWords) {  // (without them a corner of nothing, and the game's own menu)
            bytes = re4_title_words(to ? to + out : 0, &ww, &wh);
            gHaveWords = bytes != 0;
            m.w = ww;
            m.h = wh;
            m.format = 0;
            bytes = bytes ? bytes : 32;
        } else if (i == kOptionWords || i == kCardWords) {
            bytes = (i == kCardWords ? re4_card_words : re4_option_words)(to ? to + out : 0, &ww, &wh);
            m.w = ww;
            m.h = wh;
            m.format = 0;
            bytes = bytes ? bytes : 32;
        } else if (i == kIcons) {
            m.w = 1024;
            m.h = 256;
            m.format = 0;
            bytes = 1024 * 256 / 2;
            if (to && !re4_shortcut_icons(to + out)) {
                return 0;
            }
        } else if (i == kHudRing) {
            bytes = re4_hud_ring_picture(to ? to + out : 0, &ww, &wh);
            m.w = ww;
            m.h = wh;
            m.format = 6;
            if (!bytes) {
                return 0;
            }
        } else if (i == kDesk) {
            m.w = 1024;
            m.h = 472;
            m.format = 4;
            bytes = 1024 * 472 * 2;
            if (to && !re4_card_desk(to + out)) {
                return 0;
            }
        } else if (i == kShots) {  // (RGB565)
            m.w = 640;
            m.h = 440;
            m.format = 4;
            bytes = 640 * 440 * 2;
            if (to) gShots = to + out;
        } else {
            m.w = m.h = 64;
            m.format = 1;
        }
        if (to) {
            if (i < kFilePics) {
                if (!inflate(p + at, packed, to + out, bytes)) {
                    return 0;
                }
            } else if (i != kWords && i != kOptionWords && i != kCardWords && i != kShots && i != kIcons && i != kDesk && i != kHudRing) {
                for (int k = 0; k < 64 * 64; k++) {  // blocks of 8 x 4
                    const int x = k % 64, y = k / 64;
                    to[out + (y / 4 * 8 + x / 8) * 32 + (y & 3) * 8 + (x & 7)] = re4_title_made(i, x, y);
                }
            }
            // GX_REPEAT where a picture goes on (the ground along the way), else GX_CLAMP
            GXInitTexObj(&m.tex, to + out, (u16) m.w, (u16) m.h, m.format, i == kMist ? 1 : 0, i == kMist || i == kGround ? 1 : 0, 0);
            GXInitTexObjLOD(&m.tex, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);  // GX_LINEAR
        }
        at += packed;
        out += (bytes + 31) & ~31u;
    }
    return out;
}

// The title's other units: the disc's lettering (the figure, the words, their glow) lies in the middle, the copyright line low
// in the picture; 1 for the lettering. The place is the drawn one: 0 the middle, 240 the upper edge of the 448 rows.
const float kCopyright = -125.0f;

// The app's "Title logo" (DevJunior, 26.12.2026: both, to choose from): 1 the disc's own lettering, 0 ours; -1 not told yet
// (RE4_TITLE_LOGO=disc from the start)
std::atomic<int> gDiscLogo(-1);

bool discLogo()
{
    const int now = gDiscLogo.load();
    if (now >= 0) {
        return now != 0;
    }
    static const char* v = getenv("RE4_TITLE_LOGO");
    return v && strcmp(v, "disc") == 0;
}

int discsLogo(const ID_UNIT* u)
{
    if (discLogo()) {
        return 0;
    }
    float y = 0.0f;
    for (int i = 0; i < 4; i++) {
        Vec at, corner = u->ver[i];
        PSMTXMultVec(*(Mtx*) &u->mat, &corner, &at);
        y += at.y * 0.25f;
    }
    return y > kCopyright ? 1 : 0;
}

bool switchedOff()
{
    const char* v = getenv("RE4_TITLE_SCENE");
    return v && v[0] == '0';
}

// what the title is made of, for the reports (once)
void tellUnits()
{
    static bool told;
    if (told) {
        return;
    }
    told = true;
    const int max = *(const s32*) &IdSys;  // m_maxId (private, the first word)
    for (int i = 0, n = 0; i < max && IdSys.m_IdUnit && n < 40; i++) {
        const ID_UNIT& u = IdSys.m_IdUnit[i];
        if (u.be_flag == 0xFF || u.classNo != IDC_TITLE) {
            continue;
        }
        n++;
        re4_log("title: unit %d type %d parent %d flags %02x picture %02x/%d mask %02x way %d/%d %.0fx%.0f at %.0f %.0f %.0f alpha %.0f", u.markNo, u.type,
                u.pParent ? u.pParent->markNo : -1, u.be_flag, u.texId, u.texNo, u.tex_flag & 1 ? u.maskId : 0xFF, u.trans_type, u.blend_type,
                (double) u.size_W, (double) u.size_H, (double) u.pos.x, (double) u.pos.y, (double) u.pos.z, (double) u.col[3]);
    }
}

void hookFrames();
bool ready(int set)
{
    hookFrames();
    Place& p = placeOf(set);
    gPic = p.pic;
    if (p.at && p.set == set) {
        return true;
    }
    if (p.refused) {
        return false;
    }
    if (p.at) {
        re4_mod_em_release(p.at);
    }
    timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    const unsigned size = switchedOff() ? 0 : load(0, set);
    const char* const what = set == kForest ? "the title's scene" : set == kCard ? "the saved games" : set == kLifeRing ? "the life ring" : set >= kCrossOnly ? "the shortcuts" : "the options' panel";
    p.at = size ? (u8*) re4_mod_place_alloc(size, what) : 0;
    Place& other = gPlaces[&p == gPlaces ? 1 : 0];
    if (size && !p.at && other.at && set != kLifeRing) {  // (no room for both)
        re4_mod_em_release(other.at);
        other.at = 0;
        p.at = (u8*) re4_mod_place_alloc(size, what);
    }
    if (p.at && !load(p.at, set)) {
        re4_mod_em_release(p.at);
        p.at = 0;
    }
    p.set = set;
    p.idle = 0;
    gShotsOld = true;
    if (!gPlaces[1].at || gPlaces[1].set != kCard) {
        gShots = 0;
    }
    p.refused = p.at == 0;
    if (p.at) {
        GXInvalidateTexAll();
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    re4_log("%s: %s (%u bytes, %d ms)", set == kForest ? "title" : set == kCard ? "saved games" : set == kLifeRing ? "hud" : set >= kCrossOnly ? "shortcuts" : "options", !p.at ? "the game's own picture" : set == kForest ? "the forest behind the menu" : "ours", size,
            (int) ((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000));
    return p.at != 0;
}

void frameHook(unsigned)
{
    gFrame++;
    re4_title_menu_tick();
    if (re4_card_screen_open() && !(pG->CardStatus & 0x80)) {
        gHold = 0;  // (the title's units are gone)
        gKeepOpen = 60;
        re4_title_menu_seen();
    }
    if (gHold > 0) {
        gHold--;
    } else if (gLoop > 0) {
        gLoop--;
    }
    if (gKeepOpen > 0 && --gKeepOpen == 0) {
        gPlaces[0].refused = gPlaces[1].refused = gPlaces[2].refused = false;
    }
    for (Place& p : gPlaces) {
        if (!p.at || ++p.idle <= kKeep || gKeepOpen != 0) {
            continue;
        }
        // (DevJunior, 31.12.2026: "que se carguen desde el inicio y ya queden") the life ring and the shortcuts stay for the whole
        // game: they were read anew after every event and every use of the cross
        if (p.set == kLifeRing || p.set == kCrossOnly || p.set == kCrossSet) {
            p.idle = kKeep;
            continue;
        }
        re4_mod_em_release(p.at);
        p.at = 0;
        if (&p != gPlaces) {
            if (&p == gPlaces + 1) gShots = 0;
            continue;
        }
        re4_log("title: the forest put away");
    }
}

u8 byteOf(f32 v)
{
    return (u8) (clamp01(v) * 255.0f + 0.5f);
}

// the quads to the graphics chip, those of one stuff and blending together
struct ToGx {
    enum { kMost = 128 };
    Corner c[kMost][4];
    int n, stuff, blend, loaded, kind, mixed, quads;

    // how the chip mixes a kind (titlescene::Stuff): one step, or a second one with the second picture
    void setKind(int k)
    {
        kind = k;
        GXSetNumTevStages(k == kMask || k == kFloor ? 1 : 2);
        GXSetTevOrder(0, 0, 0, 4);                          // the picture and GX_COLOR0A0
        if (k == kMask) {
            GXSetTevColorIn(0, 0xF, 0xF, 0xF, 0xA);         // the corners' colour
            GXSetTevAlphaIn(0, 7, 4, 5, 7);                 // the mask times their alpha
        } else if (k == kFloor || k == kThing) {
            GXSetTevColorIn(0, 8, 0xA, 0xB, 0xF);           // from the picture to the corners' colour by their alpha
            GXSetTevAlphaIn(0, 7, 7, 7, 1);                 // (GX_TEVREG0: whole)
            if (k == kThing) {
                GXSetTevOrder(1, 1, 1, 4);
                GXSetTevColorIn(1, 0xF, 0xF, 0xF, 0);
                GXSetTevAlphaIn(1, 7, 7, 7, 4);             // its shape
                GXSetTevColorOp(1, 0, 0, 0, 1, 0);
                GXSetTevAlphaOp(1, 0, 0, 0, 1, 0);
            }
        } else {
            GXSetTevColorIn(0, 0xF, 8, 0xA, 0xF);           // the picture times the corners' colour
            GXSetTevAlphaIn(0, 7, 7, 7, 5);                 // their alpha
            GXSetTevOrder(1, 1, 1, 4);                      // the second picture
            if (k == kFarWood) {
                GXSetTevColorIn(1, 0xF, 0, 8, 0xF);         // times the soft light, twice
                GXSetTevAlphaIn(1, 7, 7, 7, 0);
            } else {
                GXSetTevColorIn(1, 0xF, 0xF, 0xF, 0);
                GXSetTevAlphaIn(1, 7, 0, 4, 7);             // times its shape
            }
            GXSetTevColorOp(1, 0, 0, k == kFarWood ? 1 : 0, 1, 0);
            GXSetTevAlphaOp(1, 0, 0, 0, 1, 0);
        }
        GXSetTevColorOp(0, 0, 0, 0, 1, 0);
        GXSetTevAlphaOp(0, 0, 0, 0, 1, 0);
    }

    void flush()
    {
        if (!n) {
            return;
        }
        if (stuff != loaded) {
            const Stuff& s = kStuff[stuff];
            if (s.kind != kind) {
                setKind(s.kind);
            }
            GXLoadTexObj(&gPic[s.pic].tex, 0);
            if (s.kind != kMask && s.kind != kFloor) {
                GXLoadTexObj(&gPic[s.second].tex, 1);
            }
            loaded = stuff;
        }
        if (blend != mixed) {
            GXSetBlendMode(1, 4, blend == kAdd ? 1 : 5, 0);  // GX_BL_SRCALPHA with GX_BL_ONE / GX_BL_INVSRCALPHA
            mixed = blend;
        }
        GXBegin(0x80, 0, (u16) (n * 4));  // GX_QUADS
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < 4; k++) {
                const Corner& a = c[i][k];
                re4_gx_put_f32(a.x);
                re4_gx_put_f32(a.y);
                GXColor4u8(byteOf(a.c.r), byteOf(a.c.g), byteOf(a.c.b), byteOf(a.c.a));
                GXTexCoord2f32(a.u, a.v);
            }
        }
        quads += n;
        n = 0;
    }
    // the quads that follow are this owner's (titlescene::kWho; patch 0137's tag, as the game's own objects carry one); its life
    // word says "an effect", so one that was not there in the picture before is drawn where it is
    void owner(int what)
    {
        flush();
        re4_gx_put_owner((unsigned) what, 0x43453454u, 0, what ? 0x7FFF0002u : ~0u);
    }
    void quad(int s, int b, const Corner q[4])
    {
        if (n == kMost || (n && (s != stuff || b != blend))) {
            flush();
        }
        stuff = s;
        blend = b;
        memcpy(c[n++], q, sizeof(c[0]));
    }
};
ToGx gTo;

// What is drawn: the scene with the title's lettering and menu, the scene behind the options, the options over the game's
// picture, or the glass behind the card screen's words (its upper and lower edge: gGlass)
enum { kTitle, kTitleOptions, kGameOptions, kCardGlass, kSavedGames, kShortcuts, kRingHud };
float gGlass[2];

// The scene over the whole picture; `shown` how far the units it stands for are faded in (0..1). The number of quads.
int drawScene(float t, float aspect, int rowTop, int rowBottom, float shown, int what = kTitle)
{
    Scene<ToGx> scene = {gTo, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, what == kTitle && !discLogo(), what != kTitle || discLogo() ? 0 : re4_title_menu(t),
                         what == kTitleOptions || what == kGameOptions ? re4_options(t) : 0,
                         what == kSavedGames ? re4_card_saved(t) : 0,
                         what == kShortcuts ? re4_cross() : 0, what == kRingHud ? re4_hud_ring() : 0};
    const float rows = (float) (rowBottom - rowTop);
    // `aspect` is the whole 448 rows' width to their height; the screen may show fewer of them
    view(&scene.left, &scene.right, &scene.top, &scene.bottom, aspect * 448.0f / rows, (float) rowTop / rows, (float) (448 - rowBottom) / rows);
    gView[0] = scene.left, gView[1] = scene.right, gView[2] = scene.top, gView[3] = scene.bottom;
    Mtx44 proj;
    Mtx m;
    C_MTXOrtho(proj, scene.top, scene.bottom, scene.left, scene.right, 0.0f, -100.0f);
    GXSetProjection(proj, 1);                     // GX_ORTHOGRAPHIC
    PSMTXIdentity(m);
    GXLoadPosMtxImm(m, 0);                        // GX_PNMTX0
    GXSetCurrentMtx(0);
    GXSetAlphaCompare(7, 0, 1, 7, 0);             // GX_ALWAYS
    GXSetZMode(0, 7, 0);                          // no depth test, no depth write
    GXSetColorUpdate(1);
    GXSetCullMode(0);                             // GX_CULL_NONE
    GXSetNumChans(1);
    GXSetChanCtrl(4, 0, 0, 1, 0, 0, 2);           // GX_COLOR0A0 from the vertex colour
    PSMTXIdentity(m);
    GXLoadTexMtxImm(m, 0x1E, 1);                  // GX_TEXMTX0, GX_MTX2x4
    GXLoadTexMtxImm(m, 0x21, 1);
    GXSetNumTexGens(2);
    GXSetTexCoordGen(0, 1, 4, 0x1E);              // GX_TG_MTX2x4 of GX_TG_TEX0
    GXSetTexCoordGen(1, 1, 4, 0x21);              // the same place in the second picture
    GXSetNumIndStages(0);
    GXSetTevDirect(0);
    GXSetTevDirect(1);
    GXColor whole = {0, 0, 0, 255};
    GXSetTevColor(1, whole);                      // GX_TEVREG0
    GXClearVtxDesc();
    GXSetVtxDesc(9, 1);                           // GX_VA_POS, GX_DIRECT
    GXSetVtxDesc(0xB, 1);                         // GX_VA_CLR0
    GXSetVtxDesc(0xD, 1);                         // GX_VA_TEX0
    GXSetVtxAttrFmt(0, 9, 0, 4, 0);               // GX_POS_XY, GX_F32
    GXSetVtxAttrFmt(0, 0xB, 1, 5, 0);             // GX_CLR_RGBA, GX_RGBA8
    GXSetVtxAttrFmt(0, 0xD, 1, 4, 0);             // GX_TEX_ST, GX_F32
    gTo.n = gTo.quads = 0;
    gTo.loaded = gTo.kind = gTo.mixed = -1;
    if (what == kRingHud) {
        // (DevJunior's pictures of 31.12.2026: "El Hud no queda bien posicionado", half of the ring under the edge) its corner is
        // that of the rows the screen shows, not of the 448 the picture has
        const float above = (float) rowTop / rows, below = (float) (448 - rowBottom) / rows;
        scene.bottom -= below * (scene.bottom - scene.top) / (1.0f + above + below);
    }
    if (what == kCardGlass) {
        const float edge = (scene.right - scene.left) * 0.035f;
        gTo.owner(who(kWhoCard));
        scene.glass(scene.left + edge, gGlass[0], scene.right - edge, gGlass[1], 0.97f * clamp01(shown));
        const Rgba gold = {0.93f, 0.74f, 0.41f, 0.70f * clamp01(shown)};
        scene.flat(kOver, scene.left + edge, gGlass[0] + 14.0f, scene.left + edge + 3.0f, gGlass[1] - 14.0f, gold, gold);
        shown = 1.0f;
    } else if (what == kShortcuts) {
        scene.cross();
        shown = 1.0f;
    } else if (what == kRingHud) {
        scene.hud();
        shown = 1.0f;
    } else if (what == kSavedGames) {
        scene.desk(t);
        if (scene.saved) scene.savedGames(t);
        shown = 1.0f;
    } else if (what == kGameOptions) {
        scene.over(t, shown);
        shown = 1.0f;
    } else {
        scene.draw(t);
    }
    if (shown < 0.998f) {
        const Rgba dark = {0.0f, 0.0f, 0.0f, 1.0f - clamp01(shown)};
        scene.flat(kOver, scene.left, scene.top, scene.right, scene.bottom, dark, dark);
    }
    gTo.owner(0);  // (nobody's from here on)
    return gTo.quads;
}

// `what` over the picture as it shows now
void drawNow(float shown, int what)
{
    gPlaces[what == kTitle || what == kTitleOptions ? 0 : what == kRingHud ? 2 : 1].idle = 0;
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (!gStart) {
        gStart = now.tv_sec;
    }
    CameraCurrentProjection();  // (as before every unit: a picture's first projection tells the renderer its shape)
    int top = 0, bottom = 448;
    re4_hud_corner_rows(&top, &bottom);
    // (DevJunior's picture of 27.12.2026, "no se ve igual al concepto": with "Stretched" everything of ours stood 1.22 too wide)
    const float aspect = (re4_gx_wide_now() == 1 ? re4_view_camera_aspect() : 4.0f / 3.0f) * re4_hud_stretch();
    const float t = (float) ((now.tv_sec - gStart) % 3600) + (float) now.tv_nsec * 1e-9f;
    gAt = t;
    drawScene(t, aspect > 1.0f && aspect < 5.0f ? aspect : 4.0f / 3.0f, top, bottom, shown, what);
    GXSetNumTevStages(1);
    GXSetNumTexGens(1);
    LightMgr.setFog();
}

void hookFrames()
{
    static bool hooked;
    if (!hooked) {
        hooked = true;
        re4_add_frame_hook(frameHook);
        re4_card_watch();
    }
}

// The card screen (DevJunior, 27.12.2026: the same look, "solo mantener un poco el estilo de la máquina de escribir"): the
// typewriter stays, in a lamp's warm light; beside it our list (card_list.cpp), our glass instead of the bars behind the words.
// The list of the saved games (card_list.cpp) comes after the machine and before the glass, whichever of the two callers is first
void savedGames()
{
    if (gDrawn != gFrame && !discLogo() && ready(kCard)) {
        gDrawn = gFrame;
        if (gShots && gShotsOld) {
            gShotsOld = false;
            re4_card_shots(gShots);
            GXInvalidateTexAll();
        }
        drawNow(1.0f, kSavedGames);
    }
}

// 1: the unit is drawn
int card(const ID_UNIT* u)
{
    const int c = u->classNo;
    if (c == IDC_SSCRN_NEAR_1 && u->markNo <= 1 && ready(kCard)) {
        float y0 = 1e9f, y1 = -1e9f;
        for (int i = 0; i < 4; i++) {
            Vec at, corner = u->ver[i];
            PSMTXMultVec(*(Mtx*) &u->mat, &corner, &at);
            y0 = at.y < y0 ? at.y : y0;
            y1 = at.y > y1 ? at.y : y1;
        }
        // (240 the upper edge of the 448 rows, -240 the lower one; the design is as high as they are)
        const float a = kHigh * (0.5f - y1 / 480.0f), b = kHigh * (0.5f - y0 / 480.0f);
        if (b - a < 60.0f) {
            return 0;  // (not the bars we know)
        }
        savedGames();
        gGlass[0] = a < 8.0f ? 8.0f : a;
        gGlass[1] = b > kHigh - 8.0f ? kHigh - 8.0f : b;
        drawNow(u->col[3] / 255.0f, kCardGlass);
        return 1;
    }
    if ((c == IDC_SSCRN_FAR_0 || (c >= IDC_NUM_00 && c < IDC_NUM_00 + 7)) && ready(kCard)) {
        return 1;  // (the game's list: ours stands there)
    }
    static const float by[3] = {1.0f, 0.86f, 0.68f};
    if (c == IDC_SSCRN_NEAR_0) {
        for (int i = 0; i < 3; i++) {
            ((ID_UNIT*) u)->col[i] *= by[i];  // (IDSystem::move works them out anew every frame)
        }
    }
    return 0;
}

}  // namespace

extern "C" {

// shortcuts.cpp, called by the order table: the cross in the field, or in the case with its words
void re4_cross_draw(int assign)
{
    if (ready(assign ? kCrossSet : kCrossOnly)) {
        drawNow(1.0f, kShortcuts);
    }
}

// hud_ring.cpp: another pack's picture, or a new room: asked anew
void re4_hud_ring_fresh(int other)
{
    gPlaces[2].refused = false;
    if (other && gPlaces[2].at) {
        gPlaces[2].idle = kKeep;  // (put away at the next frame, read again after it)
        gPlaces[2].set = -1;
    }
}

// ... it shows anew: asked anew for a place
void re4_cross_fresh(void)
{
    gPlaces[1].refused = false;
}

void re4_card_shots_changed(void)
{
    gShotsOld = true;
}

// Patch 1052 (card.cpp screenTrans): the order table's entry for the list, over the machine (type 0xF, number 2) and with the
// bars behind the messages (number 1)
void re4_card_list_queue(void)
{
    static int none;
    if (!discLogo()) {
        AddOtDirect(0xF, &none, (void (*)()) savedGames, 1, 0x1000, 0, 0.0f);
    }
}

// options_menu.cpp, while the options are open: the panel's pictures stay, the few touch buttons show
void re4_title_scene_keep(void)
{
    hookFrames();
    gKeepOpen = 60;
    re4_title_menu_seen();
}

// Patch 1051 (title.cpp: before the card screen, and as the title goes): titleMain does not run any more, and the title's units
// are still drawn, until the next screen puts them away. Without this the disc's picture and menu showed for that moment
// (DevJunior, 27.12.2026: "en cargar partida muestra un vistazo de la interfaz anterior").
void re4_title_scene_hold(void)
{
    if (gLoop > 0) {
        gHold = 900;
    }
}

// Patch 1047 (title.cpp titleSet, titleMain): 1 when the title takes the layout with the moving picture though the game is not
// finished yet, because the scene stands in for it
int re4_title_scene_wanted(void)
{
    static int wanted = -1;
    if (wanted < 0) {
        wanted = !switchedOff() && load(0) > 0;
    }
    return wanted;
}

// title_menu.cpp: the scene shows with our lettering, so the menu can be ours
int re4_title_own_menu(void)
{
    return re4_title_scene_wanted() && gHaveWords && !gPlaces[0].refused && !discLogo();
}

// options_menu.cpp: the disc's own look is chosen
int re4_title_classic(void)
{
    return discLogo();
}

void re4_title_view(float* left, float* right, float* top, float* bottom)
{
    *left = gView[0], *right = gView[1], *top = gView[2], *bottom = gView[3];
}

// Patch 1047 (title.cpp titleSet, and titleMain every frame): the title with the moving picture is on the screen
void re4_title_scene_loop(void)
{
    hookFrames();
    gHold = 0;
    if (gLoop == 0) {
        gPlaces[0].refused = false;  // the title comes anew: asked anew
    }
    gLoop = 4;
}

// core_api.cpp "title:disc" / "title:own", any thread
void re4_title_logo(int disc)
{
    if (gDiscLogo.exchange(disc ? 1 : 0) != (disc ? 1 : 0)) {
        re4_log("title: the lettering %s", disc ? "of the disc" : "CubeEvil 4");
    }
}

// Patch 1047 (id_sys.cpp IdGeneralTrans, before a unit is drawn): 1 when the scene stands in for it
int re4_title_scene(const ID_UNIT* u)
{
    if (re4_hud_ring_unit(u->classNo)) {  // (the pack's life ring stands in for the game's)
        static unsigned drawn = ~0u;
        if (!ready(kLifeRing)) {
            return 0;
        }
        if (drawn != gFrame) {
            drawn = gFrame;
            drawNow(1.0f, kRingHud);
        }
        return 1;
    }
    if (u->classNo != IDC_TITLE && re4_card_screen_open()) {
        return (pG->CardStatus & 0x80) || discLogo() ? 0 : card(u);  // (0x80: a save without the screen)
    }
    const int options = re4_options_shown();  // 1 from the title, 2 over the game
    if (options && (u->classNo == IDC_OPTION || u->classNo == IDC_OPTION_BG || (options == 1 && u->classNo == IDC_EVENT))) {
        if (!ready(options == 1 ? kForest : kPanel)) {
            re4_options_refused();
            return 0;
        }
        if (gDrawn != gFrame) {
            gDrawn = gFrame;
            drawNow(options == 1 ? 1.0f : re4_options_in(), options == 1 ? kTitleOptions : kGameOptions);
        }
        return 1;
    }
    if (gLoop <= 0 || (u->classNo != IDC_TITLE && u->classNo != IDC_TITLE_MENU) || !ready(kForest)) {
        return 0;
    }
    if (u->classNo == IDC_TITLE_MENU) {
        return re4_title_own_menu() && re4_title_menu(gAt) != 0;  // ours stands in for the game's words
    }
    if (u->markNo < 1 || u->markNo > 5) {
        return discsLogo(u);  // the scene has its own lettering
    }
    gPlaces[0].idle = 0;
    if (gDrawn == gFrame) {
        return 1;  // another copy of the painted picture
    }
    gDrawn = gFrame;
    tellUnits();
    drawNow(u->col[3] / 255.0f, kTitle);
    return 1;
}

// The runtime test: the title's units as the game hands them over; bits: 1 the scene not wanted, 2 taken before the title
// loops, 4 the picture's copies (1..5) or the disc's lettering not taken, 8 the copyright line or another class taken,
// 0x10 the disc's lettering taken though it is chosen
int re4_title_scene_units_test(void)
{
    int bad = re4_title_scene_wanted() ? 0 : 1;
    ID_UNIT u;
    memset(&u, 0, sizeof(u));
    u.be_flag = 1;
    u.classNo = IDC_TITLE;
    u.markNo = 1;
    u.col[3] = 255.0f;
    gLoop = 0;
    bad |= re4_title_scene(&u) ? 2 : 0;
    re4_title_scene_loop();
    gDrawn = gFrame;  // (drawn already: nothing goes to the graphics chip here)
    PSMTXIdentity(u.mat);
    const int was = gDiscLogo.exchange(1);  // (the disc's lettering chosen: only the picture's copies are taken)
    for (int i = 0; i < 12; i++) {
        u.markNo = (u8) i;
        bad |= (re4_title_scene(&u) != 0) == (i >= 1 && i <= 5) ? 0 : 0x10;
    }
    gDiscLogo = 0;
    for (int i = 0; i < 12; i++) {
        u.markNo = (u8) i;
        u.mat[1][3] = -20.0f;
        bad |= re4_title_scene(&u) ? 0 : 4;
        u.mat[1][3] = -168.0f;  // where the copyright line stands (his picture of 26.12.2026)
        bad |= (re4_title_scene(&u) != 0) == (i >= 1 && i <= 5) ? 0 : 8;
    }
    gDiscLogo = was;
    u.markNo = 1;
    u.classNo = IDC_TITLE_MENU;
    bad |= re4_title_scene(&u) ? 8 : 0;
    gLoop = 0;
    gDrawn = ~0u;
    // the forest stays while the saved games are drawn, and back: nothing is unpacked again
    gLoop = 4;
    const bool both = ready(kForest) && ready(kCard);
    const u8* const at[2] = {gPlaces[0].at, gPlaces[1].at};
    bad |= !both || (ready(kForest) && ready(kCard) && at[0] == gPlaces[0].at && at[1] == gPlaces[1].at && gPic == gPlaces[1].pic) ? 0 : 0x20;
    gLoop = 0;
    gShots = 0;
    for (Place& p : gPlaces) {
        if (p.at) re4_mod_em_release(p.at);
        p.at = 0;
        p.refused = false;
    }
    return bad;
}

// The runtime test (tests/gx_probe.cpp): picture `which` (0..3: several times and shapes) drawn, its quads; the masks are
// unpacked with the first and put away with -1. -1 the file is not whole, -2 no place for it.
int re4_title_scene_test(int which)
{
    static u8* place;
    if (which < 0) {
        const int had = place != 0;
        re4_mod_em_release(place);
        place = 0;
        return had;
    }
    if (!place) {
        const int set = which == 24 ? kLifeRing : which >= 20 && which < 23 ? kCrossSet : (which >= 16 && which < 20) || which == 23 ? kCard : kForest;
        const unsigned size = load(0, set);
        place = size ? (u8*) re4_mod_place_alloc(size, "the title's scene (test)") : 0;
        if (!place || load(place, set) != size) {
            return size ? -2 : -1;
        }
        GXInvalidateTexAll();
    }
    if (which >= 100) {  // (a series, 1/30 s apart, the title's own menu with its light on the way down)
        int first = 0;
        if (which == 100) {
            re4_title_menu_main(0, &first);
        }
        re4_title_menu_frame((which - 100) / 14, 1);
        return drawScene(20.0f + (float) (which - 100) / 30.0f, 1.7778f, 0, 448, 1.0f);
    }
    if (which == 24) {  // the life ring with all it can show
        return drawScene(14.0f, 1.7778f, 0, 448, 1.0f, kRingHud);
    }
    if (which >= 20 && which < 23) {  // the shortcut cross in the field, in the case, and its row beside the commands
        re4_shortcut_try(which - 20);
        return drawScene(14.0f, 1.7778f, 0, 448, 1.0f, kShortcuts);
    }
    if ((which >= 17 && which < 20) || which == 23) {  // the saved games, with the question, with the details, with "load it?"
        re4_card_list_test(which == 23 ? 4 : which - 16);
        if (gShots) re4_card_shots(gShots);
        const int quads = drawScene(14.0f, 1.7778f, 0, 448, 1.0f, kSavedGames);
        re4_card_list_test(0);
        return quads;
    }
    if (which >= 10 && which < 20) {  // the options: 10..14 from the title, 15 the question over the game's picture, 16 the card's glass
        gGlass[0] = 318.0f, gGlass[1] = 580.0f;
        re4_options_try(which < 15 ? which - 10 : 1, which == 15);
        const int quads = drawScene(14.0f, 1.7778f, 0, 448, 1.0f, which < 15 ? kTitleOptions : which == 15 ? kGameOptions : kCardGlass);
        re4_options_try(-1, 0);
        return quads;
    }
    int load = 0;  // (pictures 1 and 3 with the title's own menu)
    if (which & 1) {
        re4_title_menu_main(which == 3, &load);
    }
    struct Off {
        ~Off() { re4_title_menu_off(); }
    } off;
    static const float kShape[4][3] = {{4.0f / 3.0f, 0, 448}, {4.0f / 3.0f, 56, 392}, {1.6667f, 56, 392}, {1.6667f, 56, 392}};
    const float* s = kShape[which & 3];
    return drawScene(3.0f + 61.7f * (float) which, s[0], (int) s[1], (int) s[2], which == 3 ? 0.5f : 1.0f);
}

}  // extern "C"
