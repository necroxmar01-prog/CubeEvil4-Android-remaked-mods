// "Leon visual del Remake" (DevJunior, 20.12.2026: "quiero que quede idéntico el remake y también su sistema de
// movimiento como de apuntado"; port/docs/remake-leon-plan.md): a mod pack's leon/remake.dat (the remake branch of the
// mods, CubeEvil4 Studio's studio_remake_leon.inc) is the Leon that is seen. The game's Leon (the GameCube skeleton)
// keeps running unseen for the game's logic; patch 0996 (trans.cpp commonModelTrans) hands his draw here, and this draws
// the remake's model on its own skeleton through GX in his place, with the matrices, the lights and the fog the game
// set for him. In the cutscenes (STA_EVENT) the game's Leon (the pack's GC version) is drawn as before.
//
// Step RL2: the remake's bind pose (its own skeleton, skinned on the CPU: the pose's bones times their bind pose's
// inverse). The clips come with RL3.

#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "model.h"
#include "gx.h"
#include "re4_runtime.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

// a growable array on malloc (the game modules' runtime takes no standard containers)
template <typename T> struct Arr {
    T* p = nullptr;
    size_t n = 0;
    void resize(size_t k)
    {
        T* q = (T*) realloc(p, (k ? k : 1) * sizeof(T));
        if (!q) {
            abort();
        }
        if (k > n) {
            memset((void*) (q + n), 0, (k - n) * sizeof(T));
        }
        p = q, n = k;
    }
    void clear() { free(p), p = nullptr, n = 0; }
    void push_back(const T& v) { resize(n + 1), p[n - 1] = v; }
    T* data() { return p; }
    size_t size() const { return n; }
    bool empty() const { return n == 0; }
    T& operator[](size_t i) { return p[i]; }
    const T& operator[](size_t i) const { return p[i]; }
    T* begin() { return p; }
    T* end() { return p + n; }
};

struct Bone {
    char name[60];
    int parent;
    float bind[12];  // 3 x 4 rows, the bind pose in the world (metres)
    float inv[12];   // its inverse
};

struct Vtx {
    float pos[3], nrm[3], uv[2];
    unsigned char bone[4], weight[4];
};

struct Tex {
    int w, h;
    void* data;  // in the mods' place: the graphics processor reads it there
};

struct Model {
    Arr<Bone> bones;
    Arr<Vtx> verts;
    Arr<unsigned> tris;  // a, b, c, material
    Arr<int> matTex;
    Arr<Tex> tex;
    Arr<float> pose;     // per bone 3 x 4: the bones now (metres, the model's space)
    Arr<float> skinPos, skinNrm, skinK;
    void clear() { bones.clear(), verts.clear(), tris.clear(), matTex.clear(), tex.clear(), pose.clear(), skinPos.clear(), skinNrm.clear(), skinK.clear(); }
};

Model gModel;
char gLoaded[1600];  // the file gModel holds ("" none)
bool gFailed;        // that file did not read
int gLogged;

void inverse34(const float* m, float* out)
{
    // rotation part transposed (rotation and uniform scale: by the columns' squared lengths), translation turned back
    float s[3];
    for (int c = 0; c < 3; c++) {
        s[c] = m[0 * 4 + c] * m[0 * 4 + c] + m[1 * 4 + c] * m[1 * 4 + c] + m[2 * 4 + c] * m[2 * 4 + c];
        if (s[c] <= 0.0f) {
            s[c] = 1.0f;
        }
    }
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            out[r * 4 + c] = m[c * 4 + r] / s[r];
        }
    }
    for (int r = 0; r < 3; r++) {
        out[r * 4 + 3] = -(out[r * 4 + 0] * m[3] + out[r * 4 + 1] * m[7] + out[r * 4 + 2] * m[11]);
    }
}

void mul34(const float* a, const float* b, float* out)
{
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++) {
            out[r * 4 + c] = a[r * 4 + 0] * b[0 * 4 + c] + a[r * 4 + 1] * b[1 * 4 + c] + a[r * 4 + 2] * b[2 * 4 + c] +
                             (c == 3 ? a[r * 4 + 3] : 0.0f);
        }
    }
}

