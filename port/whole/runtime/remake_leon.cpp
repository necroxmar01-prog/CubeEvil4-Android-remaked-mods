// "Leon visual del Remake" (DevJunior, 20.12.2026: "quiero que quede idéntico el remake y también su sistema de
// movimiento como de apuntado"; port/docs/remake-leon-plan.md): a mod pack's leon/remake.dat (the remake branch of the
// mods, CubeEvil4 Studio's studio_remake_leon.inc) is the Leon that is seen. The game's Leon (the GameCube skeleton)
// keeps running unseen for the game's logic; patch 0996 (trans.cpp commonModelTrans) hands his draw here, and this draws
// the remake's model on its own skeleton through GX in his place, with the matrices, the lights and the fog the game
// set for him. In the cutscenes (STA_EVENT) the game's Leon (the pack's GC version) is drawn as before.
//
// Step RL2: the remake's model on its own skeleton, skinned on the CPU (the pose's bones times their bind pose's inverse).
// Step RL3: a pack's leon/clips.dat (port/tools/remake_clips.py: the 2023 game's clips as they are) played on that
// skeleton by name: stand, walk, jog, dash after the game's Leon's speed, cross-faded, the clip's pace after his; the
// root's travel and turn are the game's (his position and facing), the clip's root is left out. Without clips: the
// bind pose.

#include "shop_file.h"
#include "types.h"
#include "global.h"
#include "main.h"
#include "player.h"
#include "model.h"
#include "gx.h"
#include "re4_runtime.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>

extern "C" unsigned re4_rt_shadow_frame_no(void);  // rt_shadow.cpp: Render's frames
extern "C" int re4_move_gait(void);
extern "C" int re4_move_now(float* frame);
extern "C" int re4_move_routine(int which);
extern "C" int re4_move_holds(void);              // locomotion.cpp: 0 nothing, 1 a weapon, 2 a handgun
extern "C" float re4_move_arms_layered(void);      // locomotion.cpp: his arms under the stance's / carry's layer        // locomotion.cpp: the game's Leon's r_no_0 / r_no_1         // locomotion.cpp: the game's Leon's remake movement, its frame                // locomotion.cpp: walk 1, jog 2, sprint 3, -1 unknown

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
    // (DevJunior, 20.12.2026, video 129782: "se ve muy robotizada… menos fps que el juego", several Leons) skinned as the
    // game skins its figures: each vertex on one matrix of the GX matrix palette (its weights, in 16ths, as one blended
    // matrix: a "combo"), at most 10 a draw. The app's 60 FPS pictures blend those matrices between two game pictures;
    // vertices skinned on the CPU were not blended (a pose 30 a second) and found no partner draw (doubled Leons).
    Arr<unsigned long long> comboKey;  // per combo: 4 x (bone 8 bits, weight 4 bits) as built by comboOf
    Arr<unsigned> vertCombo;           // per vertex: its combo
    Arr<float> comboMtx;               // per combo 3 x 4: the blended matrix this frame
    struct Batch {
        unsigned mat, first, count;  // its material, its first triangle and how many
        unsigned n;                  // combos loaded
        unsigned combo[10];
        unsigned dl, dlSize;  // its display list in dlBlock: offset, bytes (32-aligned)
    };
    // (21.12.2026, video 129807: the sound distorted while standing) the vertices as the game's figures have them: arrays
    // the graphics processor reads (big-endian, in the mods' place) and a display list per draw, built once; a picture
    // sends only the matrices and the calls (before: 41 000 vertices of floats through the FIFO, twice a picture)
    unsigned char* vtxBlock = nullptr;  // pos (12 bytes), nrm (12), uv (8) per vertex
    unsigned char* dlBlock = nullptr;
    Arr<Batch> batches;
    void clear() { bones.clear(), verts.clear(), tris.clear(), matTex.clear(), tex.clear(), pose.clear(), skinPos.clear(), skinNrm.clear(), skinK.clear(), comboKey.clear(), vertCombo.clear(), comboMtx.clear(), batches.clear(), vtxBlock = nullptr, dlBlock = nullptr; }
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

// the vertex's weights in 16ths (summing to 16, the largest takes the rounding) with their bones, as one key
unsigned long long comboOf(const Vtx& x, unsigned nb)
{
    int w[4], sum = 0, big = 0;
    for (int j = 0; j < 4; j++) {
        w[j] = (x.weight[j] * 16 + 127) / 255;
        sum += w[j];
        if (x.weight[j] > x.weight[big]) {
            big = j;
        }
    }
    w[big] += 16 - sum;
    // sorted by bone, empty ones out: the same weights in another order are the same matrix
    unsigned pair[4];
    int n = 0;
    for (int j = 0; j < 4; j++) {
        if (w[j] > 0) {
            pair[n++] = (unsigned) (x.bone[j] < nb ? x.bone[j] : 0) << 8 | (unsigned) (w[j] > 15 ? 0 : w[j]);
        }
    }
    for (int a = 1; a < n; a++) {
        for (int b = a; b > 0 && pair[b - 1] > pair[b]; b--) {
            const unsigned t = pair[b - 1];
            pair[b - 1] = pair[b], pair[b] = t;
        }
    }
    unsigned long long key = 0;
    for (int j = 0; j < 4; j++) {
        key = key << 16 | (j < n ? (unsigned long long) (pair[j] | 0x8000u) : 0ull);
    }
    return key;
}

int cmpKey(const void* a, const void* b)
{
    const unsigned long long x = *(const unsigned long long*) a, y = *(const unsigned long long*) b;
    return x < y ? -1 : x > y ? 1 : 0;
}

