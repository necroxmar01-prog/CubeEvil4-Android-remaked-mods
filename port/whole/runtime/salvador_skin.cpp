// A skin for Dr. Salvador in every room (DevJunior, 22.12.2026: "no cambia su skin por la que me diste"; patch 1000).
// Compiled with the game's flags into libre4_main.
//
// The chainsaw man is not in one file: each room reads one of the Ganados' archives (em10, em12, em13, em15, em16, em17:
// type 4, a body, a head, hands and the sack; em20 on the island: type 22, one model). A mod that replaces em/em20.drs
// alone never showed in the village (its em15.drs). So a mod pack may hold em/salvador.dat (port/tools/salvador_skin.py):
// an archive of the whole body as one model and its textures, on the Ganados' skeleton (the same in all of them). It is
// read once into the mods' place and stands in for whatever archive the room has; the saw stays the room's. Without
// the file, or when it does not fit: the game's own.
#include "shop_file.h"
#include "types.h"
#include "global.h"
#include "dvd.h"
#include "model.h"
#include "em.h"
#include "em10.h"

#include <stdio.h>
#include <string.h>

#include "re4_runtime.h"

extern "C" void re4_log(const char* fmt, ...);
extern "C" const char* re4_mod_salvador_path(void);  // runtime/dvd.cpp
extern "C" void* re4_mod_place_alloc(unsigned long size, const char* what);  // runtime/mod_place.cpp
extern "C" int re4_mod_em_release(const void* p);
extern "C" unsigned re4_mod_try(void);