unsigned rd32(const unsigned char* p)
{
    return (unsigned) p[0] | (unsigned) p[1] << 8 | (unsigned) p[2] << 16 | (unsigned) p[3] << 24;
}

bool load(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f) {
        re4_log("remake leon: %s does not open", path);
        return false;
    }
    Arr<unsigned char> b;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size > 0) {
        b.resize((size_t) size);
        if (fread(b.data(), 1, b.size(), f) != b.size()) {
            b.clear();
        }
    }
    fclose(f);
    struct Free {
        Arr<unsigned char>& b;
        ~Free() { b.clear(); }
    } freeAtEnd{b};
    if (b.size() < 48 || memcmp(b.data(), "RLD1", 4) != 0 || rd32(&b[4]) != 1) {
        re4_log("remake leon: %s is no leon/remake.dat of version 1", path);
        return false;
    }
    const unsigned nb = rd32(&b[8]), nv = rd32(&b[12]), nt = rd32(&b[16]), nm = rd32(&b[20]), ntx = rd32(&b[24]);
    const unsigned ob = rd32(&b[28]), ov = rd32(&b[32]), ot = rd32(&b[36]), om = rd32(&b[40]), otx = rd32(&b[44]);
    if (nb == 0 || nb > 255 || (size_t) ob + nb * 112ull > b.size() || (size_t) ov + nv * 40ull > b.size() ||
        (size_t) ot + nt * 16ull > b.size() || (size_t) om + nm * 4ull > b.size() || otx > b.size()) {
        re4_log("remake leon: %s is cut short", path);
        return false;
    }
    gModel.clear();
    Model& m = gModel;
    m.bones.resize(nb);
    for (unsigned i = 0; i < nb; i++) {
        Bone& o = m.bones[i];
        const unsigned char* p = &b[ob + i * 112];
        memcpy(o.name, p, 60);
        o.name[59] = 0;
        o.parent = (int) rd32(p + 60);
        memcpy(o.bind, p + 64, 48);
        inverse34(o.bind, o.inv);
        if (o.parent >= (int) i) {
            re4_log("remake leon: bone %u (%s) before its parent", i, o.name);
            gModel.clear();
            return false;
        }
    }
    m.verts.resize(nv);
    memcpy(m.verts.data(), &b[ov], nv * sizeof(Vtx));
    m.tris.resize(nt * 4);
    memcpy(m.tris.data(), &b[ot], nt * 16);
    for (unsigned i = 0; i < nt * 4; i++) {
        if ((i & 3) < 3 ? m.tris[i] >= nv : m.tris[i] >= nm) {
            re4_log("remake leon: triangle %u out of range", i / 4);
            gModel.clear();
            return false;
        }
    }
    m.matTex.resize(nm);
    memcpy(m.matTex.data(), &b[om], nm * 4);
    // the textures: one block of the mods' place for all of them (it has few blocks), each 32-aligned
    size_t total = 0;
    for (int pass = 0; pass < 2; pass++) {
        size_t at = otx, put = 0;
        unsigned char* place = nullptr;
        if (pass == 1) {
            if (!total) {
                break;
            }
            place = (unsigned char*) re4_mod_place_alloc((unsigned long) total, "the remake Leon's textures");
            if (!place) {
                gModel.clear();
                return false;
            }
            re4_mod_place_keep(place);
        }
        for (unsigned i = 0; i < ntx; i++) {
            if (at + 8 > b.size()) {
                gModel.clear();
                return false;
            }
            Tex t;
            t.w = b[at] | b[at + 1] << 8;
            t.h = b[at + 2] | b[at + 3] << 8;
            const unsigned bytes = rd32(&b[at + 4]);
            at = (at + 8 + 31) & ~(size_t) 31;
            if (at + bytes > b.size() || t.w < 8 || t.h < 8 || t.w > 1024 || t.h > 1024) {
                re4_log("remake leon: texture %u is cut short", i);
                gModel.clear();
                return false;
            }
            if (pass == 1) {
                t.data = place + put;
                memcpy(t.data, &b[at], bytes);
                m.tex.push_back(t);
            }
            put = (put + bytes + 31) & ~(size_t) 31;
            at = (at + bytes + 31) & ~(size_t) 31;
        }
        total = put;
    }
    for (size_t q = 0; q < m.matTex.size(); q++) {
        if (m.matTex[q] >= (int) m.tex.size()) {
            m.matTex[q] = -1;
        }
    }
    m.pose.resize(nb * 12);
    for (unsigned i = 0; i < nb; i++) {
        memcpy(&m.pose[i * 12], m.bones[i].bind, 48);
    }
    m.skinPos.resize(nv * 3);
    m.skinNrm.resize(nv * 3);
    m.skinK.resize(nb * 12);
    re4_log("remake leon: %s: %u bones, %u vertices, %u triangles, %u textures", path, nb, nv, nt, ntx);
    return true;
}