void buildBatches(Model& m)
{
    const unsigned nb = (unsigned) m.bones.size();
    const size_t nv = m.verts.size();
    Arr<unsigned long long> keys;
    keys.resize(nv);
    for (size_t v = 0; v < nv; v++) {
        keys[v] = comboOf(m.verts[v], nb);
    }
    m.comboKey.resize(nv);
    memcpy(m.comboKey.data(), keys.data(), nv * sizeof(unsigned long long));
    qsort(m.comboKey.data(), nv, sizeof(unsigned long long), cmpKey);
    size_t u = 0;
    for (size_t i = 0; i < nv; i++) {
        if (i == 0 || m.comboKey[i] != m.comboKey[u - 1]) {
            m.comboKey[u++] = m.comboKey[i];
        }
    }
    m.comboKey.resize(u);
    m.comboMtx.resize(u * 12);
    m.vertCombo.resize(nv);
    for (size_t v = 0; v < nv; v++) {
        size_t lo = 0, hi = u;
        while (lo + 1 < hi) {
            const size_t mid = (lo + hi) / 2;
            if (m.comboKey[mid] <= keys[v]) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        m.vertCombo[v] = (unsigned) lo;
    }
    keys.clear();
    // the triangles in order (by material) into draws of at most 10 combos
    const size_t nt = m.tris.size() / 4;
    Model::Batch cur;
    memset(&cur, 0, sizeof cur);
    bool open = false;
    for (size_t t = 0; t < nt; t++) {
        const unsigned mat = m.tris[t * 4 + 3];
        unsigned need[3];
        int nn = 0;
        for (int c = 0; c < 3; c++) {
            const unsigned k = m.vertCombo[m.tris[t * 4 + (size_t) c]];
            bool have = false;
            for (unsigned j = 0; j < cur.n && open; j++) {
                have |= cur.combo[j] == k;
            }
            for (int j = 0; j < nn; j++) {
                have |= need[j] == k;
            }
            if (!have) {
                need[nn++] = k;
            }
        }
        if (open && (cur.mat != mat || cur.n + (unsigned) nn > 10)) {
            m.batches.push_back(cur);
            open = false;
        }
        if (!open) {
            memset(&cur, 0, sizeof cur);
            cur.mat = mat, cur.first = (unsigned) t, open = true;
            nn = 0;
            for (int c = 0; c < 3; c++) {
                const unsigned k = m.vertCombo[m.tris[t * 4 + (size_t) c]];
                bool have = false;
                for (int j = 0; j < nn; j++) {
                    have |= need[j] == k;
                }
                if (!have) {
                    need[nn++] = k;
                }
            }
        }
        for (int j = 0; j < nn; j++) {
            cur.combo[cur.n++] = need[j];
        }
        cur.count++;
    }
    if (open) {
        m.batches.push_back(cur);
    }
    re4_log("remake leon: %zu weight combinations (16ths), %zu draws of at most 10 matrices", u, m.batches.size());
}

bool buildGx(Model& m)
{
    const size_t nv = m.verts.size();
    if (nv > 65535) {
        re4_log("remake leon: %zu vertices, more than 16-bit indices reach", nv);
        return false;
    }
    m.vtxBlock = (unsigned char*) re4_mod_place_alloc((unsigned long) (nv * 32), "the remake Leon's vertices");
    if (!m.vtxBlock) {
        return false;
    }
    re4_mod_place_keep(m.vtxBlock);
    unsigned char* pos = m.vtxBlock;
    unsigned char* nrm = m.vtxBlock + nv * 12;
    unsigned char* uv = m.vtxBlock + nv * 24;
    // array elements in host order (gx_decode.cpp: "direct data in the stream's byte order, array elements in host
    // order", as the game's models after their load); the display list's own bytes big-endian (21.12.2026, video
    // 129815: big-endian floats here drew shards over the whole picture)
    for (size_t v = 0; v < nv; v++) {
        memcpy(pos + v * 12, m.verts[v].pos, 12);
        memcpy(nrm + v * 12, m.verts[v].nrm, 12);
        memcpy(uv + v * 8, m.verts[v].uv, 8);
    }
    size_t total = 0;
    for (size_t b = 0; b < m.batches.size(); b++) {
        const size_t bytes = 3 + (size_t) m.batches[b].count * 3 * 7;
        m.batches[b].dl = (unsigned) total;
        m.batches[b].dlSize = (unsigned) ((bytes + 31) & ~(size_t) 31);
        total += m.batches[b].dlSize;
    }
    m.dlBlock = (unsigned char*) re4_mod_place_alloc((unsigned long) total, "the remake Leon's display lists");
    if (!m.dlBlock) {
        return false;
    }
    re4_mod_place_keep(m.dlBlock);
    memset(m.dlBlock, 0, total);  // the padding: GX_NOP
    for (size_t bi = 0; bi < m.batches.size(); bi++) {
        const Model::Batch& b = m.batches[bi];
        unsigned char* d = m.dlBlock + b.dl;
        const unsigned n = b.count * 3;
        *d++ = 0x90;  // GX_TRIANGLES, vertex format 0
        *d++ = (unsigned char) (n >> 8), *d++ = (unsigned char) n;
        for (unsigned q = b.first; q < b.first + b.count; q++) {
            for (int c = 0; c < 3; c++) {
                const unsigned v = m.tris[(size_t) q * 4 + (size_t) c];
                const unsigned k = m.vertCombo[v];
                unsigned slot = 0;
                while (slot + 1 < b.n && b.combo[slot] != k) {
                    slot++;
                }
                *d++ = (unsigned char) (slot * 3);
                for (int a = 0; a < 3; a++) {  // the position, the normal and the texture coordinate: the same index
                    *d++ = (unsigned char) (v >> 8), *d++ = (unsigned char) v;
                }
            }
        }
    }
    re4_log("remake leon: %zu vertices and %zu draws' display lists (%zu bytes) for the graphics processor", nv,
            m.batches.size(), total);
    return true;
}

bool load(const char* path)
{
    FILE* f = re4_mod_fopen(path);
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
    if (nb == 0 || nb > 127 || (size_t) ob + nb * 112ull > b.size() || (size_t) ov + nv * 40ull > b.size() ||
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
    buildBatches(m);
    if (!buildGx(m)) {
        gModel.clear();
        return false;
    }
    re4_log("remake leon: %s: %u bones, %u vertices, %u triangles, %u textures", path, nb, nv, nt, ntx);
    return true;
}

// the combos' matrices in the pose (gModel.pose)
void comboUpdate()
{
    Model& m = gModel;
    const size_t nb = m.bones.size();
    float* k = m.skinK.data();
    for (size_t i = 0; i < nb; i++) {
        mul34(&m.pose[i * 12], m.bones[i].inv, &k[i * 12]);
    }
    for (size_t c = 0; c < m.comboKey.size(); c++) {
        float* o = &m.comboMtx[c * 12];
        memset(o, 0, 48);
        const unsigned long long key = m.comboKey[c];
        for (int j = 0; j < 4; j++) {
            const unsigned pair = (unsigned) (key >> (16 * (3 - j))) & 0xFFFFu;
            if (!(pair & 0x8000u)) {
                continue;
            }
            const unsigned bone = (pair >> 8) & 0x7Fu, w4 = pair & 0xFu;
            const float w = (w4 ? (float) w4 : 16.0f) * (1.0f / 16.0f);
            const float* a = &k[(bone < nb ? bone : 0) * 12];
            for (int q = 0; q < 12; q++) {
                o[q] += w * a[q];
            }
        }
    }
}

// the vertices in the pose (gModel.pose), linear blend of up to 4 bones (the runtime test's)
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

// ---- the clips (leon/clips.dat) -------------------------------------------------------------------------------------

struct Clip {
    char name[44];
    int frames;
    int loop;
    float speed;                // metres a second its root travels
    const unsigned char* data;  // frames x bones x (s16 q[4], f32 t[3])
    const float* feet;          // per frame: the left foot ahead of the right, -1..1 (nullptr none)
    float period;               // frames of one stride pair (two steps), 0 none
};

struct Clips {
    Arr<unsigned char> file;
    int bones = 0;
    Arr<Clip> clip;
    Arr<int> map;          // per model bone: its clip bone, -1 none
    Arr<float> bindLocal;  // per model bone 3 x 4: its bind pose under its parent's
    char loaded[1600] = "";
    bool failed = false;
    void clear() { file.clear(), clip.clear(), map.clear(), bindLocal.clear(), bones = 0; }
};

Clips gClips;

struct Play {
    int cur = -1, prev = -1;
    float t = 0, prevT = 0, fade = 1;
    float px = 0, pz = 0;
    bool havePos = false;
    float speed = 0;  // metres a second, smoothed
    float stride = 0, lastFeet = 0;  // the game's Leon's feet: their largest gap lately (mm), the last share
    int locked = 0;                  // frames the clip has been in step with his feet
    unsigned frameNo = ~0u;          // Render's frame the clip last moved in
    int wantIs = -1, wantFor = 0;    // the clip the speed asks for lately, for how many pictures
    bool moving = false;             // he moves (with a margin: enters above 0.2 m/s, leaves below 0.1)
    int stillFor = 0;                // pictures he has not moved
    float fadeTime = 0.25f;          // the blend's length (s)
    int mirror = -1;                 // the game's Leon's movement mirrored (move.dat code), -1 none
    int lastCode = -1, lostFor = 0;  // the last one mirrored, pictures since the game's Leon left it
    bool lastLoop = false;
    int diag = 0, diagCode = -1;     // pictures still told (the walk starts' diagnosis)
    bool haveShown = false;          // shownQ/shownT hold the last picture's pose
    bool inertCapture = false;       // a mirrored clip just changed: take the difference this picture
    float inertE = 9, inertDur = 0.3f;  // its time (s) and length
    Arr<float> shownQ, shownT, offQ, offT;  // per model bone: the pose shown, the difference eased out
    // RL6, the live transfer (DevJunior, 21.12.2026: "avanza a la parte de las armas"): whatever the game's Leon plays
    // that the clips have not (aiming, shooting, reloading, the knife, dodges, hits), his parts' turns laid on the
    // remake's bones, so the hands hold his weapons where his hands hold them
    bool transfer = false, wasTransfer = false;
    bool calibrate = false;          // this picture both play the same remake movement: learn the offsets
    Arr<float> calQ;                 // per model bone: its turn in the model against the game's part's (quaternion)
    Arr<unsigned char> calN;         // per model bone: pictures learnt (0 none)
    int steady = 0;                  // pictures the same mirrored loop has played
    float gunW = 0, offW = 0;        // the right / left hand's weight on the game's hands (IK)
    float hipOff[3] = {0, 0, 0};     // the remake's hips against the game's (metres, in the model)
    int hipN = 0;
};

Play gPlay;

bool loadClips(const char* path)
{
    gClips.clear();
    FILE* f = re4_mod_fopen(path);
    if (!f) {
        re4_log("remake leon: %s does not open", path);
        return false;
    }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    Arr<unsigned char>& b = gClips.file;
    if (size > 0) {
        b.resize((size_t) size);
        if (fread(b.data(), 1, b.size(), f) != b.size()) {
            b.clear();
        }
    }
    fclose(f);
    if (b.size() < 24 || memcmp(b.data(), "RLC1", 4) != 0 || rd32(&b[4]) != 1) {
        re4_log("remake leon: %s is no leon/clips.dat of version 1", path);
        return false;
    }
    const unsigned nb = rd32(&b[8]), nc = rd32(&b[12]), ob = rd32(&b[16]), oc = rd32(&b[20]);
    if (!nb || nb > 255 || (size_t) ob + nb * 92ull > b.size() || (size_t) oc + nc * 64ull > b.size()) {
        re4_log("remake leon: %s is cut short", path);
        return false;
    }
    gClips.bones = (int) nb;
    for (unsigned k = 0; k < nc; k++) {
        const unsigned char* p = &b[oc + k * 64];
        Clip c;
        memcpy(c.name, p, 44);
        c.name[43] = 0;
        c.frames = (int) rd32(p + 44);
        c.loop = (int) rd32(p + 48);
        memcpy(&c.speed, p + 52, 4);
        const unsigned at = rd32(p + 60);
        if (c.frames < 1 || (size_t) at + (size_t) c.frames * nb * 20 > b.size()) {
            re4_log("remake leon: clip %u is cut short", k);
            return false;
        }
        c.data = &b[at];
        const unsigned fat = rd32(p + 56);
        c.feet = nullptr, c.period = 0;
        if (fat && (fat & 3) == 0 && (size_t) fat + (size_t) c.frames * 4 <= b.size()) {
            c.feet = (const float*) &b[fat];
            int cross = 0;
            for (int f = 0; f + 1 < c.frames; f++) {
                cross += (c.feet[f] < 0) != (c.feet[f + 1] < 0) ? 1 : 0;
            }
            c.period = cross >= 2 ? 2.0f * (float) c.frames / (float) cross : 0;
        }
        gClips.clip.push_back(c);
    }
    // the model's bones by name
    Model& m = gModel;
    gClips.map.resize(m.bones.size());
    gClips.bindLocal.resize(m.bones.size() * 12);
    int found = 0;
    for (size_t i = 0; i < m.bones.size(); i++) {
        gClips.map[i] = -1;
        for (unsigned j = 0; j < nb; j++) {
            if (strncmp((const char*) &b[ob + j * 92], m.bones[i].name, 60) == 0) {
                gClips.map[i] = (int) j;
                found++;
                break;
            }
        }
        const int par = m.bones[i].parent;
        if (par >= 0) {
            mul34(m.bones[(size_t) par].inv, m.bones[i].bind, &gClips.bindLocal[i * 12]);
        } else {
            memcpy(&gClips.bindLocal[i * 12], m.bones[i].bind, 48);
        }
    }
    re4_log("remake leon: %s: %u clips on %u bones, %d of the model's %zu bones played", path, nc, nb, found,
            m.bones.size());
    return true;
}

int clipNamed(const char* n)
{
    for (size_t k = 0; k < gClips.clip.size(); k++) {
        if (strcmp(gClips.clip[k].name, n) == 0) {
            return (int) k;
        }
    }
    return -1;
}

// a clip bone at time t (frames of 30): rotation (x, y, z, w) and translation
void sample(const Clip& c, int bone, float t, float q[4], float tr[3])
{
    const int n = c.frames;
    float ft = c.loop ? fmodf(t, (float) n) : (t < 0 ? 0 : t > n - 1 ? (float) (n - 1) : t);
    if (ft < 0) {
        ft += n;
    }
    const int f0 = (int) ft;
    const int f1 = c.loop ? (f0 + 1) % n : (f0 + 1 < n ? f0 + 1 : f0);
    const float a = ft - (float) f0;
    const int nb = gClips.bones;
    const unsigned char* p0 = c.data + ((size_t) f0 * (size_t) nb + (size_t) bone) * 20;
    const unsigned char* p1 = c.data + ((size_t) f1 * (size_t) nb + (size_t) bone) * 20;
    short s0[4], s1[4];
    float t0[3], t1[3];
    memcpy(s0, p0, 8), memcpy(s1, p1, 8), memcpy(t0, p0 + 8, 12), memcpy(t1, p1 + 8, 12);
    const float sign = s0[0] * s1[0] + s0[1] * s1[1] + s0[2] * s1[2] + s0[3] * s1[3] < 0 ? -1.0f : 1.0f;
    float l = 0;
    for (int k = 0; k < 4; k++) {
        q[k] = (s0[k] + (sign * s1[k] - s0[k]) * a) * (1.0f / 32767.0f);
        l += q[k] * q[k];
    }
    l = l > 0 ? 1.0f / sqrtf(l) : 1.0f;
    for (int k = 0; k < 4; k++) {
        q[k] *= l;
    }
    for (int k = 0; k < 3; k++) {
        tr[k] = t0[k] + (t1[k] - t0[k]) * a;
    }
}

void quatTo34(const float q[4], const float t[3], float* m)
{
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0] = 1 - 2 * (y * y + z * z), m[1] = 2 * (x * y - z * w), m[2] = 2 * (x * z + y * w), m[3] = t[0];
    m[4] = 2 * (x * y + z * w), m[5] = 1 - 2 * (x * x + z * z), m[6] = 2 * (y * z - x * w), m[7] = t[1];
    m[8] = 2 * (x * z - y * w), m[9] = 2 * (y * z + x * w), m[10] = 1 - 2 * (x * x + y * y), m[11] = t[2];
}

// RL6: the game's parts each remake bone follows (studio_convert.cpp rigDisc, the converter's own pairs; spine_0 and
// the palms / weapon bones left to the clip)
const struct {
    const char* re;
    int part;
} kTransfer[] = {{"hip", 17},       {"spine_0", 1},     {"spine_2", 2},     {"neck_0", 3},      {"head", 4},
                 {"r_shoulder", 5}, {"r_upperarm", 7},  {"r_forearm", 8},   {"r_hand", 10},     {"l_shoulder", 11},
                 {"l_upperarm", 13}, {"l_forearm", 14}, {"l_hand", 16},     {"r_thigh", 18},    {"r_shin", 19},
                 {"r_foot", 20},    {"r_toe", 21},      {"l_thigh", 22},    {"l_shin", 23},     {"l_foot", 24},
                 {"l_toe", 25}};

// the part a model bone follows, -1 none (bone names compared without case)
int transferPart(const char* name)
{
    for (const auto& t : kTransfer) {
        const char* a = name;
        const char* b = t.re;
        while (*a && *b && (char) tolower((unsigned char) *a) == *b) {
            a++, b++;
        }
        if (!*a && !*b) {
            return t.part;
        }
    }
    return -1;
}

bool armPart(int part)
{
    return (part >= 5 && part <= 16);
}

// 3 x 3 rotation (rows of a 3 x 4) -> quaternion x, y, z, w
void rotToQuat(const float* m, int stride, float q[4])
{
    const float m00 = m[0], m01 = m[1], m02 = m[2];
    const float m10 = m[stride], m11 = m[stride + 1], m12 = m[stride + 2];
    const float m20 = m[2 * stride], m21 = m[2 * stride + 1], m22 = m[2 * stride + 2];
    const float tr = m00 + m11 + m22;
    if (tr > 0) {
        const float r = sqrtf(tr + 1.0f) * 2.0f;
        q[3] = 0.25f * r, q[0] = (m21 - m12) / r, q[1] = (m02 - m20) / r, q[2] = (m10 - m01) / r;
    } else if (m00 > m11 && m00 > m22) {
        const float r = sqrtf(1.0f + m00 - m11 - m22) * 2.0f;
        q[3] = (m21 - m12) / r, q[0] = 0.25f * r, q[1] = (m01 + m10) / r, q[2] = (m02 + m20) / r;
    } else if (m11 > m22) {
        const float r = sqrtf(1.0f + m11 - m00 - m22) * 2.0f;
        q[3] = (m02 - m20) / r, q[0] = (m01 + m10) / r, q[1] = 0.25f * r, q[2] = (m12 + m21) / r;
    } else {
        const float r = sqrtf(1.0f + m22 - m00 - m11) * 2.0f;
        q[3] = (m10 - m01) / r, q[0] = (m02 + m20) / r, q[1] = (m12 + m21) / r, q[2] = 0.25f * r;
    }
}

void qmul(const float a[4], const float b[4], float r[4])
{
    const float x = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    const float y = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    const float z = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    const float w = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
    r[0] = x, r[1] = y, r[2] = z, r[3] = w;
}

// the game's part's turn in the model (inverse of his matrix's turn times the part's), as a quaternion; its place in
// the model in metres
bool gamePart(int no, float q[4], float pos[3])
{
    cModel* g = (cModel*) pPL;
    cParts* pt = g ? g->getPartsPtr(no) : nullptr;
    if (!pt) {
        return false;
    }
    float r[9];
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            r[i * 3 + j] = g->mat[0][i] * pt->mat[0][j] + g->mat[1][i] * pt->mat[1][j] + g->mat[2][i] * pt->mat[2][j];
        }
    }
    rotToQuat(r, 3, q);
    float d[3] = {pt->mat[0][3] - g->mat[0][3], pt->mat[1][3] - g->mat[1][3], pt->mat[2][3] - g->mat[2][3]};
    for (int i = 0; i < 3; i++) {
        pos[i] = (g->mat[0][i] * d[0] + g->mat[1][i] * d[1] + g->mat[2][i] * d[2]) * 0.001f;
    }
    return true;
}

