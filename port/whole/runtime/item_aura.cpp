// Mods: the light over items lying about, as thin as the 2023 remake's (DevJunior, 24.12.2026, "Item Drop Aura Remake": "quiero
// que sea un mod aparte"). The disc's is a tube 300 mm wide and 1.5 m high: effect model 37 of etc/core.das (200 mm, drawn at 1.5: esp_efm.cpp, size 300 by
// 0.005; money and the big ones larger), used by the core effects 0x2C (other items), 0x2F (ammunition, weapons), 0x31 (treasure), 0x33 (recovery, keys), 0x46, 0x4D and their
// like on furniture, by nothing else. A pack that
// replaces core.das would shut out every other one that does (the HUD packs); this one holds its wishes only
// (mods/<pack>/etc/item-aura.cfg), and the core of whichever pack or disc is loaded is changed while it is converted:
//
//     width = 15     the light's width in mm (6 .. 300; 300 is the disc's, the PC mod's is 13.5)
//     glow = 160     its strength in percent of the disc's (20 .. 400): a thin line covers little of the picture
//     all = 1        also over items the room lays out without one (0: only the disc's; patch 1027)
//
// Read when the game starts. No file of the PC mod is used.
#include "shop_file.h"
#include "formats/formats.h"
#include "re4_runtime.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

using re4fmt::Blob;

namespace {

constexpr int kDiscWidth = 300;       // mm as seen
constexpr u16 kModelId = 37;          // the tube, among the core's effect models
constexpr u32 kVersion = 0x20010801;  // and what it looks like on every disc: BIN version, 48 vertices from -10 to 1489
constexpr u16 kVertices = 48;
constexpr s16 kBottom = -10;
constexpr s16 kTop = 1489;
constexpr u32 kEstHead = 0x30, kEstRecord = 0x12C;       // esp.h cEspSeqHead, cEspSeqTbl
constexpr u32 kRecId = 0x01, kRecTex = 0x02, kRecAlpha = 0x9F, kRecKind = 0x108;
constexpr u8 kIdModel = 0xFF;  // a record that draws an effect model (its number: Tex_id)

int gWidth;  // 0: no pack
int gGlow = 100;
bool gAll;

int limit(long v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : static_cast<int>(v);
}

s16 s16At(Blob& b, u32 o)
{
    return static_cast<s16>(re4fmt::be16(b, o));
}

void put16(Blob& b, u32 o, s16 v)
{
    b.data[o] = static_cast<u8>(static_cast<u16>(v) >> 8);
    b.data[o + 1] = static_cast<u8>(v);
}

// (all reads before the conversion, words in disc order) the tube's positions; false when it is another model
bool thin(Blob& b, u32 bin)
{
    if (!re4fmt::fits(b, bin, 0x60, "item aura model")) {
        return false;
    }
    const u32 at = bin + re4fmt::be32(b, bin + 0x30);
    if (re4fmt::be32(b, bin + 0x3C) != kVersion || re4fmt::be16(b, bin + 0x38) != kVertices ||
        !re4fmt::fits(b, at, kVertices * 8, "item aura vertices")) {
        return false;
    }
    for (u32 i = 0; i < kVertices; i++) {
        const s16 y = s16At(b, at + i * 8 + 2);
        if (y != kBottom && y != kTop) {
            return false;
        }
    }
    for (u32 i = 0; i < kVertices; i++) {
        for (u32 axis = 0; axis <= 4; axis += 4) {  // x and z
            const u32 o = at + i * 8 + axis;
            const float v = static_cast<float>(s16At(b, o)) * static_cast<float>(gWidth) / kDiscWidth;
            put16(b, o, static_cast<s16>(lround(v)));
        }
    }
    return true;
}

int brighten(Blob& b, u32 table)
{
    int done = 0;
    const u32 n = re4fmt::be32(b, table);
    if (n > 1024 || !re4fmt::fits(b, table + 4, n * 4, "item aura effects")) {
        return 0;
    }
    for (u32 i = 0; i < n; i++) {
        const u32 head = table + re4fmt::be32(b, table + 4 + i * 4);
        bool seen = false;  // several numbers may share one effect
        for (u32 k = 0; k < i && !seen; k++) {
            seen = table + re4fmt::be32(b, table + 4 + k * 4) == head;
        }
        if (seen || !re4fmt::fits(b, head, kEstHead, "item aura effect")) {
            continue;
        }
        const u32 records = re4fmt::be16(b, head);
        if (!re4fmt::fits(b, head + kEstHead, records * kEstRecord, "item aura records")) {
            return done;
        }
        for (u32 k = 0; k < records; k++) {
            u8* const r = b.data + head + kEstHead + k * kEstRecord;
            if (r[kRecId] == kIdModel && r[kRecTex] == kModelId && r[kRecKind] == 0) {
                r[kRecAlpha] = static_cast<u8>(limit(r[kRecAlpha] * static_cast<long>(gGlow) / 100, 0, 255));
                done++;
            }
        }
    }
    return done;
}

// formats_eff.cpp, before it converts an EFF: `h` its twelve words
void hook(Blob& b, const re4fmt::Part& part, const u32* h)
{
    if (gWidth == 0 || !part.name || !strstr(part.name, "core.das") || h[5] == 0 || h[11] == 0) {
        return;
    }
    const u32 n = re4fmt::be32(b, h[5]);
    if (n > 1024 || !re4fmt::fits(b, h[5] + 4, n * 8, "item aura ids")) {
        return;
    }
    for (u32 i = 0; i < n; i++) {
        if (re4fmt::be16(b, h[5] + 4 + i * 8) != kModelId) {
            continue;
        }
        const u32 entry = h[11] + re4fmt::be32(b, h[11] + 4 + i * 4);
        const u32 model = re4fmt::be32(b, entry + 4);
        if (!model || !thin(b, entry + model)) {
            re4_log("item aura: effect model %u is not the disc's light, left as it is", static_cast<unsigned>(kModelId));
            return;
        }
        const int lit = h[8] ? brighten(b, h[8]) : 0;
        re4_log("item aura: %d mm wide, %d %% as strong in %d effects", gWidth, gGlow, lit);
        return;
    }
}

}  // namespace

// The pack's etc/item-aura.cfg (runtime/dvd.cpp); null: none.
extern "C" void re4_item_aura_path_set(const char* path)
{
    gWidth = 0;
    gGlow = 100;
    gAll = false;
    re4fmt::effectHook = nullptr;
    FILE* const f = path ? re4_mod_fopen(path) : nullptr;
    if (!f) {
        return;
    }
    gWidth = 15;
    gGlow = 160;
    gAll = true;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char key[32];
        long value = 0;
        if (sscanf(line, " %31[a-z] = %ld", key, &value) != 2) {
            continue;
        }
        if (strcmp(key, "width") == 0) {
            gWidth = limit(value, 6, kDiscWidth);
        } else if (strcmp(key, "glow") == 0) {
            gGlow = limit(value, 20, 400);
        } else if (strcmp(key, "all") == 0) {
            gAll = value != 0;
        }
    }
    fclose(f);
    re4fmt::effectHook = hook;
}

// Patch 1027 (sce_at.cpp sceAtSetItem): whether an item the room lays out without a light gets the one of its kind
// (DevJunior, 24.12.2026: "algunos objetos salen sin su indicador")
extern "C" int re4_item_aura_all(void)
{
    return gAll ? 1 : 0;
}