// the vertices in the pose (gModel.pose), linear blend of up to 4 bones
void skin()
{
    Model& m = gModel;
    const size_t nb = m.bones.size();
    float* k = m.skinK.data();
    for (size_t i = 0; i < nb; i++) {
        mul34(&m.pose[i * 12], m.bones[i].inv, &k[i * 12]);
    }
    for (size_t v = 0; v < m.verts.size(); v++) {
        const Vtx& x = m.verts[v];
        float p[3] = {0, 0, 0}, n[3] = {0, 0, 0};
        for (int j = 0; j < 4; j++) {
            if (!x.weight[j]) {
                continue;
            }
            const float w = x.weight[j] * (1.0f / 255.0f);
            const float* a = &k[(x.bone[j] < nb ? x.bone[j] : 0) * 12];
            for (int r = 0; r < 3; r++) {
                p[r] += w * (a[r * 4] * x.pos[0] + a[r * 4 + 1] * x.pos[1] + a[r * 4 + 2] * x.pos[2] + a[r * 4 + 3]);
                n[r] += w * (a[r * 4] * x.nrm[0] + a[r * 4 + 1] * x.nrm[1] + a[r * 4 + 2] * x.nrm[2]);
            }
        }
        const float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (int r = 0; r < 3; r++) {
            m.skinPos[v * 3 + r] = p[r];
            m.skinNrm[v * 3 + r] = l > 1e-6f ? n[r] / l : (r == 1 ? 1.0f : 0.0f);
        }
    }
}

bool ready()
{
    const char* path = re4_mod_remake_leon_path();
    if (!path || !path[0]) {
        return false;
    }
    if (strcmp(path, gLoaded) != 0) {
        snprintf(gLoaded, sizeof gLoaded, "%s", path);
        gFailed = !load(path);
    }
    return !gFailed && !gModel.verts.empty();
}

}  // namespace