bool clipsReady()
{
    const char* path = re4_mod_remake_clips_path();
    if (!path || !path[0]) {
        return false;
    }
    if (strcmp(path, gClips.loaded) != 0) {
        snprintf(gClips.loaded, sizeof gClips.loaded, "%s", path);
        gClips.failed = !loadClips(path);
        gPlay = Play();
    }
    return !gClips.failed && !gClips.clip.empty() && gClips.map.size() == gModel.bones.size();
}

// The clip for the game's Leon now, by his speed (metres a second)
// The clip for his speed (m/s) and gait (re4_move_gait). The bounds with margins against the clip held: the game's
// jog (about 3.6 m/s) and sprint (about 4.2) close together (DevJunior, video 129827, 21.12.2026: "cuando corre no se
// encuentra el loop", "movimientos erráticos cuando trota": the speed went back and forth across 4.0)
int want(float speed, bool moving, int gait, int cur)
{
    const char* n = "stand";
    if (moving) {
        if (gait >= 1) {
            n = gait == 3 ? "dash" : gait == 2 ? "jog" : "walk";
        } else {
            const char* c = cur >= 0 ? gClips.clip[(size_t) cur].name : "";
            const float up = 0.3f, down = -0.3f;
            const float m = !strcmp(c, "jog") || !strcmp(c, "dash") ? down : up;
            n = speed < 2.6f + m ? "walk" : speed < 4.0f + (!strcmp(c, "dash") ? down : up) ? "jog" : "dash";
        }
    }
    int k = clipNamed(n);
    if (k < 0) {
        k = clipNamed("stand");
    }
    return k;
}