namespace {

const long kMost = 0x400000;  // the archive at most
char gRead[1600];             // the path read last ("" none; a file that failed counts as read)
u8* gPlace;
void* gBody;
void* gTpl;
unsigned gSaid;

u32 be32(const u8* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

unsigned gMissed;  // the room it could not be read in (re4_mod_try), 0: it was, or is no skin of his

// A model's version word, in the order of this machine once the converter has been over it (model.cpp cModInfoMgr::create)
bool sound()
{
    u32 v;
    memcpy(&v, (const u8*) gBody + 0x3C, 4);
    return v == 0x20010801 || v == 0x20030818;
}

void load()
{
    const char* path = re4_mod_salvador_path();
    const bool same = strcmp(path, gRead) == 0;
    if (same && gBody && !sound()) {
        re4_log("salvador: his skin at %p is damaged: read again", gBody);
        re4_mod_em_release(gPlace);
    } else if (same && (!gMissed || gMissed == re4_mod_try())) {
        return;
    }
    gMissed = 0;
    snprintf(gRead, sizeof(gRead), "%s", path);
    // (another pack's skin while the old one may still be drawn: its place is kept, a room on nothing refers to it)
    gBody = gTpl = 0;
    if (!*path) {
        return;
    }
    FILE* f = re4_mod_fopen(path);
    long size = -1;
    if (f && fseek(f, 0, SEEK_END) == 0) {
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
    }
    u8* place = 0;
    if (f && size >= 0x80 && size <= kMost) {
        place = (u8*) re4_mod_place_alloc((unsigned long) size, "Dr. Salvador's skin (em/salvador.dat)");
    }
    const bool whole = place && fread(place, 1, (size_t) size, f) == (size_t) size;
    if (f) {
        fclose(f);
    }
    const u32 n = whole ? be32(place) : 0;
    const u32 body = n == 2 ? be32(place + 0x10) : 0, tpl = n == 2 ? be32(place + 0x14) : 0;
    if (!whole || n != 2 || body < 0x20 || tpl <= body || tpl + 0x20 > (u32) size || ((body | tpl) & 31) ||
        memcmp(place + 0x18, "BIN", 4) != 0 || memcmp(place + 0x1C, "TPL", 4) != 0) {
        re4_log("salvador: %s is no skin of his, or there is no room (%ld bytes): the game's own", path, size);
        if (place) {
            re4_mod_em_release(place);
        }
        gMissed = whole ? 0 : re4_mod_try();
        return;
    }
    DvdHeader h;
    memset(&h, 0, sizeof(h));
    h.type = TRANS_MRAM;
    h.size = (u32) size;
    h.dest = (u32) (unsigned long) place;
    re4_formats_part_loaded("mods/salvador.drs", 0, 0, &h, (unsigned) (unsigned long) place);
    gPlace = place;
    gBody = place + body;
    gTpl = place + tpl;
    re4_log("salvador: the skin of %s, %ld bytes at %p", path, size, (void*) place);
}

}  // namespace

extern "C" {

// mod_preload.cpp: read now if it is not yet; 1 there, 0 no pack has one, -1 it could not be read (tried again)
int re4_salvador_preload(void)
{
    load();
    return gBody ? 1 : gMissed ? -1 : 0;
}

// The runtime test: his skin's head wiped as on 31.12.2026: 1 when the next look reads it again
int re4_salvador_damage_probe(void)
{
    if (!gBody || !gPlace) {
        return 0;
    }
    memset(gPlace, 0, 0x300);
    return !sound() && re4_salvador_preload() == 1 && sound() ? 1 : 0;
}

// Patch 1000 (em10.cpp em10_R0_Init, after the module's Em10SetFunc filled the model table): the chainsaw man's body
// and textures the skin's, no head, hands or sack of their own
void re4_salvador_skin(void* p)
{
    cEm10* em = (cEm10*) p;
    FREE_EM10* w = EM10_WK(em);
    if (!(em->flag & 0x10000000) || !((w->Ganado == 0 && em->type == 4) || (w->Ganado == 2 && em->type == 22))) {
        return;
    }
    load();
    if (!gBody) {
        return;
    }
    w->mot[0] = gTpl;
    w->mot[1] = gBody;
    w->mot[21] = w->mot[22] = 0;  // the sack
    if (gSaid < 8) {
        gSaid++;
        re4_log("salvador: his skin on the Ganado id 0x%x, type %d", (unsigned) em->id, (int) em->type);
    }
}

// Patch 1000 (em10HeadSet, em10HandSet and the hands' other two places): 1 when this Ganado is drawn as the skin
int re4_salvador_skinned(void* p)
{
    return p && gBody && EM10_WK((cEm10*) p)->mot[1] == gBody ? 1 : 0;
}

// Patch 1007 (event.cpp ExePacket_SetOm): a cutscene's own chainsaw man (DevJunior, 22.12.2026: "el nuevo motosierra no aparece en
// cinematicas"). The events bring figures of their own; those of the Ganados (em1..., evm50) are told here with their
// joints and points. The chainsaw man is the one drawn whole, without parts hung on: evm50, or a Ganado's type 4 (em1x4.).
// His figure becomes the skin's when it stands on the same skeleton; the saw is another object of the event
void re4_salvador_event(const char* name, void** bin, void** tpl)
{
    if (!name || !bin || !tpl || !*bin || (strncmp(name, "em1", 3) != 0 && strncmp(name, "evm", 3) != 0)) {
        return;
    }
    load();
    const cModelData* own = (const cModelData*) *bin;
    const bool his = strncmp(name, "evm50", 5) == 0 || (strncmp(name, "em1", 3) == 0 && strlen(name) >= 5 && name[4] == '4');
    const u8 joints = ((const u8*) own)[0x19], skin = gBody ? ((const u8*) gBody)[0x19] : 0;
    const bool takes = his && gBody && joints == skin;
    if (gSaid < 40) {
        gSaid++;
        re4_log("Event: figure %s: %d joints, %d points%s", name, (int) joints, (int) own->nVtx,
                takes ? ": Dr. Salvador, drawn as the skin" : his ? ": the chainsaw man, the event's own" : "");
    }
    if (takes) {
        *bin = gBody;
        *tpl = gTpl;
    }
}

// For the runtime test: the skin's points as the game reads them (0: none read)
int re4_salvador_probe(void)
{
    load();
    return gBody ? (int) ((const cModelData*) gBody)->nVtx : 0;
}

}  // extern "C"