// Patch 0996 (trans.cpp commonModelTrans, at its start): 1 = Leon drawn here (the game's parts are not drawn), 0 = the
// game draws the model as before. viewMat: the view the game draws with (the camera's, or the shadow's).
extern "C" int re4_remake_leon_draw(void* model, void* view, int flag)
{
    cModel* m = (cModel*) model;
    if (!m || m != (cModel*) pPL || !pG || StaFlagChk(pG, STA_EVENT) || !ready()) {
        return 0;
    }
    Model& r = gModel;
    skin();
    // the model's space: the game's Leon's (his root's matrix), the remake's metres in the game's millimetres
    Mtx scale, world, mv, rot, inv, nrm;
    PSMTXScale(scale, 1000.0f, 1000.0f, 1000.0f);
    PSMTXConcat(m->mat, scale, world);
    PSMTXConcat(*(Mtx*) view, world, mv);
    PSMTXConcat(*(Mtx*) view, m->mat, rot);
    PSMTXInverse(rot, inv);
    PSMTXTranspose(inv, nrm);
    GXLoadPosMtxImm(mv, 0);
    GXLoadNrmMtxImm(nrm, 0);
    GXSetCurrentMtx(0);
    // the texture times the lit colour (the lights LightSetModel gave him); no blending, both sides drawn
    const GXColor white = {255, 255, 255, 255};
    GXSetChanMatColor(4, white);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(0, 1, 4, 60);  // GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY
    GXSetNumIndStages(0);
    GXSetTevDirect(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, 4);  // GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0
    GXSetTevOp(0, 0);           // GX_MODULATE
    GXSetBlendMode(0, 4, 5, 0);
    GXSetAlphaCompare(7, 0, 1, 7, 0);
    GXSetCullMode(0);
    GXClearVtxDesc();
    GXSetVtxDesc(9, 1);   // GX_VA_POS, GX_DIRECT
    GXSetVtxDesc(10, 1);  // GX_VA_NRM
    GXSetVtxDesc(13, 1);  // GX_VA_TEX0
    GXSetVtxAttrFmt(0, 9, 1, 4, 0);   // GX_POS_XYZ, GX_F32
    GXSetVtxAttrFmt(0, 10, 0, 4, 0);  // GX_NRM_XYZ, GX_F32
    GXSetVtxAttrFmt(0, 13, 1, 4, 0);  // GX_TEX_ST, GX_F32
    const size_t nt = r.tris.size() / 4;
    size_t i = 0;
    while (i < nt) {
        const unsigned mat = r.tris[i * 4 + 3];
        size_t j = i;
        while (j < nt && r.tris[j * 4 + 3] == mat) {
            j++;
        }
        const int t = mat < r.matTex.size() ? r.matTex[mat] : -1;
        GXTexObj obj;
        if (t >= 0) {
            GXInitTexObj(&obj, r.tex[(size_t) t].data, (u16) r.tex[(size_t) t].w, (u16) r.tex[(size_t) t].h, 14, 1, 1, 0);
            GXLoadTexObj(&obj, 0);
            GXSetTevOp(0, 0);  // GX_MODULATE
        } else {
            GXSetTevOrder(0, 0xFF, 0xFF, 4);
            GXSetTevOp(0, 4);  // GX_PASSCLR
        }
        for (size_t a = i; a < j;) {
            const size_t n = j - a > 20000 ? 20000 : j - a;  // GXBegin counts in 16 bits
            GXBegin(0x90, 0, (u16) (n * 3));                  // GX_TRIANGLES
            for (size_t q = a; q < a + n; q++) {
                for (int c = 0; c < 3; c++) {
                    const unsigned v = r.tris[q * 4 + (size_t) c];
                    GXPosition3f32(r.skinPos[v * 3], r.skinPos[v * 3 + 1], r.skinPos[v * 3 + 2]);
                    GXNormal3f32(r.skinNrm[v * 3], r.skinNrm[v * 3 + 1], r.skinNrm[v * 3 + 2]);
                    GXTexCoord2f32(r.verts[v].uv[0], r.verts[v].uv[1]);
                }
            }
            a += n;
        }
        if (t < 0) {
            GXSetTevOrder(0, 0, 0, 4);
        }
        i = j;
    }
    if (gLogged < 1) {
        gLogged++;
        re4_log("remake leon: drawn in Leon's place (%zu triangles, bind pose, shadow pass %d)", nt, flag & 1);
    }
    return 1;
}

// For the runtime test (RE4_TEST_REMAKE_LEON): the file read as the game reads it, the bind pose skinned; 1 = read.
extern "C" int re4_remake_leon_test(const char* path, int* bones, int* verts, int* tris, int* tex, float* height)
{
    re4_mod_remake_leon_path_set(path);
    const int ok = ready() ? 1 : 0;
    if (ok) {
        skin();
        float lo = 1e9f, hi = -1e9f;
        for (size_t v = 0; v < gModel.verts.size(); v++) {
            const float y = gModel.skinPos[v * 3 + 1];
            lo = y < lo ? y : lo, hi = y > hi ? y : hi;
        }
        *bones = (int) gModel.bones.size(), *verts = (int) gModel.verts.size(), *tris = (int) (gModel.tris.size() / 4);
        *tex = (int) gModel.tex.size(), *height = hi - lo;
    }
    re4_mod_remake_leon_path_set("");
    return ok;
}