bool sameName(const char* name, const char* low)
{
    while (*name && *low && (char) tolower((unsigned char) *name) == *low) {
        name++, low++;
    }
    return !*name && !*low;
}

// 1 a bone of the right hand's fingers or palm, 2 the left's, 0 another
int fingerOf(const char* name)
{
    if ((name[0] != 'R' && name[0] != 'L') || name[1] != '_') {
        return 0;
    }
    static const char* const kF[] = {"Thumb", "IndexF", "MiddleF", "RingF", "PinkyF", "Palm"};
    for (const char* f : kF) {
        if (!strncmp(name + 2, f, strlen(f))) {
            return name[0] == 'R' ? 1 : 2;
        }
    }
    return 0;
}

// q towards b by w (the short way, normalized)
void mixQuat(float q[4], const float b[4], float w)
{
    const float sg = q[0] * b[0] + q[1] * b[1] + q[2] * b[2] + q[3] * b[3] < 0 ? -1.0f : 1.0f;
    float l = 0;
    for (int k = 0; k < 4; k++) {
        q[k] += (sg * b[k] - q[k]) * w;
        l += q[k] * q[k];
    }
    l = l > 1e-12f ? 1.0f / sqrtf(l) : 1.0f;
    for (int k = 0; k < 4; k++) {
        q[k] *= l;
    }
}

// bone `j` and all below it turned by `q` (in the model) about j's place
void turnBelow(Model& m, size_t j, const float q[4])
{
    const float none[3] = {0, 0, 0};
    float r[12];
    quatTo34(q, none, r);
    const float c[3] = {m.pose[j * 12 + 3], m.pose[j * 12 + 7], m.pose[j * 12 + 11]};
    for (int k = 0; k < 3; k++) {
        r[k * 4 + 3] = c[k] - (r[k * 4] * c[0] + r[k * 4 + 1] * c[1] + r[k * 4 + 2] * c[2]);
    }
    for (size_t i = j; i < m.bones.size(); i++) {
        int a = (int) i;
        while (a > (int) j) {
            a = m.bones[(size_t) a].parent;
        }
        if (a != (int) j) {
            continue;
        }
        float t[12];
        mul34(r, &m.pose[i * 12], t);
        memcpy(&m.pose[i * 12], t, sizeof t);
    }
}

// the turn from direction a to b (any lengths)
void turnBetween(const float a[3], const float b[3], float q[4])
{
    const float l = sqrtf((a[0] * a[0] + a[1] * a[1] + a[2] * a[2]) * (b[0] * b[0] + b[1] * b[1] + b[2] * b[2]));
    q[0] = a[1] * b[2] - a[2] * b[1];
    q[1] = a[2] * b[0] - a[0] * b[2];
    q[2] = a[0] * b[1] - a[1] * b[0];
    q[3] = l + a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    const float n = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (n < 1e-9f) {
        q[0] = q[1] = q[2] = 0, q[3] = 1;
        return;
    }
    for (int k = 0; k < 4; k++) {
        q[k] /= n;
    }
}

// the arm u - f - h bent (two bones, the elbow's side kept) until the wrist h is at `at`, turned as `want` (null: as
// it is), by `w`
void bendArm(Model& m, size_t u, size_t f, size_t h, const float at[3], const float* want, float w)
{
    float to[3] = {at[0], at[1], at[2]};
    float s[3], e[3], c[3];
    for (int k = 0; k < 3; k++) {
        s[k] = m.pose[u * 12 + (size_t) k * 4 + 3];
        e[k] = m.pose[f * 12 + (size_t) k * 4 + 3];
        c[k] = m.pose[h * 12 + (size_t) k * 4 + 3];
        to[k] = c[k] + (to[k] - c[k]) * w;
    }
    float a = 0, b = 0, d = 0, along = 0, dir[3], side[3], sl = 0;
    for (int k = 0; k < 3; k++) {
        a += (e[k] - s[k]) * (e[k] - s[k]);
        b += (c[k] - e[k]) * (c[k] - e[k]);
        dir[k] = to[k] - s[k];
        d += dir[k] * dir[k];
    }
    a = sqrtf(a), b = sqrtf(b), d = sqrtf(d);
    if (a < 1e-4f || b < 1e-4f || d < 1e-4f) {
        return;
    }
    for (int k = 0; k < 3; k++) {
        dir[k] /= d;
        along += (e[k] - s[k]) * dir[k];
    }
    const float most = (a + b) * 0.999f, least = (a > b ? a - b : b - a) * 1.001f + 1e-4f;
    d = d > most ? most : d < least ? least : d;
    for (int k = 0; k < 3; k++) {
        side[k] = e[k] - s[k] - dir[k] * along;
        sl += side[k] * side[k];
    }
    sl = sqrtf(sl);
    if (sl > 1e-5f) {
        const float x = (a * a + d * d - b * b) / (2 * d);
        const float yy = a * a - x * x, y = yy > 0 ? sqrtf(yy) : 0;
        float v0[3], v1[3], q[4];
        for (int k = 0; k < 3; k++) {
            v0[k] = e[k] - s[k];
            v1[k] = dir[k] * x + side[k] / sl * y;
        }
        turnBetween(v0, v1, q);
        turnBelow(m, u, q);
        for (int k = 0; k < 3; k++) {
            v0[k] = m.pose[h * 12 + (size_t) k * 4 + 3] - m.pose[f * 12 + (size_t) k * 4 + 3];
            v1[k] = s[k] + dir[k] * d - m.pose[f * 12 + (size_t) k * 4 + 3];
        }
        turnBetween(v0, v1, q);
        turnBelow(m, f, q);
    }
    if (want) {
        float cur[4], q[4];
        rotToQuat(&m.pose[h * 12], 4, cur);
        float mid[4] = {cur[0], cur[1], cur[2], cur[3]};
        mixQuat(mid, want, w);
        const float inv[4] = {-cur[0], -cur[1], -cur[2], cur[3]};
        qmul(mid, inv, q);
        turnBelow(m, h, q);
    }
}

// (DevJunior, videos 129905 / 129909, 21.12.2026: "parece que flota", "en la pistola tampoco queda bien") the turns
// alone leave the remake's hand 70 to 100 mm off the game's (its shoulders sit further forward): the arm bent (two
// bones, its elbow's side kept) until the wrist is the game's part's place, the hand turned as the part, by `w`
void handTo(Model& m, const Play& p, const char* up, const char* fore, const char* hand, int part, float w)
{
    if (w <= 0) {
        return;
    }
    size_t u = 0, f = 0, h = 0;
    for (size_t i = 1; i < m.bones.size(); i++) {
        const char* n = m.bones[i].name;
        u = sameName(n, up) ? i : u;
        f = sameName(n, fore) ? i : f;
        h = sameName(n, hand) ? i : h;
    }
    float gq[4], to[3];
    if (!u || !f || !h || f < u || h < f || !gamePart(part, gq, to)) {
        return;
    }
    float want[4];
    if (p.calN[h] > 0) {
        const float* cq = &p.calQ[h * 4];
        const float ci[4] = {-cq[0], -cq[1], -cq[2], cq[3]};
        qmul(gq, ci, want);
    }
    bendArm(m, u, f, h, to, p.calN[h] > 0 ? want : nullptr, w);
}

// The pose of the frame (gModel.pose, the model's space in metres) from the clips
void animate(const cModel* pl)
{
    Play& p = gPlay;
    // once a game picture (Render's frame number; DevJunior 20.12.2026, picture 129783: "aparecen otros Leons al
    // moverse": the game draws him twice a picture). Speed and the clip's pace in game pictures (30 a second), not the
    // clock (21.12.2026, video 129807: "camina da movimientos erráticos", a dash at the start: a load's pause and the
    // room's first position made speeds of 180-600 m/s)
    const unsigned frameNo = re4_rt_shadow_frame_no();
    if (frameNo != p.frameNo) {
        unsigned df = p.frameNo == ~0u ? 1u : frameNo - p.frameNo;
        p.frameNo = frameNo;
        df = df < 1 ? 1 : df > 3 ? 3 : df;
        const float dt = (float) df / 30.0f;
        const float x = pl->pos.x, z = pl->pos.z;
        const float moved = p.havePos ? sqrtf((x - p.px) * (x - p.px) + (z - p.pz) * (z - p.pz)) : 0.0f;
        if (p.havePos && moved < 400.0f * (float) df) {  // more than 12 m/s: placed anew (a room, a load), no run
            const float v = moved * 0.001f / dt;
            p.speed += (v - p.speed) * 0.5f;
        } else {
            p.speed = 0;
        }
        p.px = x, p.pz = z, p.havePos = true;
        // (DevJunior, video 129837, 21.12.2026: "se siente artificial", "arrancones al trotar y correr", "la caminata
        // no lleva peso", "el correr más rápido que el ritmo al que va") the game's Leon plays the remake's own
        // movements (move.dat: loops, starts, stops, turns, at the game's pace and footsteps): the same clip at his
        // frame, when leon/clips.dat holds it ("mv" + its code)
        float gf = 0;
        int code = re4_move_now(&gf);
        if (code >= 0x100) {
            // mirrored (the other foot first): not drawn mirrored yet; told, then as another motion
            static int toldFlip;
            if (toldFlip < 8 && p.mirror != code) {
                toldFlip++;
                re4_log("remake leon: the game's Leon's movement 0x%02x mirrored the other way round (not yet)",
                        code & 0xFF);
            }
            p.mirror = code;
            code = -1;
        }
        // (DevJunior, video 129843: "al caminar el personaje se hacía atrás y adelante") a picture or two of another
        // motion between two of the remake's (the game's blends, a routine's first frame): the last one goes on at
        // the game's pace for up to 6 pictures, not the loops by speed and back
        // (report e9631468: the game's own turn on the spot while walking, 6 pictures and more) in his movement
        // routines (-2) without end
        // (DevJunior, video 129905, 21.12.2026: "se va y ven", "la animación de las pistolas se hace a destiempo y parece
        // que flota") the game's own motion in a movement routine (-2): held without end, no transfer; another motion
        // (-1: aiming, the draw, firing, reloading) with the transfer learnt: at once into it (before: 6 pictures
        // held and 0.25 s eased, the gun meanwhile in the game's hand beside the remake's)
        if (code < 0 && p.lastCode >= 0 && (code == -2 || (p.lostFor < 6 && p.hipN < 8))) {
            p.lostFor += (int) df;
            const Clip& lc = gClips.clip[(size_t) p.cur];
            gf = p.t + (float) df;
            if (gf > (float) (lc.frames - 1)) {
                gf = p.lastLoop ? fmodf(gf, (float) (lc.frames - 1)) : (float) (lc.frames - 1);
            }
            code = p.lastCode;
        } else if (code >= 0) {
            if (p.lostFor > 0) {
                static int toldLost;
                if (toldLost < 12) {
                    toldLost++;
                    re4_log("remake leon: %d pictures without the game's Leon's movement, 0x%02x held", p.lostFor,
                            p.lastCode);
                }
            }
            p.lostFor = 0;
        }
        int mc = -1;
        if (code >= 0) {
            char nm[8];
            snprintf(nm, sizeof nm, "mv%02x", code);
            mc = clipNamed(nm);
        }
        if (mc >= 0) {
            p.steady = mc != p.cur ? 0 : p.steady + 1;
            if (mc != p.cur) {
                // (DevJunior, report 4e21c7f2, 21.12.2026: "un cortecito y va y ven al empezar a caminar"; the game's
                // steps followed the start's own pace, 23..58 mm a picture, as its root) the start begins from
                // another stance than the stand's (right thigh 16 degrees, hips 10, arms 10): a cross-fade of 0.2 s
                // while the start already moves snapped. Now as inertialization: the new clip at once, the old
                // pose's difference laid over it and eased out (0.4 s out of standing, 0.3 s otherwise)
                if (p.cur >= 0 && p.haveShown) {
                    p.inertCapture = true;
                    p.inertE = 0;
                    p.inertDur = code == 0x80 || code == 0x00 || p.mirror == 0x00 || p.mirror == 0x81 ? 0.4f : 0.3f;
                }
                p.prev = -1, p.fade = 1;
                p.fadeTime = 0.2f;
                p.cur = mc;
                if (p.mirror != code) {
                    static int told;
                    if (told < 24) {
                        told++;
                        re4_log("remake leon: the game's Leon's movement 0x%02x mirrored at its frame %.1f", code,
                                (double) gf);
                    }
                }
            }
            p.inertE += dt;
            p.transfer = false;
            // learn on the loops played as they are (not held, not the transitions' blends)
            p.calibrate = p.lostFor == 0 && p.steady >= 10 && (code == 0x00 || code == 0x02 || code == 0x06 || code == 0x08);
            p.mirror = code;
            p.lastCode = code;
            p.lastLoop = code < 0x80 || code == 0x88;
            p.t = gf;
            p.moving = p.speed > 0.1f;
            p.stillFor = 0;
            if (p.prev >= 0) {
                p.prevT += (float) df;
                p.fade += dt / p.fadeTime;
                if (p.fade >= 1) {
                    p.fade = 1, p.prev = -1;
                }
            }
            // diagnosis (DevJunior, video 129853, 21.12.2026: "un pequeño cortecito y va y ven cuando comienza a caminar"):
            // the first 45 pictures of the first 4 walk starts, picture by picture
            {
                static int starts;
                if (code == 0x80 && p.diagCode != 0x80 && starts < 4) {
                    starts++;
                    p.diag = 45;
                }
                p.diagCode = code;
                if (p.diag > 0) {
                    p.diag--;
                    re4_log("remake leon: start %d: movement 0x%02x frame %.2f, moved %.0f mm (game frames %u), "
                            "blend %.2f from %s %.2f, routine %d/%d",
                            45 - p.diag, code, (double) gf, (double) moved, (unsigned) df, (double) p.fade,
                            p.prev >= 0 ? gClips.clip[(size_t) p.prev].name : "-", (double) p.prevT,
                            (int) re4_move_routine(0), (int) re4_move_routine(1));
                }
            }
            goto posed;
        }
        if (p.lastCode >= 0) {
            static int toldOut;
            if (toldOut < 12) {
                toldOut++;
                re4_log("remake leon: out of the game's Leon's movement 0x%02x after %d pictures (another motion)",
                        p.lastCode, p.lostFor);
            }
        }
        p.mirror = -1;
        p.lastCode = -1;
        p.lostFor = 0;
        p.calibrate = false;
        p.transfer = p.hipN >= 8;
        if (p.cur >= 0 && gClips.clip[(size_t) p.cur].name[0] == 'm' && gClips.clip[(size_t) p.cur].name[1] == 'v') {
            // out of a mirrored movement (the game's own motion now): its loop by speed from here
            if (!p.transfer) {
                p.prev = p.cur, p.prevT = p.t, p.fade = 0, p.fadeTime = 0.2f;
            }
            p.cur = -1;
        }
        // (DevJunior, video 129827: "empieza a moverse antes de hacer la animación") off at his first steps: no hold
        // out of standing; back to standing after 4 still pictures
        if (!p.moving && p.speed > 0.2f) {
            p.moving = true;
        } else if (p.moving && p.speed < 0.1f) {
            p.stillFor += (int) df;
            if (p.stillFor >= 4) {
                p.moving = false;
            }
        }
        if (p.speed >= 0.1f) {
            p.stillFor = 0;
        }
        const int gait = re4_move_gait();
        int w = want(p.speed, p.moving, gait, p.cur);
        const int stand = clipNamed("stand");
        // a little hold between the moving clips when his speed alone tells (it wavers around a bound)
        if (w != p.cur && p.cur >= 0 && gait < 1 && w != stand && p.cur != stand) {
            p.wantFor = w == p.wantIs ? p.wantFor + (int) df : 0;
            p.wantIs = w;
            if (p.wantFor < 6) {
                w = p.cur;
            }
        }
        if (w != p.cur) {
            p.fadeTime = p.cur == stand || w == stand ? 0.15f : 0.25f;
            if (p.cur >= 0) {
                p.prev = p.cur, p.prevT = p.t, p.fade = 0;
                // the new loop at the same point of its stride as the old one
                const Clip& o = gClips.clip[(size_t) p.cur];
                const Clip& c = gClips.clip[(size_t) w];
                if (o.period > 4 && c.period > 4) {
                    p.t = fmodf(p.t, o.period) / o.period * c.period;
                } else {
                    p.t = 0;
                }
            }
            p.cur = w;
            p.wantFor = 0;
        }
        const Clip& c = gClips.clip[(size_t) p.cur];
        float rate = 1.0f;
        if (c.speed > 0.1f) {
            rate = p.speed / c.speed;
            rate = rate < 0.6f ? 0.6f : rate > 1.6f ? 1.6f : rate;
        }
        p.t += (float) df * rate;
        // (DevJunior, 20.12.2026: "los sonidos de los pasos no van al ritmo de los pies") in step with the game's Leon's
        // feet: his footsteps' sounds come from his own motion's keys. His left foot ahead of his right (parts 20 and 24,
        // the feet the game's footsteps name), as a share of his stride lately; the clip's frame near the one it
        // plays now with the same share, moving the same way, and the clip drawn towards it
        cModel* g = (cModel*) pl;
        cParts* fa = c.feet && c.period > 4 ? g->getPartsPtr(20) : nullptr;
        cParts* fb = fa ? g->getPartsPtr(24) : nullptr;
        if (fa && fb) {
            const Vec& a = fa->world;
            const Vec& b = fb->world;
            const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
            const float side = dx * pl->mat[0][0] + dy * pl->mat[1][0] + dz * pl->mat[2][0];
            float ahead = dx * pl->mat[0][2] + dy * pl->mat[1][2] + dz * pl->mat[2][2];
            if (side < 0) {
                ahead = -ahead;  // 20 is the right foot: the left (24) ahead is the other way
            }
            const float mag = ahead < 0 ? -ahead : ahead;
            p.stride = p.stride * 0.97f > mag ? p.stride * 0.97f : mag;
            if (p.stride > 80.0f) {
                const float share = ahead / p.stride, moving = share - p.lastFeet;
                float best = 1e9f;
                int at = -1;
                const int n = c.frames, half = (int) (c.period * 0.5f);
                for (int k = -half; k <= half; k++) {
                    int f = ((int) p.t + k) % n;
                    f = f < 0 ? f + n : f;
                    const float d = c.feet[(f + 1) % n] - c.feet[f];
                    float e = c.feet[f] - share;
                    e = e < 0 ? -e : e;
                    e += (d < 0) != (moving < 0) ? 0.5f : 0.0f;
                    e += 0.01f * (float) (k < 0 ? -k : k) / (float) (half + 1);
                    if (e < best) {
                        best = e, at = k;
                    }
                }
                if ((at >= 2 || at <= -2) && best < 0.6f) {
                    // gently (DevJunior, 20.12.2026: "se ve muy robotizada"; video 129827: "no se encuentra el loop"):
                    // two frames off at least, then at most a third of a frame a picture
                    const float step = (float) at * 0.1f;
                    p.t += step > 0.35f ? 0.35f : step < -0.35f ? -0.35f : step;
                    p.locked = 0;
                } else if (++p.locked == 30) {
                    static int told = 0;
                    if (told < 4) {
                        told++;
                        re4_log("remake leon: %s in step with the game's Leon's feet (stride %.0f mm, every %.0f frames)",
                                c.name, p.stride, c.period);
                    }
                }
            }
            p.lastFeet = p.stride > 1.0f ? ahead / p.stride : 0;
        }
        if (p.prev >= 0) {
            p.prevT += (float) df * rate;
            p.fade += dt / p.fadeTime;
            if (p.fade >= 1) {
                p.fade = 1, p.prev = -1;
            }
        }
    }
posed:
    if (p.cur < 0) {
        p.cur = want(0, false, -1, -1);
    }
    Model& m = gModel;
    const size_t nb = m.bones.size();
    if (p.shownQ.n != nb * 4) {
        p.shownQ.resize(nb * 4), p.shownT.resize(nb * 3), p.offQ.resize(nb * 4), p.offT.resize(nb * 3);
        p.calQ.resize(nb * 4), p.calN.resize(nb);
        memset(p.calN.p, 0, nb);
        p.hipN = 0;
        p.haveShown = false, p.inertCapture = false;
    }
    if (p.transfer != p.wasTransfer && p.haveShown) {
        // into or out of the transfer: eased as the clips' changes
        p.inertCapture = true, p.inertE = 0, p.inertDur = 0.15f;
    }
    p.wasTransfer = p.transfer;
    if (p.transfer) {
        p.inertE += 1.0f / 30.0f;
    }
    // the difference's weight: 1 at the change, smoothly 0 at its end
    float iw = 0;
    if (p.inertE < p.inertDur) {
        const float u = p.inertE / p.inertDur;
        iw = 1.0f - u * u * (3.0f - 2.0f * u);
    }
    const float armsW = re4_move_arms_layered();
    const int holds = re4_move_holds();
    const int grip = holds == 2 ? clipNamed("grip") : -1;
    {
        const float to = holds ? 1.0f : 0.0f, step = 0.25f;
        p.gunW += to > p.gunW + step ? step : to < p.gunW - step ? -step : to - p.gunW;
        const float lt = p.transfer ? 1.0f : armsW;
        p.offW += lt > p.offW + step ? step : lt < p.offW - step ? -step : lt - p.offW;
    }
    float loc[12];
    for (size_t i = 0; i < nb; i++) {
        const int cb = gClips.map[i];
        if (cb >= 0 && m.bones[i].parent >= 0) {
            float q[4], t[3];
            sample(gClips.clip[(size_t) p.cur], cb, p.t, q, t);
            // the clips' own cross-fade first (DevJunior, video 129909, 21.12.2026: "en la pistola tampoco queda bien":
            // laid over the transferred pose it dropped the aiming arms to the stand's for 0.15 s)
            if (p.prev >= 0 && p.fade < 1) {
                float q0[4], t0[3];
                sample(gClips.clip[(size_t) p.prev], cb, p.prevT, q0, t0);
                const float a = p.fade, sign = q0[0] * q[0] + q0[1] * q[1] + q0[2] * q[2] + q0[3] * q[3] < 0 ? -1.0f : 1.0f;
                float l = 0;
                for (int k = 0; k < 4; k++) {
                    q[k] = q0[k] + (sign * q[k] - q0[k]) * a;
                    l += q[k] * q[k];
                }
                l = 1.0f / sqrtf(l);
                for (int k = 0; k < 4; k++) {
                    q[k] *= l;
                }
                for (int k = 0; k < 3; k++) {
                    t[k] = t0[k] + (t[k] - t0[k]) * a;
                }
            }
            const int fp = fingerOf(m.bones[i].name);
            if (fp && grip >= 0 && (fp == 1 ? p.gunW : p.offW) > 0) {
                float g[4], gt[3];
                sample(gClips.clip[(size_t) grip], cb, 0, g, gt);
                mixQuat(q, g, fp == 1 ? p.gunW : p.offW);
            }
            const int gp = transferPart(m.bones[i].name);
            // the game's pose: all of him in the transfer; the arms alone, as far as the stance's layer holds them, in a
            // mirrored movement (the handgun held up on the walk, the big weapons)
            const float tw = p.transfer ? 1.0f : armPart(gp) ? armsW : 0.0f;
            if (tw > 0 && gp >= 0 && p.calN[i] > 0) {
                // the bone's turn in the model: the game's part's, less the learnt offset; under its parent's
                float gq[4], gpos[3];
                if (gamePart(gp, gq, gpos)) {
                    const float* c = &p.calQ[i * 4];
                    const float ci[4] = {-c[0], -c[1], -c[2], c[3]};
                    float w[4];
                    qmul(gq, ci, w);
                    const int par = m.bones[i].parent;
                    float pq[4];
                    rotToQuat(&m.pose[(size_t) par * 12], 4, pq);
                    const float pi[4] = {-pq[0], -pq[1], -pq[2], pq[3]};
                    float l[4];
                    qmul(pi, w, l);
                    mixQuat(q, l, tw);
                    if (gp == 17 && m.bones[(size_t) par].parent < 0) {
                        // the hips' place: the game's, crouching, dodging, falling with him
                        for (int k = 0; k < 3; k++) {
                            t[k] = gpos[k] + p.hipOff[k];
                        }
                    }
                }
            }
            float* oq = &p.offQ[i * 4];
            float* ot = &p.offT[i * 3];
            if (p.inertCapture) {
                // off = shown * inverse(new)
                const float* a = &p.shownQ[i * 4];
                const float b[4] = {-q[0], -q[1], -q[2], q[3]};
                oq[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
                oq[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
                oq[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
                oq[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
                if (oq[3] < 0) {
                    for (int k = 0; k < 4; k++) {
                        oq[k] = -oq[k];
                    }
                }
                for (int k = 0; k < 3; k++) {
                    ot[k] = p.shownT[i * 3 + k] - t[k];
                }
            }
            if (iw > 0) {
                // the difference scaled toward none (nlerp from identity), laid over the new pose
                float d[4] = {oq[0] * iw, oq[1] * iw, oq[2] * iw, 1.0f + (oq[3] - 1.0f) * iw};
                const float dl = 1.0f / sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2] + d[3] * d[3]);
                for (int k = 0; k < 4; k++) {
                    d[k] *= dl;
                }
                const float r[4] = {d[3] * q[0] + d[0] * q[3] + d[1] * q[2] - d[2] * q[1],
                                    d[3] * q[1] - d[0] * q[2] + d[1] * q[3] + d[2] * q[0],
                                    d[3] * q[2] + d[0] * q[1] - d[1] * q[0] + d[2] * q[3],
                                    d[3] * q[3] - d[0] * q[0] - d[1] * q[1] - d[2] * q[2]};
                memcpy(q, r, sizeof r);
                for (int k = 0; k < 3; k++) {
                    t[k] += ot[k] * iw;
                }
            }
            memcpy(&p.shownQ[i * 4], q, 16);
            memcpy(&p.shownT[i * 3], t, 12);
            quatTo34(q, t, loc);
        } else if (m.bones[i].parent < 0) {
            // the root: where the game puts him (its travel and turn are his)
            memset(loc, 0, sizeof loc);
            loc[0] = loc[5] = loc[10] = 1.0f;
        } else {
            memcpy(loc, &gClips.bindLocal[i * 12], 48);
        }
        const int par = m.bones[i].parent;
        if (par >= 0) {
            mul34(&m.pose[(size_t) par * 12], loc, &m.pose[i * 12]);
        } else {
            memcpy(&m.pose[i * 12], loc, 48);
        }
    }
    p.haveShown = true;
    p.inertCapture = false;
    if (p.calibrate && iw <= 0) {
        // both play the same remake movement: each followed bone's turn against its part's, smoothed
        const bool arms = armsW <= 0;
        for (size_t i = 0; i < nb; i++) {
            const int gp = transferPart(m.bones[i].name);
            if (gp < 0 || (armPart(gp) && !arms) || p.calN[i] >= 60) {
                continue;  // (constant by the retarget: enough learnt, later looks and leans do not pull at it)
            }
            float gq[4], gpos[3], rq[4];
            if (!gamePart(gp, gq, gpos)) {
                continue;
            }
            rotToQuat(&m.pose[i * 12], 4, rq);
            const float ri[4] = {-rq[0], -rq[1], -rq[2], rq[3]};
            float c[4];
            qmul(ri, gq, c);  // the part = the bone times c
            float* cq = &p.calQ[i * 4];
            if (p.calN[i] == 0) {
                memcpy(cq, c, 16);
            } else {
                const float sg = cq[0] * c[0] + cq[1] * c[1] + cq[2] * c[2] + cq[3] * c[3] < 0 ? -1.0f : 1.0f;
                float l = 0;
                for (int k = 0; k < 4; k++) {
                    cq[k] += (sg * c[k] - cq[k]) / (float) (p.calN[i] + 1);
                    l += cq[k] * cq[k];
                }
                l = 1.0f / sqrtf(l);
                for (int k = 0; k < 4; k++) {
                    cq[k] *= l;
                }
            }
            if (p.calN[i] < 255) {
                p.calN[i]++;
            }
            if (gp == 17) {
                const float* w = &m.pose[i * 12];
                const float d[3] = {w[3] - gpos[0], w[7] - gpos[1], w[11] - gpos[2]};
                for (int k = 0; k < 3; k++) {
                    p.hipOff[k] = p.hipN ? p.hipOff[k] + (d[k] - p.hipOff[k]) * 0.1f : d[k];
                }
                if (p.hipN < 100000) {
                    p.hipN++;
                }
                if (p.hipN == 8) {
                    re4_log("remake leon: the transfer learnt (hips %.3f %.3f %.3f m off the game's)",
                            (double) p.hipOff[0], (double) p.hipOff[1], (double) p.hipOff[2]);
                }
            }
        }
    }
    if (p.hipN >= 8) {
        // his hands where the game's hold the weapon (it hangs on the game's part 10)
        handTo(m, p, "r_upperarm", "r_forearm", "r_hand", 10, p.gunW > p.offW ? p.gunW : p.offW);
        handTo(m, p, "l_upperarm", "l_forearm", "l_hand", 16, p.offW);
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
        gClips.loaded[0] = 0;  // the clips' bones by the new model's names
    }
    return !gFailed && !gModel.verts.empty();
}

}  // namespace

// Off (DevJunior, 21.12.2026: "esto no termina de quedar, por favor regresa al sistema clásico que teníamos"): the
// game's own Leon is drawn, with the packs' em/ skin and move.dat, also when a pack holds leon/remake.dat. The code
// stays for later; the runtime test still runs it.
const bool kRemakeLeonOn = false;

bool wanted()
{
    if (!kRemakeLeonOn) {
        static bool told;
        if (!told && re4_mod_remake_leon_path()[0]) {
            told = true;
            re4_log("remake leon: switched off, the game's own Leon is drawn (leon/remake.dat not used)");
        }
        return false;
    }
    return ready();
}

// Patch 0997 (shadow.cpp shadowModelTrans / shadowModelTrans2): the player drawn as the remake's Leon now
extern "C" int re4_remake_leon_shown(void* model)
{
    return model && model == (void*) pPL && pG && !StaFlagChk(pG, STA_EVENT) && wanted() ? 1 : 0;
}

// Patch 0996 (trans.cpp commonModelTrans, at its start): 1 = Leon drawn here (the game's parts are not drawn), 0 = the
// game draws the model as before. viewMat: the view the game draws with (the camera's, or the shadow's).
extern "C" int re4_remake_leon_draw(void* model, void* view, int flag)
{
    cModel* m = (cModel*) model;
    if (!m || m != (cModel*) pPL || !pG || StaFlagChk(pG, STA_EVENT) || !wanted()) {
        return 0;
    }
    // (DevJunior, 20.12.2026, video 129770: "aparece otro modelo" while running) the shadow's pass (flag 1, the
    // shadow texture's drawing): the game's Leon draws it as before (his shape, the shadow's own colours); drawn here
    // with the picture's colours he stayed in the picture as a second Leon
    if ((flag & 1) || StaFlagChk(pG, STA_PROC_SHD_TEX)) {
        return 0;
    }
    Model& r = gModel;
    // the game draws him twice a picture (the log of 21.12.2026: two calls, the same view): the second draws nothing
    static unsigned drawnIn = ~0u;
    const unsigned picture = re4_rt_shadow_frame_no();
    if (picture == drawnIn) {
        return 1;
    }
    drawnIn = picture;
    if (clipsReady()) {
        animate(m);
    }
    comboUpdate();
    {
        // which draws of him a picture has (the second Leons: from where?), for the first pictures that move
        static unsigned seenFrame = ~0u, perFrame = 0, told = 0;
        const unsigned f = re4_rt_shadow_frame_no();
        perFrame = f == seenFrame ? perFrame + 1 : 1;
        seenFrame = f;
        const Mtx& v = *(Mtx*) view;
        if (told < 24 && (perFrame > 1 || gPlay.speed > 1.0f)) {
            told++;
            re4_log("remake leon: frame %u draw %u: view at %.0f %.0f %.0f, Leon at %.0f %.0f %.0f, clip %s t %.1f, "
                    "speed %.2f, sta event %d", f, perFrame, (double) v[0][3], (double) v[1][3], (double) v[2][3],
                    (double) m->pos.x, (double) m->pos.y, (double) m->pos.z,
                    gPlay.cur >= 0 && gPlay.cur < (int) gClips.clip.size() ? gClips.clip[(size_t) gPlay.cur].name : "-",
                    (double) gPlay.t, (double) gPlay.speed, StaFlagChk(pG, STA_EVENT) ? 1 : 0);
        }
    }
    // the model's space: the game's Leon's (his root's matrix), the remake's metres in the game's millimetres
    Mtx scale, world, view1000, rot;
    PSMTXScale(scale, 1000.0f, 1000.0f, 1000.0f);
    PSMTXConcat(m->mat, scale, world);
    PSMTXConcat(*(Mtx*) view, world, view1000);
    PSMTXConcat(*(Mtx*) view, m->mat, rot);
    // the texture times the lit colour (the lights LightSetModel gave him); no blending, both sides drawn
    const GXColor white = {255, 255, 255, 255};
    GXSetChanMatColor(4, white);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(0, 1, 4, 60);  // GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY
    GXSetNumIndStages(0);
    GXSetTevDirect(0);
    GXSetNumTevStages(1);
    GXSetBlendMode(0, 4, 5, 0);
    GXSetAlphaCompare(7, 0, 1, 7, 0);
    GXSetCullMode(0);
    GXClearVtxDesc();
    GXSetVtxDesc(0, 1);   // GX_VA_PNMTXIDX, GX_DIRECT: each vertex's matrix of the palette
    GXSetVtxDesc(9, 3);   // GX_VA_POS, GX_INDEX16
    GXSetVtxDesc(10, 3);  // GX_VA_NRM
    GXSetVtxDesc(13, 3);  // GX_VA_TEX0
    const size_t nvx = r.verts.size();
    GXSetArray(9, r.vtxBlock, 12);
    GXSetArray(10, r.vtxBlock + nvx * 12, 12);
    GXSetArray(13, r.vtxBlock + nvx * 24, 8);
    GXSetVtxAttrFmt(0, 9, 1, 4, 0);   // GX_POS_XYZ, GX_F32
    GXSetVtxAttrFmt(0, 10, 0, 4, 0);  // GX_NRM_XYZ, GX_F32
    GXSetVtxAttrFmt(0, 13, 1, 4, 0);  // GX_TEX_ST, GX_F32
    int texNow = -2;
    for (size_t bi = 0; bi < r.batches.size(); bi++) {
        const Model::Batch& b = r.batches[bi];
        const int t = b.mat < r.matTex.size() ? r.matTex[b.mat] : -1;
        if (t != texNow) {
            texNow = t;
            if (t >= 0) {
                GXTexObj obj;
                GXInitTexObj(&obj, r.tex[(size_t) t].data, (u16) r.tex[(size_t) t].w, (u16) r.tex[(size_t) t].h, 14, 1, 1, 0);
                GXLoadTexObj(&obj, 0);
                GXSetTevOrder(0, 0, 0, 4);  // GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0
                GXSetTevOp(0, 0);           // GX_MODULATE
            } else {
                GXSetTevOrder(0, 0xFF, 0xFF, 4);
                GXSetTevOp(0, 4);  // GX_PASSCLR
            }
        }
        for (unsigned j = 0; j < b.n; j++) {
            Mtx c, mv, nm;
            memcpy(c, &r.comboMtx[(size_t) b.combo[j] * 12], 48);
            PSMTXConcat(view1000, c, mv);
            PSMTXConcat(rot, c, nm);  // the normals: the view's and his turn, the combo's (its scale near 1)
            GXLoadPosMtxImm(mv, j * 3);
            GXLoadNrmMtxImm(nm, j * 3);
        }
        GXCallDisplayList(r.dlBlock + b.dl, b.dlSize);
    }
    GXSetCurrentMtx(0);
    const size_t nt = r.tris.size() / 4;
    if (gLogged < 1) {
        gLogged++;
        re4_log("remake leon: drawn in Leon's place (%zu triangles, %s, shadow pass %d)", nt,
                clipsReady() ? "the remake's clips" : "bind pose (no leon/clips.dat)", flag & 1);
    }
    return 1;
}

// For the runtime test (RE4_TEST_REMAKE_LEON): the file read as the game reads it, the bind pose skinned; 1 = read.
extern "C" int re4_remake_leon_test(const char* path, int* bones, int* verts, int* tris, int* tex, float* height)
{
    re4_mod_remake_leon_path_set(path);
    const int ok = ready() ? 1 : 0;
    bool armBad = false;
    if (ok) {
        if (getenv("RE4_TEST_REMAKE_CLIPS")) {
            re4_mod_remake_clips_path_set(getenv("RE4_TEST_REMAKE_CLIPS"));
            if (clipsReady() && pPL) {
                animate((const cModel*) pPL);
                re4_log("  remake leon: clips read, %zu clips, playing %s", gClips.clip.size(),
                        gPlay.cur >= 0 ? gClips.clip[(size_t) gPlay.cur].name : "nothing");
            } else {
                re4_log("  remake leon: clips %s", clipsReady() ? "read (no player to play them on)" : "NOT read");
            }
            re4_mod_remake_clips_path_set("");
        }
        // the arm onto a place 90 mm off (bendArm): the wrist there, the bones' lengths kept, the fingers with the hand
        {
            Model& m = gModel;
            size_t u = 0, f = 0, h = 0, g = 0;
            for (size_t i = 1; i < m.bones.size(); i++) {
                const char* n = m.bones[i].name;
                u = sameName(n, "r_upperarm") ? i : u, f = sameName(n, "r_forearm") ? i : f;
                h = sameName(n, "r_hand") ? i : h, g = sameName(n, "r_indexf1") ? i : g;
            }
            Arr<float> was;
            was.resize(m.bones.size() * 12);
            memcpy(was.p, &m.pose[0], m.bones.size() * 48);
            auto at = [&](const float* a, size_t i, int k) { return a[i * 12 + (size_t) k * 4 + 3]; };
            auto dist = [&](const float* a, size_t i, size_t j) {
                float l = 0;
                for (int k = 0; k < 3; k++) {
                    l += (at(a, i, k) - at(a, j, k)) * (at(a, i, k) - at(a, j, k));
                }
                return sqrtf(l);
            };
            const float to[3] = {at(was.p, h, 0) + 0.04f, at(was.p, h, 1) + 0.07f, at(was.p, h, 2) + 0.04f};
            const float turn[4] = {0.5f, 0.5f, 0.5f, 0.5f};
            bendArm(m, u, f, h, to, turn, 1.0f);
            const float* now = &m.pose[0];
            float off = 0, got[4];
            for (int k = 0; k < 3; k++) {
                off += fabsf(at(now, h, k) - to[k]);
            }
            rotToQuat(now + h * 12, 4, got);
            const float dot = fabsf(got[0] + got[1] + got[2] + got[3]) * 0.5f;
            const float len = fabsf(dist(now, u, f) - dist(was.p, u, f)) + fabsf(dist(now, f, h) - dist(was.p, f, h)) +
                              fabsf(dist(now, h, g) - dist(was.p, h, g));
            armBad = !u || !f || !h || !g || off > 0.002f || len > 0.001f || dot < 0.9999f;
            re4_log("  remake leon: the arm onto a place: %.2f mm off, lengths %.2f mm off, turn %.5f: %s",
                    (double) off * 1000, (double) len * 1000, (double) dot, armBad ? "WRONG" : "right");
            memcpy(&m.pose[0], was.p, m.bones.size() * 48);
        }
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
    return armBad ? 0 : ok;
}
