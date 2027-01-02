// Disc access (Dolphin DVD API) over a folder of extracted disc files.
//
// Layout of the data folder (what Dolphin's "Extract Entire Disc" writes, or
// port/tools/whole_disc_folder.py), one folder per disc:
//
//   <data>/disc0/sys/boot.bin   disc header (DVDDiskID in its first 32 bytes)
//   <data>/disc0/sys/fst.bin    file system table, big-endian as on the disc
//   <data>/disc0/files/...      the files
//   <data>/disc1/...            second disc
//
// A folder with sys/ and files/ directly inside is accepted as disc 0 alone.
// The import folder of the Android app counts from 1 (<data>/disc1 is the
// first disc, <data>/disc2 the second); without a disc0 folder that layout is
// used.
//
// As on the GameCube, the FST of the inserted disc is copied to the top of MEM1
// (DVDGetFSTLocation) and the disc id to 0x80000000. Entry numbers are FST
// indices. Reads complete immediately: the callback runs before
// DVDReadAsyncPrio returns, which the game's queue (dvd.cpp) handles like a
// very fast drive. A read started inside an interrupt handler (the sound
// driver's stream refill in the audio frame) completes when the handler has
// returned (os_thread.cpp re4_os_defer): the stream code marks the read busy
// only after starting it. At the start the queue does not wait a frame
// between its steps (patch 0085, re4_dvd_boot_fast below).
#include "shop_file.h"
#include "re4_runtime.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <unistd.h>

#include <atomic>
#include <utility>
#include <vector>

namespace {

typedef unsigned u32;
typedef int s32;

struct DVDDiskID {
    char gameName[4];
    char company[2];
    unsigned char diskNumber;
    unsigned char gameVersion;
    unsigned char streaming;
    unsigned char streamingBufSize;
    unsigned char padding[22];
};

struct DVDCommandBlock;
typedef void (*DVDCBCallback)(s32 result, DVDCommandBlock* block);
struct DVDCommandBlock {
    DVDCommandBlock* next;
    DVDCommandBlock* prev;
    u32 command;
    s32 state;
    u32 offset;
    u32 length;
    void* addr;
    u32 currTransferSize;
    u32 transferredSize;
    DVDDiskID* id;
    DVDCBCallback callback;
    void* userData;
};

struct DVDFileInfo;
typedef void (*DVDCallback)(s32 result, DVDFileInfo* fileInfo);
struct DVDFileInfo {
    DVDCommandBlock cb;
    u32 startAddr;
    u32 length;
    DVDCallback callback;
};

struct DVDDir {
    u32 entryNum;
    u32 location;
    u32 next;
};

struct DVDDirEntry {
    u32 entryNum;
    int isDir;
    char* name;
};

static_assert(sizeof(DVDDiskID) == 0x20, "DVDDiskID layout");
// the SDK's form (include/dolphin/dvd.h), which the game allocates: the
// GameCube's on ILP32, pointers of 8 bytes on LP64 (milestone 12)
static_assert(sizeof(DVDCommandBlock) == (sizeof(void*) == 4 ? 0x30 : 0x48), "DVDCommandBlock layout");
static_assert(sizeof(DVDFileInfo) == (sizeof(void*) == 4 ? 0x3C : 0x58), "DVDFileInfo layout");

const int kStateEnd = 0;
const int kStateBusy = 1;
const int kStateCanceled = 10;
const int kResultCanceled = -3;
const int kCommandRead = 1;
const int kCommandChangeDisk = 3;

char gDataDir[1024] = "data";

struct Disc {
    bool loaded;
    char root[1100];          // folder holding sys/ and files/
    unsigned char id[0x20];   // first 32 bytes of boot.bin
    int release;              // RE4_DISC_DEBUG ... (releaseOf)
    bool korean;              // RE4_DISC_RETAIL_JP: the Korean translation's main.dol (koreanOf)
    unsigned char* fst;       // big-endian FST, host copy
    u32 fstSize;
    u32 count;                // FST entries
    u32* parent;              // per entry: parent directory index
    char** mod;               // per entry: the replacing file of a mod (mods/), else 0
    u32 mods;                 // files replaced
    char** pack;              // per entry: the language pack's file read instead (applyPack), else 0
    bool packJapanese;        // the pack applied is for the Japanese slot (SS/jpn from it, lookup)
};

void applyMods(Disc& d, int no);
void freeDisc(Disc& d);
int gModsGeneration;  // counts applyMods: the skins of the cutscenes look again (patch 0915)

Disc gDiscs[2];
int gCurrent = -1;

// The player's language pack (port/docs/sprachpakete.md; the app's language_pack.cpp imports it): files of a fan
// translation read instead of the disc's, with their own sizes in the FST, while the game language is the one whose
// slot the pack replaces. RE4_LANGUAGE_PACK names the packs' folder (the app's language/packs, with
// RE4_LANGUAGE_PACK_ID the chosen pack's folder in it) or one pack's folder itself (PC checks); RE4_LANGUAGE_PACK_ON=1
// turns it on at the start; the app's restart turns it on or off and may choose another pack (re4_core_restart_game:
// bit 0x100 of the language, the id from bit 12 on). A pack for the Japanese slot (language 0: Japanese, Korean)
// plays in the game's Japanese mode; the European discs have no SS/jpn, so the pack brings it as SS/Esp (lookup).
char gPackRoot[1024];
char gPackDir[1024];
int gPackRead;               // the variables were read
volatile int gPackOn;        // the pack in use (what loadDisc applies)
volatile int gPackRtl;       // the pack in use is written right to left (overlay.tsv "R\t1": Arabic)
volatile int gPackWanted = -1;  // the restart's choice, -1 none
volatile int gPackLanguage = -1;  // the game language (2..6, 0 Japanese) the restart or RE4_GAME_LANGUAGE asks for

// The first disc file the game could not read, for the app's message (re4_core_disc_problem):
// "<disc>\t<path on the disc>\t<why>"; written once on the game thread, read by any thread.
char gProblem[768];
std::atomic<int> gProblemSet(0);

u32 be32(const unsigned char* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

bool isDir(const Disc& d, u32 i)
{
    return d.fst[i * 12] != 0;
}

const char* entryName(const Disc& d, u32 i)
{
    return (const char*) d.fst + d.count * 12 + (be32(d.fst + i * 12) & 0xFFFFFF);
}

u32 word(const Disc& d, u32 i, int k)
{
    return be32(d.fst + i * 12 + k * 4);
}

unsigned char* readWhole(const char* path, u32* size)
{
    FILE* f = re4_mod_fopen(path);
    if (!f) {
        return 0;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char* buf = (unsigned char*) malloc(n > 0 ? n : 1);
    if (n < 0 || fread(buf, 1, n, f) != (size_t) n) {
        free(buf);
        fclose(f);
        return 0;
    }
    fclose(f);
    *size = (u32) n;
    return buf;
}

// opendir rather than stat: the i686 test sysroot lacks the kernel headers
// <sys/stat.h> pulls in.
bool isDirectory(const char* path)
{
    DIR* dir = opendir(path);
    if (dir) {
        closedir(dir);
    }
    return dir != 0;
}

// Validates the FST (bounds of names, directory ranges) and records parents.
bool parseFst(Disc& d)
{
    if (d.fstSize < 12 || d.fst[0] != 1) {
        return false;
    }
    d.count = word(d, 0, 2);
    if (d.count == 0 || d.count > d.fstSize / 12) {
        return false;
    }
    u32 namesSize = d.fstSize - d.count * 12;
    d.parent = (u32*) calloc(d.count, sizeof(u32));
    // Directory ranges nest: walk with an explicit stack of open directories.
    u32 stack[64];
    int depth = 0;
    stack[0] = 0;
    for (u32 i = 1; i < d.count; i++) {
        while (depth > 0 && i >= word(d, stack[depth], 2)) {
            depth--;
        }
        if ((be32(d.fst + i * 12) & 0xFFFFFF) >= namesSize) {
            return false;
        }
        d.parent[i] = stack[depth];
        if (isDir(d, i)) {
            u32 end = word(d, i, 2);
            if (end <= i || end > d.count || depth == 63) {
                return false;
            }
            stack[++depth] = i;
        }
    }
    return true;
}

// Which release a disc header belongs to (the rule of port/tools/disc_release.py): G4BE08 with
// the file system table at 0x28FE00 is the debug build of 2004-11-25 the port's code is (its
// main.dol is 2554432 bytes), G4BP08 the European release (port/docs/retail-eu-plan.md), G4BE08
// with the table elsewhere (0x231A00) the US release (port/docs/retail-us-plan.md), G4BJ08 the Japanese
// release and the Korean translation built on it (port/docs/retail-jp-plan.md). A header without the table's place
// (only the port's tests write one) counts as the debug build, as the port assumed until then.
int releaseOf(const unsigned char* boot, u32 size)
{
    if (size >= 6 && memcmp(boot, "G4BP08", 6) == 0) {
        return RE4_DISC_RETAIL_EU;
    }
    if (size >= 6 && memcmp(boot, "G4BJ08", 6) == 0) {
        return RE4_DISC_RETAIL_JP;
    }
    if (size < 6 || memcmp(boot, "G4BE08", 6) != 0) {
        return RE4_DISC_UNKNOWN;
    }
    if (size < 0x428) {
        return RE4_DISC_DEBUG;
    }
    return be32(boot + 0x424) == 0x28FE00 ? RE4_DISC_DEBUG : RE4_DISC_RETAIL_US;
}

const char* releaseName(int release)
{
    static const char* const names[] = {"debug build G4BE08", "European release G4BP08",
                                        "US release G4BE08", "unknown game",
                                        "Japanese release G4BJ08"};
    return names[release >= 0 && release <= RE4_DISC_RETAIL_JP ? release : RE4_DISC_UNKNOWN];
}

// The Korean fan translation of the Japanese discs: the same header, its main.dol reads no country in
// emWepPlHeadLost and obj16PlHeadLost (the Japanese 0x80017b7c / 0x8002ccd4, file offsets 0x14b7c and
// 0x29cd4: "li r30, 1" / "li r31, 1" for "lbz rX, 9(r9)", pSys->eff_country). Read from sys/main.dol.
bool koreanOf(const char* root)
{
    char path[1200];
    snprintf(path, sizeof(path), "%s/sys/main.dol", root);
    FILE* f = re4_mod_fopen(path);
    if (!f) {
        return false;
    }
    unsigned char w[2][4] = {};
    bool ok = fseek(f, 0x14b7c, SEEK_SET) == 0 && fread(w[0], 1, 4, f) == 4 && fseek(f, 0x29cd4, SEEK_SET) == 0 &&
              fread(w[1], 1, 4, f) == 4;
    fclose(f);
    return ok && be32(w[0]) == 0x3BC00001u && be32(w[1]) == 0x3BE00001u;
}

// The folder of pack `id` in the packs' folder; a packs' folder that is one pack itself (overlay.tsv in it) is that
// pack whatever the id; none (an empty folder name) when there is no such pack.
void packChoose(int id)
{
    char path[1100];
    snprintf(path, sizeof(path), "%s/overlay.tsv", gPackRoot);
    FILE* f = gPackRoot[0] ? fopen(path, "r") : 0;
    if (f) {
        fclose(f);
        snprintf(gPackDir, sizeof(gPackDir), "%s", gPackRoot);
    } else if (gPackRoot[0] && id > 0) {
        snprintf(gPackDir, sizeof(gPackDir), "%s/%d", gPackRoot, id);
    } else {
        gPackDir[0] = 0;
    }
}

// The language the pack in gPackDir replaces (its overlay.tsv "L" line), -1 none.
int packLanguageOf()
{
    char path[1100];
    snprintf(path, sizeof(path), "%s/overlay.tsv", gPackDir);
    FILE* f = gPackDir[0] ? fopen(path, "r") : 0;
    if (!f) {
        return -1;
    }
    char line[256];
    int language = -1;
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == 'L' && line[1] == '\t') {
            language = atoi(line + 2);
            break;
        }
        if (line[0] == 'F') {
            break;
        }
    }
    fclose(f);
    return language;
}

void packSetUp()
{
    if (gPackRead) {
        return;
    }
    gPackRead = 1;
    const char* dir = getenv("RE4_LANGUAGE_PACK");
    const char* id = getenv("RE4_LANGUAGE_PACK_ID");
    const char* on = getenv("RE4_LANGUAGE_PACK_ON");
    snprintf(gPackRoot, sizeof(gPackRoot), "%s", dir ? dir : "");
    packChoose(id ? atoi(id) : 0);
    gPackOn = gPackDir[0] && on && atoi(on) == 1;
    // as core_api.cpp parseLanguage reads it (the game library is not linked to this one)
    const char* language = getenv("RE4_GAME_LANGUAGE");
    static const char* const names[] = {"eng", "ger", "fra", "esp", "ita"};
    gPackLanguage = language ? atoi(language) : -1;
    for (int i = 0; language && i < 5; i++) {
        if (strcasecmp(language, names[i]) == 0) {
            gPackLanguage = i + 2;
        }
    }
}

long hostFileSize(const char* path)
{
    FILE* f = re4_mod_fopen(path);
    if (!f) {
        return -1;
    }
    long n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    fclose(f);
    return n;
}

s32 lookup(const Disc& d, const char* path);

// The language pack's files of disc `no` (its overlay.tsv: "V\t1", "L\t<language>", then "F\t<disc>\t<path on the
// disc>\t<size>\t<file in the pack>"): their lengths go into the FST, entryPath reads them instead. Only with the
// European discs and while the game language is the one the pack replaces; a file whose size is not the list's
// (a pack changed since its import) stays the disc's.
void applyPack(Disc& d, int no)
{
    packSetUp();
    gPackRtl = 0;
    if (!gPackOn || !gPackDir[0]) {
        return;
    }
    if (d.release != RE4_DISC_RETAIL_EU) {
        re4_log("DVD: language pack %s: not used, it is for the European discs (these are the %s)", gPackDir,
                releaseName(d.release));
        return;
    }
    char path[1200];
    snprintf(path, sizeof(path), "%s/overlay.tsv", gPackDir);
    FILE* f = fopen(path, "r");
    if (!f) {
        re4_log("DVD: language pack %s: no overlay.tsv, not used", gPackDir);
        return;
    }
    char line[2048];
    int version = 0, language = 0;
    unsigned files = 0, skipped = 0;
    unsigned long bytes = 0;
    bool use = false;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == 'V' && line[1] == '\t') {
            version = atoi(line + 2);
            continue;
        }
        if (line[0] == 'L' && line[1] == '\t') {
            language = atoi(line + 2);
            int wanted = gPackLanguage;
            if (version != 1) {
                re4_log("DVD: language pack %s: overlay version %d, not used", gPackDir, version);
                break;
            }
            if (language != wanted) {
                re4_log("DVD: language pack %s: replaces language %d, the game plays %d: not used", gPackDir,
                        language, wanted);
                break;
            }
            use = true;
            continue;
        }
        if (use && line[0] == 'R' && line[1] == '\t') {  // written right to left (Arabic): patch 0267
            gPackRtl = atoi(line + 2) == 1;
            continue;
        }
        if (!use || line[0] != 'F' || line[1] != '\t') {
            continue;
        }
        char* field[5];
        int n = 0;
        for (char* p = line; n < 5 && p;) {
            field[n++] = p;
            p = strchr(p, '\t');
            if (p) {
                *p++ = 0;
            }
        }
        if (n < 5 || atoi(field[1]) != no + 1) {
            continue;
        }
        const char* file = field[4];
        unsigned long size = strtoul(field[3], 0, 10);
        s32 e = strstr(file, "..") ? -1 : lookup(d, field[2]);
        char host[1400];
        snprintf(host, sizeof(host), "%s/%s", gPackDir, file);
        if (e <= 0 || isDir(d, (u32) e) || hostFileSize(host) != (long) size) {
            if (skipped++ < 4) {
                re4_log("DVD: language pack: %s of disc %d not used (%s)", field[2], no + 1,
                        e <= 0 ? "not on the disc" : "its file is missing or of another size");
            }
            continue;
        }
        if (!d.pack) {
            d.pack = (char**) calloc(d.count, sizeof(char*));
        }
        free(d.pack[e]);
        d.pack[e] = strdup(host);
        unsigned char* len = d.fst + (u32) e * 12 + 8;
        len[0] = (unsigned char) (size >> 24);
        len[1] = (unsigned char) (size >> 16);
        len[2] = (unsigned char) (size >> 8);
        len[3] = (unsigned char) size;
        files++;
        bytes += size;
    }
    fclose(f);
    if (use) {
        d.packJapanese = language == 0 && files > 0;
        re4_log("DVD: language pack %s (language %d): disc %d reads %u files from it (%lu KB)%s", gPackDir, language,
                no + 1, files, bytes >> 10, skipped ? ", some not used" : "");
    }
}

void unloadDisc(Disc& d)
{
    if (d.pack) {
        for (u32 i = 0; i < d.count; i++) {
            free(d.pack[i]);
        }
    }
    free(d.pack);
    if (d.mod) {  // (the mods' files, applyMods)
        for (u32 i = 0; i < d.count; i++) {
            free(d.mod[i]);
        }
    }
    free(d.mod);
    free(d.fst);
    free(d.parent);
    memset(&d, 0, sizeof(d));
}

bool loadDisc(int no)
{
    Disc& d = gDiscs[no];
    if (d.loaded) {
        return true;
    }
    char path[1200];
    snprintf(d.root, sizeof(d.root), "%s/disc0", gDataDir);
    int first = isDirectory(d.root) ? 0 : 1;  // the app's folders: disc1, disc2
    snprintf(d.root, sizeof(d.root), "%s/disc%d", gDataDir, no + first);
    if (!isDirectory(d.root)) {
        if (no != 0) {
            return false;
        }
        snprintf(d.root, sizeof(d.root), "%s", gDataDir);
    }
    snprintf(path, sizeof(path), "%s/sys/fst.bin", d.root);
    d.fst = readWhole(path, &d.fstSize);
    if (!d.fst) {
        return false;
    }
    if (!parseFst(d)) {
        re4_log("DVD: %s is not a valid file system table", path);
        free(d.fst);
        free(d.parent);
        d.fst = 0;
        d.parent = 0;
        return false;
    }
    u32 bootSize = 0;
    snprintf(path, sizeof(path), "%s/sys/boot.bin", d.root);
    unsigned char* boot = readWhole(path, &bootSize);
    memset(d.id, 0, sizeof(d.id));
    if (boot && bootSize >= sizeof(d.id)) {
        memcpy(d.id, boot, sizeof(d.id));
        d.release = releaseOf(boot, bootSize);
    } else {
        // No header: assume the debug build's id (G4BE08), disc `no`.
        memcpy(d.id, "G4BE08", 6);
        d.id[6] = (unsigned char) no;
        d.release = RE4_DISC_DEBUG;
    }
    free(boot);
    d.korean = d.release == RE4_DISC_RETAIL_JP && koreanOf(d.root);
    applyPack(d, no);
    d.loaded = true;
    re4_log("DVD: disc %d: %s, %u FST entries, %s%s", no, d.root, d.count, releaseName(d.release),
            d.korean ? " (Korean translation)" : "");
    applyMods(d, no);
    const Disc& other = gDiscs[no ^ 1];
    if (other.loaded && other.release != d.release) {
        re4_log("DVD: the discs are of different releases (%s, %s): import both discs of one release",
                releaseName(gDiscs[0].release), releaseName(gDiscs[1].release));
    }
    return true;
}

// Makes disc `no` the inserted one: disc id at 0x80000000, FST at the top of MEM1.
bool insertDisc(int no)
{
    if (!loadDisc(no)) {
        return false;
    }
    Disc& d = gDiscs[no];
    gCurrent = no;
    if (!re4_mem1_init()) {
        return true;
    }
    memcpy((void*) (unsigned long) RE4_MEM1_BASE, d.id, sizeof(d.id));
    if (d.release == RE4_DISC_RETAIL_EU || d.release == RE4_DISC_RETAIL_JP) {
        // The European discs carry G4BP08 (the Japanese G4BJ08). The game's code is the debug build's, which writes its
        // saves itself: the memory card ties each file to the game id of the disc (CARD __CARDAccess),
        // so with the European id the saves of the debug discs (and the .gci of the app's menu,
        // runtime/gci.cpp) would be another game's. cDvd::DiscChange asks for "G4BE" as well. The
        // game sees the debug build's id; disc number and version stay the disc's.
        memcpy((void*) (unsigned long) RE4_MEM1_BASE, "G4BE08", 6);
        static bool told;
        if (!told) {
            told = true;
            re4_log("DVD: %s discs: the game sees the debug build's id G4BE08 (memory card, disc change)",
                    d.release == RE4_DISC_RETAIL_JP ? "Japanese" : "European");
        }
    }
    // above the game's heaps (re4_mem1_map.h), at the top of its place
    u32 top = RE4_MEM1_FST_ADDR + RE4_MEM1_FST_MAX;
    u32 fstAddr = (top - d.fstSize) & ~31u;
    if (d.fstSize > RE4_MEM1_FST_MAX) {
        re4_log("DVD: FST of disc %d is %u bytes, overlaps the game heap", no, d.fstSize);
    }
    memcpy((void*) (unsigned long) fstAddr, d.fst, d.fstSize);
    *(volatile u32*) (unsigned long) (RE4_MEM1_BASE + 0x38) = fstAddr;
    *(volatile u32*) (unsigned long) (RE4_MEM1_BASE + 0x3C) = d.fstSize;
    return true;
}

Disc* current()
{
    if (gCurrent < 0) {
        insertDisc(0);
    }
    return gCurrent >= 0 ? &gDiscs[gCurrent] : 0;
}

// Full path of entry i below files/.
void entryPath(const Disc& d, u32 i, char* out, size_t outSize)
{
    if (d.pack && i < d.count && d.pack[i]) {
        snprintf(out, outSize, "%s", d.pack[i]);  // the language pack's file (applyPack)
        return;
    }
    u32 chain[64];
    int n = 0;
    for (u32 e = i; e != 0 && n < 64; e = d.parent[e]) {
        chain[n++] = e;
    }
    size_t len = (size_t) snprintf(out, outSize, "%s/files", d.root);
    while (n > 0 && len < outSize) {
        len += (size_t) snprintf(out + len, outSize - len, "/%s", entryName(d, chain[--n]));
    }
}

// The file that holds entry i on this device: a mod's replacement (applyMods), else the disc's own.
void filePath(const Disc& d, u32 i, char* out, size_t outSize)
{
    if (d.mod && d.mod[i]) {
        snprintf(out, outSize, "%s", d.mod[i]);
        return;
    }
    entryPath(d, i, out, outSize);
}

// The first unreadable file: the app tells the player which file and what to do (reports of
// 25./26.10.2026: st2/r222.das read as zeros, the picture stood without a word).
void noteProblem(const Disc& d, const char* devicePath, const char* why)
{
    if (gProblemSet.load(std::memory_order_acquire)) {
        return;
    }
    char files[1200];
    snprintf(files, sizeof(files), "%s/files/", d.root);
    const char* onDisc = devicePath;
    if (strncmp(devicePath, files, strlen(files)) == 0) {
        onDisc = devicePath + strlen(files);
    }
    snprintf(gProblem, sizeof(gProblem), "%d\t%s\t%s", d.id[6] + 1, onDisc, why);
    gProblemSet.store(1, std::memory_order_release);
    re4_log("DVD: disc %d, %s: %s (said to the app)", d.id[6] + 1, onDisc, why);
}

bool sameName(const char* a, size_t alen, const char* b)
{
    size_t i = 0;
    for (; i < alen && b[i]; i++) {
        if (tolower((unsigned char) a[i]) != tolower((unsigned char) b[i])) {
            return false;
        }
    }
    return i == alen && b[i] == 0;
}

s32 lookupFst(const Disc& d, const char* path);

// DVDConvertPathToEntrynum: '/'-separated, case-insensitive, from the root
// (the game never changes the current directory); "." and ".." allowed. With the European discs and a language pack
// for the Japanese slot in use (port/docs/sprachpakete.md), SS/jpn/X is the pack's SS/Esp/X (the import puts its menu
// files there; the European discs have no SS/jpn), else SS/Esy/X (the map objects, the same as SS/jpn's; patch 0141).
s32 lookup(const Disc& d, const char* path)
{
    s32 e = lookupFst(d, path);
    if (e >= 0 || !d.packJapanese || d.release != RE4_DISC_RETAIL_EU) {
        return e;
    }
    const char* p = path;
    while (*p == '/') {
        p++;
    }
    if (strncasecmp(p, "ss/jpn/", 7) != 0) {
        return e;
    }
    char alt[512];
    snprintf(alt, sizeof(alt), "ss/Esp/%s", p + 7);
    e = lookupFst(d, alt);
    if (e < 0) {
        snprintf(alt, sizeof(alt), "ss/Esy/%s", p + 7);
        e = lookupFst(d, alt);
    }
    if (e < 0) {
        re4_log("DVD: %s: not in the language pack", path);
    }
    return e;
}

s32 lookupFst(const Disc& d, const char* path)
{
    u32 dir = 0;
    const char* p = path;
    while (*p) {
        while (*p == '/') {
            p++;
        }
        if (!*p) {
            break;
        }
        const char* end = p;
        while (*end && *end != '/') {
            end++;
        }
        size_t len = (size_t) (end - p);
        if (len == 1 && p[0] == '.') {
            p = end;
            continue;
        }
        if (len == 2 && p[0] == '.' && p[1] == '.') {
            dir = d.parent[dir];
            p = end;
            continue;
        }
        u32 found = 0;
        for (u32 i = dir + 1; i < word(d, dir, 2);) {
            if (sameName(p, len, entryName(d, i))) {
                found = i;
                break;
            }
            i = isDir(d, i) ? word(d, i, 2) : i + 1;
        }
        if (!found) {
            return -1;
        }
        if (*end && !isDir(d, found)) {
            return -1;
        }
        dir = found;
        p = end;
    }
    return (s32) dir;
}

// Mods (wish of the project owner, 08.11.2026: character skins): <data>/mods/<pack>/ mirrors the
// disc's files/ folder (or holds it as <pack>/files/); every file there replaces the disc's file
// of that path (case-insensitive, like the game's own paths) on both discs. Packs apply in name
// order, a later pack wins; a pack holding the file .off is switched off (the app's menu). The replacement may differ in size: its size goes into the host FST
// (and with it the copy in MEM1, DVDFastOpen and the reads), so the game reads the whole file.
// Files without a counterpart on the disc are named in the log and left out; read when the disc
// is first loaded (a pack added later counts from the next start).
void putBe32(unsigned char* p, u32 v)
{
    p[0] = (unsigned char) (v >> 24);
    p[1] = (unsigned char) (v >> 16);
    p[2] = (unsigned char) (v >> 8);
    p[3] = (unsigned char) v;
}

int byName(const void* a, const void* b)
{
    return strcmp(*(const char* const*) a, *(const char* const*) b);
}

// The names in a folder, sorted (hidden ones left out); free each and the list.
char** listDir(const char* path, int* count)
{
    *count = 0;
    DIR* dir = opendir(path);
    if (!dir) {
        return 0;
    }
    int cap = 16;
    char** names = (char**) malloc(cap * sizeof(char*));
    while (struct dirent* e = readdir(dir)) {
        if (e->d_name[0] == '.') {
            continue;
        }
        if (*count == cap) {
            cap *= 2;
            names = (char**) realloc(names, cap * sizeof(char*));
        }
        names[(*count)++] = strdup(e->d_name);
    }
    closedir(dir);
    qsort(names, *count, sizeof(char*), byName);
    return names;
}

// A mod's melee motions (mods/<pack>/melee/melee.dat, port/tools/uhd_motion_convert.py; patch 0904): no file
// of the disc, read by runtime/melee.cpp. The last pack's in the folder's order.
char gMeleePath[1600];
// A mod's finishers (mods/<pack>/melee/finish.dat, port/tools/re9_finisher_pack.py; patch 0921): read by
// runtime/finisher.cpp. The last pack's in the folder's order.
char gFinishPath[1600];
// A mod's Dr. Salvador for every room (mods/<pack>/em/salvador.dat; patch 1000, runtime/salvador_skin.cpp)
char gSalvadorPath[1600];
// Mods' item models (mods/<pack>/items/<name>.dat; patches 1019 and 1020, runtime/mod_items.cpp): all the packs', in order
char gItemsPath[8][1600];
int gItemsCount;
// A mod's movements for Leon (mods/<pack>/melee/move.dat; patch 0923, runtime/locomotion.cpp)
char gMovePath[1600];
// A mod's Leon of the remake branch (mods/<pack>/leon/remake.dat; patch 0996, runtime/remake_leon.cpp)
char gRemakeLeonPath[1600];
// A mod's clips for that Leon (mods/<pack>/leon/clips.dat; runtime/remake_leon.cpp)
char gRemakeClipsPath[1600];
// A mod's reactions for the Ganados (mods/<pack>/melee/react.dat; patch 0925, runtime/react.cpp)
char gReactPath[1600];
// A mod's fight for an armed Ashley (mods/<pack>/melee/partner.dat; runtime/ashley_fight.h)
char gPartnerPath[1600];
// A mod's strikes for Leon's fists (mods/<pack>/melee/fists.dat; runtime/fists.cpp)
char gFistsPath[1600];
// A mod's follow camera (mods/<pack>/melee/camera.cfg; runtime/follow_cam.cpp, patch 0967)
char gCameraPath[1600];

// the files of the pack being read that were switched off one by one (ModSwitch.java OFF_FILES, DevJunior,
// 11.12.2026: weapons of several packs at once): lower-case paths below the pack (or its files/)
char** gModOff;
int gModOffCount;

void readModOff(const char* packDir)
{
    for (int i = 0; i < gModOffCount; i++) {
        free(gModOff[i]);
    }
    free(gModOff);
    gModOff = 0;
    gModOffCount = 0;
    if (!packDir) {
        return;
    }
    char path[1600];
    snprintf(path, sizeof(path), "%s/.off-files", packDir);
    u32 size = 0;
    unsigned char* text = readWhole(path, &size);
    if (!text) {
        return;
    }
    for (u32 i = 0, start = 0; i <= size; i++) {
        if (i == size || text[i] == '\n' || text[i] == '\r') {
            if (i > start) {
                char* line = (char*) malloc(i - start + 1);
                for (u32 k = start; k < i; k++) {
                    line[k - start] = (char) tolower(text[k]);
                }
                line[i - start] = 0;
                gModOff = (char**) realloc(gModOff, sizeof(char*) * (gModOffCount + 1));
                gModOff[gModOffCount++] = line;
            }
            start = i + 1;
        }
    }
    free(text);
}

bool modOff(const char* name)
{
    for (int i = 0; i < gModOffCount; i++) {
        if (strcasecmp(gModOff[i], name) == 0) {
            return true;
        }
    }
    return false;
}

void modFolder(Disc& d, const char* pack, const char* full, const char* rel, int depth, int no)
{
    int count = 0;
    char** names = listDir(full, &count);
    for (int k = 0; k < count; k++) {
        char path[1600], name[600];
        snprintf(path, sizeof(path), "%s/%s", full, names[k]);
        snprintf(name, sizeof(name), "%s%s%s", rel, *rel ? "/" : "", names[k]);
        if (isDirectory(path)) {
            if (depth < 16) {
                modFolder(d, pack, path, name, depth + 1, no);
            }
            free(names[k]);
            continue;
        }
        // (first: 22.12.2026, one weapon chosen of a pack that is off leaves all its other files out, a mod's own too)
        if (modOff(name)) {
            re4_log("DVD: mod %s: %s is switched off on its own", pack, name);
            free(names[k]);
            continue;
        }
        if (strcmp(name, "melee/melee.dat") == 0) {
            if (strcmp(gMeleePath, path) != 0) {
                snprintf(gMeleePath, sizeof(gMeleePath), "%s", path);
                re4_log("DVD: mod %s: %s holds its melee motions", pack, name);
            }
            free(names[k]);
            continue;
        }
        if (strcmp(name, "melee/fists.dat") == 0) {
            if (strcmp(gFistsPath, path) != 0) {
                snprintf(gFistsPath, sizeof(gFistsPath), "%s", path);
                re4_log("DVD: mod %s: %s holds Leon's strikes with fists and feet", pack, name);
            }
            free(names[k]);
            continue;
        }
        if (strcmp(name, "melee/camera.cfg") == 0) {
            // the remake's follow camera to taste (runtime/follow_cam.cpp, CubeEvil4 Studio's Combat tab, "Camera")
            if (strcmp(gCameraPath, path) != 0) {
                snprintf(gCameraPath, sizeof(gCameraPath), "%s", path);
                re4_log("DVD: mod %s: %s holds the follow camera's shape", pack, name);
            }
            free(names[k]);
            continue;
        }
        if (strcmp(name, "melee/fists.cfg") == 0) {
            // the fists' tuning (runtime/fists.cpp, CubeEvil4 Studio's Combat tab, "Fists"): read next to fists.dat
            re4_log("DVD: mod %s: %s holds the fists' tuning", pack, name);
            free(names[k]);
            continue;
        }
        if (strcmp(name, "melee/react.dat") == 0) {
            if (strcmp(gReactPath, path) != 0) {
                snprintf(gReactPath, sizeof(gReactPath), "%s", path);
                re4_log("DVD: mod %s: %s holds the Ganados' reactions", pack, name);
            }
            free(names[k]);
            continue;
        }
        if (strcmp(name, "melee/partner.dat") == 0) {
            if (strcmp(gPartnerPath, path) != 0) {
                snprintf(gPartnerPath, sizeof(gPartnerPath), "%s", path);
                re4_log("DVD: mod %s: %s holds Ashley's fight", pack, name);
            }
            free(names[k]);
            continue;
        }
        if (strcmp(name, "leon/clips.dat") == 0) {
            if (strcmp(gRemakeClipsPath, path) != 0) {
                snprintf(gRemakeClipsPath, sizeof(gRemakeClipsPath), "%s", path);
                re4_log("DVD: mod %s: %s holds the remake Leon's clips", pack, name);
            }
            free(names[k]);
            continue;
        }
        if (strcmp(name, "leon/remake.dat") == 0) {
            if (strcmp(gRemakeLeonPath, path) != 0) {
                snprintf(gRemakeLeonPath, sizeof(gRemakeLeonPath), "%s", path);
                re4_log("DVD: mod %s: %s holds the remake's Leon (his own skeleton)", pack, name);
            }
            free(names[k]);
            continue;
        }
        if (strcmp(name, "melee/move.dat") == 0) {
            if (strcmp(gMovePath, path) != 0) {
                snprintf(gMovePath, sizeof(gMovePath), "%s", path);
                re4_log("DVD: mod %s: %s holds Leon's movements", pack, name);
            }
            free(names[k]);
            continue;
        }
        if (strcmp(name, "melee/fincam.dat") == 0) {
            // the finishers' cameras (runtime/finisher_cam.cpp, patch 0963): read next to the same pack's finish.dat
            re4_log("DVD: mod %s: %s holds the finishers' cameras", pack, name);
            free(names[k]);
            continue;
        }
        if (strcmp(name, "melee/combat.cfg") == 0) {
            // the combat's tuning (runtime/combat_tuning.cpp, CubeEvil4 Studio's Combat tab): read next to finish.dat
            re4_log("DVD: mod %s: %s holds the combat's tuning", pack, name);
            free(names[k]);
            continue;
        }
        if (strcmp(name, "melee/ganado.cfg") == 0) {
            // the Ganados' tuning (runtime/react.cpp, CubeEvil4 Studio's Combat tab, "Ganados"): read next to react.dat
            re4_log("DVD: mod %s: %s holds the Ganados' tuning", pack, name);
            free(names[k]);
            continue;
        }
        if (strcmp(name, "em/salvador.dat") == 0) {
            if (strcmp(gSalvadorPath, path) != 0) {
                snprintf(gSalvadorPath, sizeof(gSalvadorPath), "%s", path);
                re4_log("DVD: mod %s: %s holds Dr. Salvador's skin for every room", pack, name);
            }
            free(names[k]);
            continue;
        }
        if (strncmp(name, "items/", 6) == 0 && !strchr(name + 6, '/') && strlen(name) > 10 &&
            strcmp(name + strlen(name) - 4, ".dat") == 0) {
            bool have = false;
            for (int i = 0; i < gItemsCount; i++) {
                have |= strcmp(gItemsPath[i], path) == 0;
            }
            if (!have && gItemsCount < 8) {
                snprintf(gItemsPath[gItemsCount++], sizeof(gItemsPath[0]), "%s", path);
            }
            re4_log("DVD: mod %s: %s holds item models%s", pack, name, have || gItemsCount < 8 ? "" : " (8 files at most)");
            free(names[k]);
            continue;
        }
        if (strcmp(name, "melee/finish.dat") == 0) {
            if (strcmp(gFinishPath, path) != 0) {
                snprintf(gFinishPath, sizeof(gFinishPath), "%s", path);
                re4_log("DVD: mod %s: %s holds its finishers", pack, name);
            }
            free(names[k]);
            continue;
        }
        if (strncmp(name, "music/", 6) == 0 && !strchr(name + 6, '/')) {
            // a music mod's track (runtime/mod_music.cpp, runtime/music.cpp), no file of the disc either
            // (23.12.2026) where the app's menu put it, else where its name says
            const int places = re4_mod_music_pack_file(path);
            if (places < 0) {
                re4_mod_music_add(name + 6, path);
            }
            re4_log("DVD: mod %s: %s is music for runtime/music.cpp (%d picked places)", pack, name, places);
            free(names[k]);
            continue;
        }
        // a voice mod's cutscene voices (runtime/mod_voice.cpp, patch 0958), no file of the disc either: voice/<name>,
        // or the Steam release's own place BIO4/snd/bio4evt.xwb | .xsb (a PC mod's folder added as it is)
        const char* base = strrchr(name, '/') ? strrchr(name, '/') + 1 : name;
        const bool pcVoice = strncasecmp(base, "bio4evt.", 8) == 0 && base - name >= 4 &&
                             strncasecmp(base - 4, "snd/", 4) == 0;
        if ((strncmp(name, "voice/", 6) == 0 && !strchr(name + 6, '/')) || pcVoice) {
            re4_mod_voice_add(base, path);
            re4_log("DVD: mod %s: %s is for the cutscenes' voices (runtime/mod_voice.cpp)", pack, name);
            free(names[k]);
            continue;
        }
        if (strncmp(name, "codec/", 6) == 0) {
            // the radio box's portraits and calls.txt: the app reads them (CodecPortraits.java), no file of the disc
            re4_log("DVD: mod %s: %s is for the app's radio box", pack, name);
            free(names[k]);
            continue;
        }
        if (strcmp(name, "sound/quickslot.wav") == 0) {
            // the D-pad quick slots' sound (runtime/mod_sound.cpp), no file of the disc either
            re4_mod_sound_path_set(path);
            re4_log("DVD: mod %s: %s is the sound of the D-pad quick slots", pack, name);
            free(names[k]);
            continue;
        }
        if (strcmp(name, "ui/shortcuts.dat") == 0) {
            // the shortcut cross' shapes (runtime/shortcuts.cpp)
            re4_shortcut_icons_path_set(path);
            re4_log("DVD: mod %s: %s has the shapes of the shortcut cross", pack, name);
            free(names[k]);
            continue;
        }
        if (strcmp(name, "ui/hud.dat") == 0) {
            // the life ring's picture (runtime/hud_ring.cpp draws the ring in the game's place)
            re4_hud_ring_path_set(path);
            re4_log("DVD: mod %s: %s is the life ring", pack, name);
            free(names[k]);
            continue;
        }
        if (strcmp(name, "etc/item-aura.cfg") == 0) {
            re4_item_aura_path_set(path);
            re4_log("DVD: mod %s: %s holds the light over items", pack, name);
            free(names[k]);
            continue;
        }
        if (strcmp(name, "sound/weapons.dat") == 0 || strcmp(name, "sound/parry.wav") == 0) {
            // the weapons' sounds and the parry's moment (runtime/weapon_sound.cpp), no files of the disc either
            (name[6] == 'w' ? re4_weapon_sound_path_set : re4_parry_sound_path_set)(path);
            re4_log("DVD: mod %s: %s is for runtime/weapon_sound.cpp", pack, name);
            free(names[k]);
            continue;
        }
        s32 entry = lookup(d, name);
        // (03.12.2026, DevJunior's report: a pack zipped with its own folder, "Requiem Handcannon/em/wep15.drs") a
        // path that is no file of the disc but is one below its first folder: that file; of several such folders
        // (variants of one mod in one pack) the first keeps it
        const char* slash = strchr(name, '/');
        if ((entry <= 0 || isDir(d, (u32) entry)) && slash && slash[1]) {
            const s32 inner = lookup(d, slash + 1);
            if (inner > 0 && !isDir(d, (u32) inner)) {
                if (d.mod[inner] && strstr(d.mod[inner], pack)) {  // the same pack's already
                    re4_log("DVD: mod %s: %s is another variant of %s, left out (one pack per variant)", pack, name,
                            slash + 1);
                    free(names[k]);
                    continue;
                }
                if (d.mod[inner]) {
                    // (DevJunior, 05.12.2026: "no me deja cambiar de Skin y siempre me pone la misma": a pack holding
                    // a whole collection of skins in folders, "modsresidentevil4/Leon Asia/em/pl00.drs", came after
                    // the chosen skin's pack in name order and replaced its em/pl00.drs) a pack's own file at its
                    // place keeps it: a collection's variant only fills a file no other pack has
                    re4_log("DVD: mod %s: %s left out: %s is another pack's already (%s)", pack, name, slash + 1,
                            d.mod[inner]);
                    free(names[k]);
                    continue;
                }
                re4_log("DVD: mod %s: %s taken as %s (the pack's own folder)", pack, name, slash + 1);
                entry = inner;
            }
        }
        errno = 0;
        FILE* f = re4_mod_fopen(path);
        const int openErr = f ? 0 : errno;
        long size = -1;
        if (f && fseek(f, 0, SEEK_END) == 0) {
            size = ftell(f);
        }
        // a weapon's archive (em/wepNN.drs): the part the game reads into the weapon's place (its models and program,
        // the first part's size at 0x24) must fit, else ReadWepData writes past it (DevJunior, 12.12.2026: "se cierra
        // al usar la tmp", wep11 0x716e0, OSAllocFromHeap afterwards). Since patch 0987 (16.12.2026) a larger one
        // goes to a block of the mods' place (re4_wep_data_place) of RE4_MOD_WEP_MAX bytes
        u32 wepPart = 0;
        const char* wepBase = strrchr(name, '/');
        wepBase = wepBase ? wepBase + 1 : name;
        if (f && strlen(wepBase) == 9 && strncasecmp(wepBase, "wep", 3) == 0 && strcasecmp(wepBase + 5, ".drs") == 0
            && fseek(f, 0x24, SEEK_SET) == 0) {
            unsigned char b[4];
            if (fread(b, 1, 4, f) == 4) {
                wepPart = (u32) b[0] << 24 | (u32) b[1] << 16 | (u32) b[2] << 8 | b[3];
            }
        }
        if (f) {
            fclose(f);
        }
        if (wepPart > RE4_MOD_WEP_MAX) {
            re4_log("DVD: mod %s: %s is too large for the weapon's place (0x%x of 0x%x), left out: the disc's weapon "
                    "is used (convert it again in CubeEvil4 Studio)", pack, name, (unsigned) wepPart, RE4_MOD_WEP_MAX);
        } else if (entry <= 0 || isDir(d, (u32) entry)) {
            re4_log("DVD: mod %s: %s is not a file of disc %d, left out", pack, name, no + 1);
        } else if (size < 0 || size > 0x7FFFFFFFL) {
            // a file another app put into the app's folder may not be the app's to read (08.11.2026: a file
            // manager's copy, EACCES): the menu's "Add mod folder" copies it as the app's own
            re4_log("DVD: mod %s: %s cannot be read (%s), left out: add the mod through the app's menu (Mods)", pack,
                    name, openErr ? strerror(openErr) : "no size");
        } else {
            u32 was = word(d, (u32) entry, 2);
            if (!d.mod[entry]) {
                d.mods++;
            }
            free(d.mod[entry]);
            d.mod[entry] = strdup(path);
            putBe32(d.fst + entry * 12 + 8, (u32) size);
            re4_log("DVD: mod %s: %s replaces the disc's file (%u bytes, on the disc %u)", pack, name, (unsigned) size,
                    (unsigned) was);
        }
        free(names[k]);
    }
    free(names);
}

void applyMods(Disc& d, int no)
{
    gModsGeneration++;
    re4_shortcut_icons_path_set("");
    re4_hud_ring_path_set("");
    re4_mod_sound_path_set("");  // a pack switched off takes its sound along
    re4_weapon_sound_path_set("");
    re4_parry_sound_path_set("");
    re4_item_aura_path_set(0);
    re4_mod_voice_reset();       // ... and its voices
    // the packs of the data folder, and those from the app's shop in its internal folder (RE4_SHOP_DIR, ModShop.java;
    // shop_file.h), together in name order; the app gives a name to one of them only
    char mods[2][1200];
    snprintf(mods[0], sizeof(mods[0]), "%s/mods", gDataDir);
    const char* shop = getenv("RE4_SHOP_DIR");
    snprintf(mods[1], sizeof(mods[1]), "%s", shop ? shop : "");
    int count[2] = {}, at[2] = {};
    char** packs[2] = {listDir(mods[0], &count[0]), shop && *shop ? listDir(mods[1], &count[1]) : 0};
    while (at[0] < count[0] || at[1] < count[1]) {
        const int w = at[0] >= count[0] ||
                      (at[1] < count[1] && strcmp(packs[1][at[1]], packs[0][at[0]]) < 0) ? 1 : 0;
        char* pack = packs[w][at[w]++];
        char full[1400];
        snprintf(full, sizeof(full), "%s/%s", mods[w], pack);
        char off[1500];
        snprintf(off, sizeof(off), "%s/.off", full);
        if (isDirectory(full) && access(off, F_OK) == 0) {
            // switched off in the app's menu (ModSwitch.java, wish of DevJunior, 09.11.2026: several skins kept)
            re4_log("DVD: mod %s is switched off", pack);
        } else if (isDirectory(full)) {
            char files[1500];
            snprintf(files, sizeof(files), "%s/files", full);
            if (!d.mod) {
                d.mod = (char**) calloc(d.count, sizeof(char*));
            }
            readModOff(full);
            modFolder(d, pack, isDirectory(files) ? files : full, "", 0, no);
            readModOff(nullptr);
        }
        free(pack);
    }
    free(packs[0]);
    free(packs[1]);
    if (d.mods) {
        re4_log("DVD: disc %d: %u files from mods", no + 1, (unsigned) d.mods);
    }
}

void freeDisc(Disc& d)
{
    unloadDisc(d);  // (the merge of upstream 1.2.x: one way to let a disc go, its pack's and its mods' files)
}

s32 entryForStart(const Disc& d, u32 startAddr, u32 length)
{
    for (u32 i = 1; i < d.count; i++) {
        if (!isDir(d, i) && word(d, i, 1) == startAddr && word(d, i, 2) == length) {
            return (s32) i;
        }
    }
    return -1;
}

// Reads `length` bytes at `offset` of the file; beyond its end the drive
// would return the next sectors of the disc, the port returns zeros.
s32 readFile(DVDFileInfo* fi, void* dst, s32 length, s32 offset)
{
    Disc* d = current();
    if (!d || length < 0 || offset < 0) {
        return -1;
    }
    s32 entry = entryForStart(*d, fi->startAddr, fi->length);
    if (entry < 0) {
        // A file opened before the disc swap (a stream still fading out while a save from the other disc
        // loads: the title's music, a tester's report 01.11.2026) keeps reading its own file on the disc it
        // was opened on. The drive would read the new disc's sectors there; refused, the stream waited for
        // its data for ever and held its slot, and later room streams in that slot stayed silent.
        Disc& other = gDiscs[gCurrent ^ 1];
        if (other.loaded && (entry = entryForStart(other, fi->startAddr, fi->length)) >= 0) {
            static int toldOther;
            if (toldOther++ < 4) {
                re4_log("DVD: read at 0x%x of a file opened on disc %d (before the disc change)",
                        (unsigned) fi->startAddr, (gCurrent ^ 1) + 1);
            }
            d = &other;
        }
    }
    if (entry < 0) {
        static int toldEntry;
        if (toldEntry++ < 8) {
            re4_log("DVD: read of 0x%x bytes at 0x%x refused: no file starts at 0x%x with %u bytes",
                    (unsigned) length, (unsigned) offset, (unsigned) fi->startAddr, (unsigned) fi->length);
        }
        return -1;
    }
    char path[2048];
    filePath(*d, (u32) entry, path, sizeof(path));
    FILE* f = re4_mod_fopen(path);
    if (!f) {
        re4_log("DVD: cannot open %s", path);
        noteProblem(*d, path, "missing on this device (it cannot be opened)");
        return -1;
    }
    size_t got = 0;
    if (fseek(f, offset, SEEK_SET) == 0) {
        got = fread(dst, 1, (size_t) length, f);
    }
    long fileSize = -1;
    if (fseek(f, 0, SEEK_END) == 0) {
        fileSize = ftell(f);
    }
    fclose(f);
    if (length == 0x400) {
        // a part table that came back as zeros (patch 0113 reads it again): say where it came from
        static int toldZero;
        bool zeros = got > 0;
        for (size_t i = 0; i < got && zeros; i++) {
            zeros = ((const unsigned char*) dst)[i] == 0;
        }
        if (zeros && toldZero++ < 8) {
            re4_log("DVD: %s: 0x400 bytes at 0x%x read as zeros (got %u; the file is %ld bytes on the device, "
                    "%u on the disc)", path, (unsigned) offset, (unsigned) got, fileSize, (unsigned) fi->length);
        }
    }
    if (got < (size_t) length) {
        memset((char*) dst + got, 0, (size_t) length - got);
        // inside the file's length on the disc, the file on the device is shorter: an import
        // that did not finish, or a file changed since (Xiaomi report 23.10.2026: r325 read a part
        // table of zeros and the game read parts of size 0 for ever); a few lines at most
        static int told;
        if ((u32) offset + got < fi->length && told < 8) {
            told++;
            re4_log("DVD: %s: only %u of %u bytes at 0x%x on the device (the file has %u on the disc): "
                    "import the disc again",
                    path, (unsigned) got, (unsigned) length, (unsigned) offset, (unsigned) fi->length);
        }
        if ((u32) offset + got < fi->length) {
            char why[160];
            snprintf(why, sizeof(why), "shorter on this device than on the disc (%ld of %u bytes)", fileSize,
                     (unsigned) fi->length);
            noteProblem(*d, path, why);
        }
    }
    return length;
}

}  // namespace

extern "C" {

// A part table (0x400 bytes, host byte order, 32 entries of 8 words) must end in TRANS_EOF and may
// only hold known part types; entry 0 is the file's own record (patch 0113, cDvdQueue::readInit).
// 0 = good, 1 = read it again, 2 = give up. The counter belongs to the one table in flight: the
// game's header_buff is shared by all queues.
int re4_dvd_header_check(const void* table, const char* name, unsigned offset, unsigned length, int depth)
{
    static int retries;
    static unsigned retryOffset;  // the table the retries count for (a read cancelled meanwhile starts over)
    static char retryName[64];
    const u32* w = (const u32*) table;
    bool eof = false, known = true;
    for (int i = 1; i < 32 && !eof; i++) {
        u32 type = w[i * 8];
        if (type == 0xFFFFFFFFu) {
            eof = true;
        } else if (type > 4 && type != 0xFFFFFFFEu) {
            known = false;
        }
    }
    if (eof && known) {
        retries = 0;
        return 0;
    }
    if (retries && (retryOffset != offset || strncmp(retryName, name ? name : "", sizeof(retryName) - 1) != 0)) {
        retries = 0;
    }
    retryOffset = offset;
    snprintf(retryName, sizeof(retryName), "%s", name ? name : "");
    bool zeros = true;
    for (int i = 0; i < 256 && zeros; i++) {
        zeros = w[i] == 0;
    }
    char head[3 * 32 + 1];
    for (int i = 0; i < 32; i++) {
        snprintf(head + i * 3, 4, "%02x ", ((const unsigned char*) table)[i]);
    }
    re4_log("DVD: %s (depth %d, at 0x%x, file length %u): the part table is %s (%s); first bytes %s(try %d)",
            name ? name : "?", depth, (unsigned) offset, (unsigned) length,
            zeros ? "all zeros" : "no good", eof ? "unknown part type" : "no end marker", head, retries + 1);
    if (++retries < 3) {
        return 1;
    }
    retries = 0;
    re4_log("DVD: %s: giving up; import the disc again (the file on the device is damaged or unreadable)",
            name ? name : "?");
    Disc* d = current();
    s32 entry = d && name ? lookup(*d, name) : -1;
    if (entry > 0) {
        char path[2048];
        filePath(*d, (u32) entry, path, sizeof(path));
        noteProblem(*d, path, zeros ? "its start reads as zeros on this device (the file is damaged)"
                                    : "its start is damaged on this device (no valid part table)");
    }
    return 2;
}

void re4_set_data_dir(const char* dir)
{
    snprintf(gDataDir, sizeof(gDataDir), "%s", dir);
    for (Disc& d : gDiscs) {
        unloadDisc(d);
    }
    gCurrent = -1;
}

volatile int gPackWantedId = -1;  // the restart's pack (its id in the packs' folder), -1 the one before

// The app's restart (re4_core_restart_game): a language pack on or off from the next restart on, which one (id, 0
// the one before), and the game language of that restart (2..6; 0 the Japanese mode with a pack on, else it stays).
void re4_language_pack_want(int on, int language, int id)
{
    packSetUp();
    if ((language >= 2 && language <= 6) || (on && language == 0)) {
        gPackLanguage = language;
    }
    if (id > 0) {
        gPackWantedId = id;
    }
    gPackWanted = on ? 1 : 0;
}

// The language pack in use is written right to left (Arabic, overlay.tsv "R\t1"): runtime/text_rtl.cpp, patch 0267
int re4_language_pack_rtl(void)
{
    return gPackOn && gPackRtl;
}

// A language pack for the Japanese slot is on (or turned on by the restart now running): the game may play in its
// Japanese mode with the European discs (runtime/game_language.cpp).
int re4_language_pack_japanese(void)
{
    packSetUp();
    int on = gPackWanted >= 0 ? gPackWanted : gPackOn;
    if (!on) {
        return 0;
    }
    if (gPackWantedId > 0) {
        packChoose(gPackWantedId);
    }
    return packLanguageOf() == 0;
}

// At the restart, on the game thread before the soft reset (runtime/game_language.cpp): both discs read again with
// or without the pack (its files and their lengths, the FST in MEM1), so the game, which reads etc/core.das again at
// the reset, gets the pack's texts or the disc's. The language may have changed with the restart, which decides
// whether the pack applies (applyPack).
void re4_language_pack_switch(void)
{
    packSetUp();
    int wanted = gPackWanted;
    if (wanted < 0) {
        return;
    }
    if (gPackWantedId > 0) {
        packChoose(gPackWantedId);
        gPackWantedId = -1;
    }
    if (!gPackDir[0]) {
        return;
    }
    gPackWanted = -1;
    gPackOn = wanted;
    int inserted = gCurrent;
    for (Disc& d : gDiscs) {
        unloadDisc(d);
    }
    gCurrent = -1;
    re4_log("DVD: language pack %s at the restart: %s", gPackDir, wanted ? "on" : "off");
    if (inserted >= 0) {
        insertDisc(inserted);
    }
}

int re4_language_pack_on(void)
{
    packSetUp();
    return gPackOn && gPackDir[0];
}

const char* re4_data_dir(void)
{
    return gDataDir;
}

const char* re4_core_disc_problem(void)
{
    return gProblemSet.load(std::memory_order_acquire) ? gProblem : "";
}

int re4_dvd_inserted_disc(void)
{
    return current() ? gCurrent : -1;
}

int re4_disc_release(void)
{
    Disc* d = current();
    return d ? d->release : RE4_DISC_UNKNOWN;
}

int re4_disc_retail_eu(void)
{
    return re4_disc_release() == RE4_DISC_RETAIL_EU;
}

int re4_disc_retail_us(void)
{
    return re4_disc_release() == RE4_DISC_RETAIL_US;
}

int re4_disc_retail_jp(void)
{
    return re4_disc_release() == RE4_DISC_RETAIL_JP;
}

int re4_disc_retail_kr(void)
{
    Disc* d = current();
    return d && d->release == RE4_DISC_RETAIL_JP && d->korean;
}

int re4_disc_retail(void)
{
    int release = re4_disc_release();
    return release == RE4_DISC_RETAIL_EU || release == RE4_DISC_RETAIL_US || release == RE4_DISC_RETAIL_JP;
}

// The size of a file's body (part 0 of its part table, or the unpacked size of a yz2 body): what a
// read of the file writes to memory. 0: none to tell (no such file, no part table with the body first).
static u32 bodySize(const char* name)
{
    Disc* d = current();
    s32 entry = d ? lookup(*d, name) : -1;
    if (entry < 0 || isDir(*d, (u32) entry)) {
        return 0;
    }
    char path[1400];
    filePath(*d, (u32) entry, path, sizeof(path));
    unsigned char head[0x440];
    FILE* f = re4_mod_fopen(path);
    size_t got = f ? fread(head, 1, sizeof(head), f) : 0;
    if (f) {
        fclose(f);
    }
    if (got < 0x440 || be32(head + 0x20) != 0) {
        return 0;  // no part table with the body first: the game's read reports it
    }
    u32 size = be32(head + 0x24);
    unsigned long packed = 0, unpacked = 0;
    char text[0x40];
    memcpy(text, head + 0x400, sizeof(text) - 1);
    text[sizeof(text) - 1] = 0;
    if (isxdigit((unsigned char) text[0]) && strchr(text, '\t') && strchr(text, '\n') &&
        sscanf(text, "%lx\t%lx", &packed, &unpacked) == 2 && unpacked > 0) {
        size = (u32) unpacked;  // a yz2 body: its header names the unpacked size
    }
    return size;
}

// The place of the core archive (patch 0117, read.cpp CoreDataRead): the debug build reads
// etc/core.das to the fixed 0x80578000 with room for CORE_DATA_MAX (0x234000) bytes, up to the
// option data at 0x807AC000. The European release's core is 0x23AC40 bytes: there it overran
// the option data ("CORE_DATA IS TOO LARGE", 26.10.2026). A larger core goes to a range of the
// development half of MEM1 nothing else uses (RE4_MEM1_CORE_ALT_ADDR); 0 keeps the fixed place,
// so the debug build's core stays where it was. The size is the body's (part 0 of the part
// table, unpacked size of a yz2 body), what the game's read writes to memory.
void* re4_core_data_place(const char* name, unsigned fixedMax)
{
    u32 size = bodySize(name);
    if (size <= fixedMax) {
        return 0;
    }
    if (size > RE4_MEM1_CORE_ALT_MAX) {
        re4_log("DVD: %s: core of %u bytes, larger than the %u bytes of either place", name, size,
                RE4_MEM1_CORE_ALT_MAX);
        return 0;
    }
    re4_log("DVD: %s: core of %u bytes (fixed place %u, %s), read to 0x%08x", name, size, fixedMax,
            releaseName(current()->release), RE4_MEM1_CORE_ALT_ADDR);
    return (void*) (unsigned long) RE4_MEM1_CORE_ALT_ADDR;
}

// The place of a player archive (patch 0901, read.cpp ReadPlayerData; mods, wish of DevJunior,
// 08.11.2026): the game reads the player's file to the fixed 0x807EC000 with room for 0x118000 bytes
// (Leon) up to the weapon data. A skin converted from the PC release (port/tools/uhd_skin_convert.py)
// is several times larger: it goes to the free end of the development half of MEM1
// (RE4_MEM1_PLAYER_ALT_ADDR); 0 keeps the fixed place, as for every file of the discs.
// The player's file came from a mod (re4_player_data_place, before each read of it): patch 0901 lets
// cutscenes draw Leon's body with his archive's textures then.
static int gPlayerModded;
static char gPlayerPath[1600];  // the file the player's archive was last read from (re4_look_own)
static char gPlayerStem[8];  // "pl00" (re4_mod_event_tpl)

// The active mods' melee archive (see gMeleePath), "" without one.
const char* re4_mod_melee_path(void)
{
    return gMeleePath;
}

// The runtime test's (game_probe.cpp re4probe_melee): the archive as a mod pack would name it
void re4_mod_melee_path_set(const char* path)
{
    snprintf(gMeleePath, sizeof(gMeleePath), "%s", path);
}

// The active mods' follow camera (see gCameraPath), "" without it; the second for the runtime test.
const char* re4_mod_camera_path(void)
{
    return gCameraPath;
}

void re4_mod_camera_path_set(const char* path)
{
    snprintf(gCameraPath, sizeof(gCameraPath), "%s", path);
}

// The active mods' strikes for Leon's fists (see gFistsPath), "" without them; the second for the runtime test.
const char* re4_mod_fists_path(void)
{
    return gFistsPath;
}

void re4_mod_fists_path_set(const char* path)
{
    snprintf(gFistsPath, sizeof(gFistsPath), "%s", path);
}

// The active mods' reactions for the Ganados (see gReactPath), "" without them; the second for the runtime test.
const char* re4_mod_react_path(void)
{
    return gReactPath;
}

void re4_mod_react_path_set(const char* path)
{
    snprintf(gReactPath, sizeof(gReactPath), "%s", path);
}

// The active mods' fight for an armed Ashley (see gPartnerPath), "" without it.
const char* re4_mod_partner_path(void)
{
    return gPartnerPath;
}

void re4_mod_partner_path_set(const char* path)
{
    snprintf(gPartnerPath, sizeof(gPartnerPath), "%s", path);
}

// The active mods' clips for the remake branch's Leon (see gRemakeClipsPath), "" without them.
const char* re4_mod_remake_clips_path(void)
{
    return gRemakeClipsPath;
}

void re4_mod_remake_clips_path_set(const char* path)
{
    snprintf(gRemakeClipsPath, sizeof(gRemakeClipsPath), "%s", path);
}

// The active mods' Leon of the remake branch (see gRemakeLeonPath), "" without one; the second for the runtime test.
const char* re4_mod_remake_leon_path(void)
{
    return gRemakeLeonPath;
}

void re4_mod_remake_leon_path_set(const char* path)
{
    snprintf(gRemakeLeonPath, sizeof(gRemakeLeonPath), "%s", path);
}

// The active mods' movements for Leon (see gMovePath), "" without them; the second for the runtime test.
const char* re4_mod_move_path(void)
{
    return gMovePath;
}

void re4_mod_move_path_set(const char* path)
{
    snprintf(gMovePath, sizeof(gMovePath), "%s", path);
}

// The active mods' finishers (see gFinishPath), "" without them.
const char* re4_mod_finish_path(void)
{
    return gFinishPath;
}

// The active mods' Dr. Salvador (see gSalvadorPath), "" without one; the second for the runtime test.
const char* re4_mod_salvador_path(void)
{
    return gSalvadorPath;
}

// The active mods' item models (see gItemsPath); the third for the runtime test.
int re4_mod_items_count(void)
{
    return gItemsCount;
}

const char* re4_mod_items_path(int i)
{
    return i >= 0 && i < gItemsCount ? gItemsPath[i] : "";
}

void re4_mod_items_path_set(const char* path)
{
    if (gItemsCount < 8) {
        snprintf(gItemsPath[gItemsCount++], sizeof(gItemsPath[0]), "%s", path);
    }
}

void re4_mod_salvador_path_set(const char* path)
{
    snprintf(gSalvadorPath, sizeof(gSalvadorPath), "%s", path);
}

// The runtime test's: the finishers' archive as a mod pack would name it
void re4_mod_finish_path_set(const char* path)
{
    snprintf(gFinishPath, sizeof(gFinishPath), "%s", path);
}

// Patch 0914 (runtime/mod_place.cpp): the bytes a read of `name` writes (its size, or its body's when larger) when a
// mod replaces it, 0 for the disc's own file.
int re4_mod_file_bytes(const char* name)
{
    Disc* d = current();
    s32 entry = d ? lookup(*d, name) : -1;
    if (entry <= 0 || isDir(*d, (u32) entry) || !d->mod || !d->mod[entry]) {
        return 0;
    }
    u32 size = word(*d, (u32) entry, 2);
    const u32 body = bodySize(name);
    return (int) (body > size ? body : size);
}

// runtime/skin_hands.cpp (libre4_main) hands its check over at its start: the platform does not link the game hooks
static int (*gWholeBody)(void);
void re4_set_whole_body_check(int (*check)(void))
{
    gWholeBody = check;
}

int re4_player_modded(void)
{
    return gPlayerModded;
}

// Patch 0901, ExePacket_SetParts: a part an event attaches to Leon. A skin (the PC mods replace pl08, Leon
// without the jacket) takes its own pl000e for the jacket parts of costume 0 (ev000e / ev001e), as costumes
// 1 and 2 do on the disc; 1 = take it. Each part is logged while the player's file is a mod.
int re4_mod_event_part(const char* name, const char* bin, const char* tpl, const char* oya, int costume)
{
    if (!gPlayerModded) {
        return 0;
    }
    const int jacket = costume == 0 && (strcmp(name, "ev000e") == 0 || strcmp(name, "ev001e") == 0);
    re4_log("Event: part %s (%s, %s) on %s%s", name, bin, tpl, oya, jacket ? ": the skin's pl000e" : "");
    return jacket;
}

// Patch 0906 (event.cpp ExePacket_SetPartsSub): the player archive's part to draw instead of an event's Leon head
// part while the player's file is a mod (DevJunior, 10.11.2026: the cutscenes showed the disc's face with every skin):
// ev0001 (the event's head with its face shapes) -> 6 (the skin's head), ev0002 (the event's eyes) -> 8 (the skin's
// face); 0 keeps the event's. Only on Leon's event body (pl0000).
int re4_mod_event_head(const char* name, const char* oya)
{
    if (!gPlayerModded || name == 0 || oya == 0 || strcmp(oya, "pl0000") != 0) {
        return 0;
    }
    // a whole-body skin (CubeEvil4 Studio's GTA skins, runtime/skin_hands.cpp; DevJunior, 19.11.2026: Leon's hands
    // showed in the cutscenes): every part of the event's Leon (ev00.., the hands, the jacket, head and eyes) is
    // drawn as the skin's folded hand (archive part 0x12): nothing
    if (gWholeBody && gWholeBody() && strncmp(name, "ev00", 4) == 0) {
        re4_log("Event: part %s on %s: hidden (a whole-body skin)", name, oya);
        return 0x12;
    }
    // (patch 1070; DevJunior, 01.01.2027: "en las secciones del rio y la infectada elijan la del mod") Leon infected, r11bs00: a
    // second head over his (ev0001a) and forearms (ev000a, ev000b) for the veins, in the shape and skin of the disc's Leon
    if (strcmp(name, "ev000a") == 0 || strcmp(name, "ev000b") == 0) {
        re4_log("Event: part %s on %s: the disc's Leon's forearm, left out (a skin)", name, oya);
        return -1;
    }
    const int own = strncmp(name, "ev0001", 6) == 0 ? 6 : strncmp(name, "ev0002", 6) == 0 ? 8 : 0;
    if (own != 0) {
        re4_log("Event: part %s on %s: drawn as the skin's %s (archive part %d)", name, oya,
                own == 6 ? "head" : "face", own);
    }
    return own;
}

// Patch 0910 (Sscrn/ss_model.cpp tel00ModelInit): 1 = the codec's Leon takes the skin's head and face (archive 6 and
// 8) in place of the codec's own head (DevJunior, 11.11.2026: the radio calls showed the disc's face), while the
// player's file is a mod; logged.
int re4_mod_codec_head(void)
{
    if (gPlayerModded) {
        re4_log("Codec: Leon's head and face are the skin's (archive parts 6, 8)");
    }
    return gPlayerModded;
}

// Patch 0907 (shape.cpp ShapeSet): an event's Leon head (ev0001) and the skin's head patch 0906 draws in its place,
// when the skin's head carries the event head's face shapes (port/tools/skin_shapes.py): the skin's head then plays
// each face animation the event sets on its head. A pair counts while both model infos still hold the models they
// held when paired (the game reuses model infos for other parts later). Few heads at a time: the oldest pair goes.
namespace {
struct ShapePair {
    void* event;
    void* eventModel;
    void* skin;
    void* skinModel;
};
ShapePair gShapePairs[4];
unsigned gShapePairNext;
} // namespace

void re4_mod_shape_pair(void* event_info, void* event_model, void* skin_info, void* skin_model)
{
    if (event_info == 0 || skin_info == 0 || event_info == skin_info) {
        return;
    }
    ShapePair* slot = &gShapePairs[gShapePairNext++ % 4];
    for (ShapePair& p : gShapePairs) {
        if (p.event == event_info || p.skin == event_info || p.event == skin_info || p.skin == skin_info) {
            slot = &p; // one pair per model info
            break;
        }
    }
    *slot = ShapePair{event_info, event_model, skin_info, skin_model};
    re4_log("Mods: the skin's head plays the face animation of the head it stands in for");
}

// The skin's head paired with an event head that still holds its model, and the model the skin's head held when
// paired (*skin_model; the game checks it on its model info); 0 none.
void* re4_mod_shape_twin(void* info, void* model, void** skin_model)
{
    if (info == 0) {
        return 0;
    }
    for (ShapePair& p : gShapePairs) {
        if (p.event == info) {
            if (p.eventModel != model) {
                p = ShapePair{}; // a model info used for something else since
                return 0;
            }
            if (skin_model != 0) {
                *skin_model = p.skinModel;
            }
            return p.skin;
        }
    }
    return 0;
}

void* re4_player_data_place(const char* name, unsigned fixedMax)
{
    {
        Disc* d = current();
        s32 entry = d ? lookup(*d, name) : -1;
        const int modded = entry > 0 && d->mod && d->mod[entry] ? 1 : 0;
        if (modded != gPlayerModded) {
            re4_log("DVD: %s: the player's file is %s", name, modded ? "a mod's" : "the disc's");
        }
        gPlayerModded = modded;
        // the player file's character ("em/pl00.drs" -> pl00) for re4_mod_event_tpl
        {
            const char* slash = strrchr(name, '/');
            snprintf(gPlayerStem, sizeof(gPlayerStem), "%.4s", slash ? slash + 1 : name);
            gPlayerPath[0] = 0;
            if (entry > 0) filePath(*d, (u32) entry, gPlayerPath, sizeof(gPlayerPath));
        }
    }
    u32 size = bodySize(name);
    if (size <= fixedMax) {
        return 0;
    }
    // (Mods, 22.11.2026) always the mods' place (runtime/mod_place.cpp): the MEM1 place used before for up to 6 MB
    // (RE4_MEM1_PLAYER_ALT_ADDR, 0x82600000) lies in the game's heaps and the cheats' places since upstream's 1.1.0
    // (re4_mem1_map.h)
    if (void* p = re4_mod_player_place(size)) {
        re4_log("DVD: %s: player data of %u bytes (fixed place %u), read to %p (the mods' place)", name, size,
                fixedMax, p);
        return p;
    }
    re4_log("DVD: %s: player data of %u bytes, larger than the %u bytes of every place: the fixed one, "
            "it runs over the weapon data", name, size, RE4_MOD_PLAYER_MAX);
    return 0;
}

// The place of a weapon (patch 0987, read.cpp ReadWepData; DevJunior, 16.12.2026: "quita el límite de las armas"): the
// game reads a weapon to the fixed 0x80904000 with room for 0x70000 bytes. A mod's weapon larger than that goes to a
// block of the mods' place, taken the first time and kept (RE4_MOD_WEP_MAX, the mods check it when they are added);
// 0 keeps the fixed place, as for every file of the discs.
void* re4_wep_data_place(const char* name)
{
    static void* place;
    re4_weapon_sound_file(name);
    const u32 size = bodySize(name);
    if (size <= 0x70000) {
        return 0;
    }
    if (size > RE4_MOD_WEP_MAX) {
        re4_log("DVD: %s: weapon data of %u bytes, larger than the %u of the mods' weapon place", name, size,
                RE4_MOD_WEP_MAX);
        return 0;
    }
    if (!place) {
        place = re4_mod_place_alloc(RE4_MOD_WEP_MAX, "a mod's weapon larger than its place");
        re4_mod_place_keep(place);  // InitModule frees the weapon's module with this as its data: kept for the next
    }
    if (!place) {
        re4_log("DVD: %s: weapon data of %u bytes, no room in the mods' place", name, size);
        return 0;
    }
    re4_log("DVD: %s: weapon data of %u bytes (fixed place 458752), read to %p (the mods' place)", name, size, place);
    return place;
}

// The place of the option menu's data (patch 0121, read.cpp OptionDataRead): the debug build reads
// SS/<lang>/option.dat to the fixed 0x807AC000 with room for OPTION_DATA_MAX (0x40000) bytes, up to
// the player data at 0x807EC000. On the European discs only the English one fits (0x3FBA0 bytes);
// German, French, Spanish and Italian are 0x44000 to 0x4C2C0 (the European OptionDataRead reads to
// 0x80784000 and has no limit). A larger one goes behind the core's second place
// (RE4_MEM1_OPTION_ALT_ADDR); 0 keeps the fixed place. The file is read whole.
void* re4_option_data_place(const char* name, unsigned fixedMax)
{
    Disc* d = current();
    s32 entry = d ? lookup(*d, name) : -1;
    if (entry < 0 || isDir(*d, (u32) entry)) {
        return 0;
    }
    u32 size = word(*d, (u32) entry, 2);
    if (size <= fixedMax) {
        return 0;
    }
    if (size > RE4_MEM1_OPTION_ALT_MAX) {
        re4_log("DVD: %s: option data of %u bytes, larger than the %u bytes of either place", name, size,
                RE4_MEM1_OPTION_ALT_MAX);
        return 0;
    }
    re4_log("DVD: %s: option data of %u bytes (fixed place %u, %s), read to 0x%08x", name, size, fixedMax,
            releaseName(d->release), RE4_MEM1_OPTION_ALT_ADDR);
    return (void*) (unsigned long) RE4_MEM1_OPTION_ALT_ADDR;
}

// The start without the frame pace (patch 0085, cDvd::readProcMain; wish of
// the project owner, 19.10.2026): until the first SS/<lang>/title.dat is in,
// the game's read queue takes its next step at once instead of the next
// frame, with one frame's wait after every 64 steps (the other tasks, and a
// read that keeps failing). RE4_DVD_BOOT_FAST=0: the game's pace throughout.
static int gBootFast = -1;  // -1: not asked yet, 1: the start, 0: done or off
static unsigned gBootSteps, gBootWaits;

int re4_dvd_boot_fast(void)
{
    if (gBootFast < 0) {
        const char* v = getenv("RE4_DVD_BOOT_FAST");
        gBootFast = v && *v == '0' ? 0 : 1;
        re4_log(gBootFast ? "DVD: the start's reads without the frame pace (until title.dat)"
                          : "DVD: RE4_DVD_BOOT_FAST=0, the game's read pace throughout");
    }
    if (!gBootFast) {
        return 0;
    }
    if (++gBootSteps % 64 == 0) {
        gBootWaits++;
        return 0;
    }
    return 1;
}

// The queue finished a read (patch 0085): the first title.dat ends the start.
void re4_dvd_read_done(const char* name)
{
    static const char kTitle[] = "/title.dat";
    if (gBootFast != 1 || !name) {
        return;
    }
    size_t n = strlen(name), k = sizeof(kTitle) - 1;
    if (n < k || strcasecmp(name + n - k, kTitle) != 0) {
        return;
    }
    gBootFast = 0;
    re4_log("DVD: start reads done (%s): %u steps without a frame's wait, %u with; the game's pace from here",
            name, gBootSteps - gBootWaits, gBootWaits);
}

s32 DVDConvertPathToEntrynum(const char* path)
{
    Disc* d = current();
    return d ? lookup(*d, path) : -1;
}

int DVDFastOpen(s32 entrynum, DVDFileInfo* fi)
{
    Disc* d = current();
    if (!d || entrynum <= 0 || (u32) entrynum >= d->count || isDir(*d, (u32) entrynum)) {
        return 0;
    }
    fi->startAddr = word(*d, (u32) entrynum, 1);
    fi->length = word(*d, (u32) entrynum, 2);
    fi->callback = 0;
    fi->cb.state = kStateEnd;
    fi->cb.transferredSize = 0;
    return 1;
}

int DVDOpen(const char* path, DVDFileInfo* fi)
{
    s32 entry = DVDConvertPathToEntrynum(path);
    if (entry < 0) {
        re4_log("DVD: DVDOpen: %s not on disc", path);
        return 0;
    }
    return DVDFastOpen(entry, fi);
}

int DVDClose(DVDFileInfo* fi)
{
    (void) fi;
    return 1;
}

// The end of a read: state and callback (result -3: cancelled).
static void finishRead(void* object, int result)
{
    DVDFileInfo* fi = (DVDFileInfo*) object;
    fi->cb.state = result == kResultCanceled ? kStateCanceled : result < 0 ? -1 : kStateEnd;
    if (fi->callback) {
        fi->callback(result, fi);
    }
}

int DVDReadAsyncPrio(DVDFileInfo* fi, void* addr, s32 length, s32 offset, DVDCallback callback, s32 prio)
{
    (void) prio;
    fi->cb.command = kCommandRead;
    fi->cb.addr = addr;
    fi->cb.length = (u32) length;
    fi->cb.offset = (u32) offset;
    fi->callback = callback;
    fi->cb.state = kStateBusy;
    s32 result = readFile(fi, addr, length, offset);
    fi->cb.transferredSize = result > 0 ? (u32) result : 0;
    if (re4_os_in_interrupt() && re4_os_defer(finishRead, fi, result)) {
        return 1;  // busy until the interrupt handler has returned
    }
    finishRead(fi, result);
    return 1;
}

int DVDReadAsync(DVDFileInfo* fi, void* addr, s32 length, s32 offset, DVDCallback callback)
{
    return DVDReadAsyncPrio(fi, addr, length, offset, callback, 2);
}

s32 DVDReadPrio(DVDFileInfo* fi, void* addr, s32 length, s32 offset, s32 prio)
{
    (void) prio;
    s32 result = readFile(fi, addr, length, offset);
    fi->cb.transferredSize = result > 0 ? (u32) result : 0;
    fi->cb.state = result < 0 ? -1 : kStateEnd;
    return result;
}

s32 DVDGetCommandBlockStatus(const DVDCommandBlock* block)
{
    if (block->state == kStateBusy || block->state == kStateCanceled) {
        return block->state;
    }
    return block->state < 0 ? -1 : kStateEnd;
}

s32 DVDGetDriveStatus(void)
{
    return kStateEnd;
}

u32 DVDGetTransferredSize(DVDFileInfo* fi)
{
    return fi->cb.transferredSize;
}

int DVDCancelAsync(DVDCommandBlock* block, DVDCBCallback callback)
{
    // a read still waiting for its completion ends as cancelled (its callback
    // gets -3, as from the drive)
    re4_os_deferred_set(finishRead, block, kResultCanceled);
    if (callback) {
        callback(0, block);
    }
    return 1;
}

// The synchronous form (gcci.c, the CRI file interface): as DVDCancelAsync.
s32 DVDCancel(volatile DVDCommandBlock* block)
{
    re4_os_deferred_set(finishRead, (void*) block, kResultCanceled);
    return 0;
}

s32 DVDCancelAll(void)
{
    return 0;
}

DVDDiskID* DVDGetCurrentDiskID(void)
{
    current();
    re4_mem1_init();
    return (DVDDiskID*) (unsigned long) RE4_MEM1_BASE;
}

void* DVDGetFSTLocation(void)
{
    current();
    re4_mem1_init();
    return (void*) (unsigned long) *(volatile u32*) (unsigned long) (RE4_MEM1_BASE + 0x38);
}

int DVDCompareDiskID(const DVDDiskID* a, const DVDDiskID* b)
{
    if (memcmp(a->gameName, b->gameName, 4) != 0 || memcmp(a->company, b->company, 2) != 0) {
        return 0;
    }
    if (a->diskNumber != 0xFF && b->diskNumber != 0xFF && a->diskNumber != b->diskNumber) {
        return 0;
    }
    if (a->gameVersion != 0xFF && b->gameVersion != 0xFF && a->gameVersion != b->gameVersion) {
        return 0;
    }
    return 1;
}

DVDDiskID* DVDGenerateDiskID(DVDDiskID* id, const char* game, const char* company, unsigned char diskNo,
                             unsigned char version)
{
    memset(id, 0, sizeof(*id));
    if (game) {
        memcpy(id->gameName, game, 4);
    }
    if (company) {
        memcpy(id->company, company, 2);
    }
    id->diskNumber = diskNo;
    id->gameVersion = version;
    return id;
}

// The disc swap of the two-disc game: the folder of the requested disc
// becomes the inserted one.
int DVDChangeDiskAsync(DVDCommandBlock* block, DVDDiskID* id, DVDCBCallback callback)
{
    int no = id->diskNumber == 0xFF ? 0 : id->diskNumber;
    block->command = kCommandChangeDisk;
    block->id = id;
    bool ok = no < 2 && insertDisc(no);
    if (!ok) {
        re4_log("DVD: disc %d requested, but %s/disc%d is missing", no + 1, gDataDir, no);
    }
    block->state = ok ? kStateEnd : -1;
    if (callback) {
        callback(ok ? 0 : -1, block);
    }
    return 1;
}

int DVDOpenDir(const char* path, DVDDir* dir)
{
    Disc* d = current();
    s32 entry = d ? lookup(*d, path) : -1;
    if (entry < 0 || !isDir(*d, (u32) entry)) {
        return 0;
    }
    dir->entryNum = (u32) entry;
    dir->location = (u32) entry + 1;
    dir->next = word(*d, (u32) entry, 2);
    return 1;
}

int DVDReadDir(DVDDir* dir, DVDDirEntry* out)
{
    Disc* d = current();
    if (!d || dir->location <= dir->entryNum || dir->location >= dir->next) {
        return 0;
    }
    u32 i = dir->location;
    out->entryNum = i;
    out->isDir = isDir(*d, i);
    out->name = (char*) entryName(*d, i);
    dir->location = out->isDir ? word(*d, i, 2) : i + 1;
    return 1;
}

int DVDCloseDir(DVDDir* dir)
{
    (void) dir;
    return 1;
}

}  // extern "C"

// ---- the skins in the cutscenes (patch 0915) ------------------------------------------------------------------
//
// Wish of DevJunior, 12.11.2026: "the skins of Ada and Ashley do not show in the cutscenes". An event brings its own
// copies of the characters' models (the bin table of its evd: "em/pl01/pl010a.bin" ...); only Leon's are taken from
// his archive (event.cpp ExeBeginEvt). Patch 0915 asks for each bin of an evd whether a mod replaces the character
// archive that bin is a copy of: every character archive a mod pack replaces (em/pl??.drs / .das) is looked at on the
// disc once (read, converted as the game's read converts it, its entries' sizes and fingerprints kept, the copy
// given back); a bin whose bytes are those of one of its entries is drawn from the skin's archive (its body read
// once into the mods' place, runtime/mod_place.cpp, and converted) at the same entry. A bin no skin has (the
// event's own models, an expression head) stays the event's.
namespace {

struct SkinEntry {
    u32 len;                  // 0: empty
    unsigned long long head;  // fingerprint of the first 64 bytes (as converted)
    unsigned long long full;  // of all of them
};

struct SkinFile {
    char name[32];             // "em/pl01.drs"
    bool unusable;             // a packed body, no part table, no room ...
    std::vector<SkinEntry> entries;
    std::vector<u32> skinStart;  // the skin's entries (0: empty)
    std::vector<u32> skinLen;    // their lengths
    u32 skinSize;                // the body's bytes there
    unsigned char* skin;       // the mod's body in the mods' place, 0 until a bin matched
    bool skinTried;
};

struct OwnWeights {
    const void* model;
    std::vector<unsigned char> w;
};
std::vector<OwnWeights> gOwnWeights;  // the cutscenes' copies of the skins' models as read (fitFigure)

std::vector<SkinFile> gSkins;

int gSkinsScanned = -2;        // gCurrent the list was made for
int gSkinsGeneration = -1;     // gModsGeneration it was made for

unsigned long long fnv(const unsigned char* p, u32 n)
{
    unsigned long long h = 1469598103934665603ull;
    for (u32 i = 0; i < n; i++) {
        h = (h ^ p[i]) * 1099511628211ull;
    }
    return h;
}

// The DAT body of an archive file read whole: part 0 of its part table (not packed); 0 when none.
const unsigned char* archiveBody(const unsigned char* file, u32 size, u32* bodyLen)
{
    if (size < 0x440 || be32(file + 0x20) != 0) {
        return 0;
    }
    const u32 len = be32(file + 0x24), off = be32(file + 0x2C);
    if (off > size || len > size - off || len < 16) {
        return 0;
    }
    char text[0x40];
    memcpy(text, file + off, sizeof(text) - 1);
    text[sizeof(text) - 1] = 0;
    if (isxdigit((unsigned char) text[0]) && strchr(text, '\t') && strchr(text, '\n')) {
        return 0;  // a yz2 body
    }
    *bodyLen = len;
    return file + off;
}

// The entries of a DAT body as the disc has it (big-endian): [start, length) each (an empty one: 0, 0); the REL
// behind them is no entry.
void bodyEntries(const unsigned char* body, u32 len, std::vector<std::pair<u32, u32>>& out)
{
    out.clear();
    const u32 n = be32(body);
    if (n == 0 || n > 4096 || 16 + n * 8 > len) {
        return;
    }
    u32 rel = be32(body + 4);
    if (rel < 16 + n * 8 || rel >= len || rel % 32) {
        rel = len;
    }
    for (u32 i = 0; i < n; i++) {
        const u32 start = be32(body + 16 + i * 4);
        const u32 stop = i + 1 < n ? be32(body + 16 + (i + 1) * 4) : rel;
        out.push_back(start && start < stop && stop <= len ? std::make_pair(start, stop - start)
                                                           : std::make_pair(0u, 0u));
    }
}

// A body copied to the mods' place and converted as the game's read of `name` converts it; 0 when no room.
unsigned char* placeConverted(const char* name, const unsigned char* body, u32 len, const char* what)
{
    unsigned char* place = (unsigned char*) re4_mod_place_alloc(len, what);
    if (!place) {
        return 0;
    }
    memcpy(place, body, len);
    struct {
        u32 type, size, dest, ofs, sndType, sndArg, sndNo, x1C;
    } h = {0 /* TRANS_MRAM */, len, (u32) (unsigned long) place, 0, 0, 0, 0, 0};
    re4_formats_part_loaded(name, 0, 0, &h, (unsigned) (unsigned long) place);
    return place;
}

void scanSkins(Disc& d)
{
    for (SkinFile& f : gSkins) {
        if (f.skin) {
            re4_mod_em_release(f.skin);  // the mods changed: the place's blocks back
            gOwnWeights.clear();
        }
    }
    gSkins.clear();
    gSkinsScanned = gCurrent;
    gSkinsGeneration = gModsGeneration;
    if (!d.mod) {
        return;
    }
    for (u32 i = 1; i < d.count; i++) {
        if (!d.mod[i] || isDir(d, i)) {
            continue;
        }
        char path[1400];
        entryPath(d, i, path, sizeof(path));  // the disc's own file
        // the disc's own name behind "<root>/files/" (Mods, 22.11.2026, DevJunior: Ashley's and Ada's skins not in the
        // cutscenes): the first "/files/" of the path was taken before, and on the phone the app's folder itself is
        // ".../com.ast.cubeevil4.mods/files/game/disc1": no archive was ever looked at there (only on the PC)
        const size_t rootLen = strlen(d.root);
        const char* rel = strncmp(path, d.root, rootLen) == 0 && strncmp(path + rootLen, "/files/", 7) == 0
                              ? path + rootLen
                              : 0;
        if (!rel || strncmp(rel + 7, "em/pl", 5) != 0 || strchr(rel + 7 + 3, '/') || strlen(rel + 7) >= 32) {
            continue;
        }
        SkinFile f;
        snprintf(f.name, sizeof(f.name), "%s", rel + 7);
        f.unusable = true;
        f.skin = 0;
        f.skinTried = false;
        f.skinSize = 0;
        u32 size = 0;
        unsigned char* file = readWhole(path, &size);
        u32 len = 0;
        const unsigned char* body = file ? archiveBody(file, size, &len) : 0;
        std::vector<std::pair<u32, u32>> ent;
        if (body) {
            bodyEntries(body, len, ent);
        }
        unsigned char* conv = ent.empty() ? 0 : placeConverted(f.name, body, len, "the disc's archive, looked at");
        if (conv) {
            for (auto& e : ent) {
                SkinEntry s = {e.second, 0, 0};
                if (e.second) {
                    s.head = fnv(conv + e.first, e.second < 64 ? e.second : 64);
                    s.full = fnv(conv + e.first, e.second);
                }
                f.entries.push_back(s);
            }
            f.unusable = false;
            re4_mod_em_release(conv);
        } else {
            re4_log("mods: %s: the disc's file could not be looked at, its skin stays out of the cutscenes", f.name);
        }
        free(file);
        gSkins.push_back(f);
    }
    if (!gSkins.empty()) {
        re4_log("mods: %u character archives with a skin: their models in the cutscenes too",
                (unsigned) gSkins.size());
    }
}

// The skin's entry `index` of f (its body read into the mods' place and converted on first use); 0 when none.
void* skinEntry(Disc& d, SkinFile& f, u32 index)
{
    if (!f.skin && !f.skinTried) {
        f.skinTried = true;
        s32 entry = lookup(d, f.name);
        u32 size = 0;
        unsigned char* file = entry > 0 && d.mod[entry] ? readWhole(d.mod[entry], &size) : 0;
        u32 len = 0;
        const unsigned char* body = file ? archiveBody(file, size, &len) : 0;
        std::vector<std::pair<u32, u32>> ent;
        if (body) {
            bodyEntries(body, len, ent);
        }
        if (!ent.empty()) {
            char what[64];
            snprintf(what, sizeof(what), "the skin %s for the cutscenes", f.name);
            f.skin = placeConverted(f.name, body, len, what);
            f.skinSize = f.skin ? len : 0;
            for (auto& e : ent) {
                f.skinStart.push_back(e.first);
                f.skinLen.push_back(e.second);
            }
        }
        free(file);
    }
    return f.skin && index < f.skinStart.size() && f.skinStart[index] ? f.skin + f.skinStart[index] : 0;
}

u32 native32(const unsigned char* p)
{
    u32 v;
    memcpy(&v, p, 4);
    return v;
}

}  // namespace

extern "C" {

// Patch 0915 (event.cpp EventMgr::SetEvd, the game thread): the bin `index` of the evd at `header` (as converted) is
// `data`; what the event draws for it: the skin's same model or palette when the bin is a copy of an entry of a
// character archive a mod replaces, else `data`.
void* re4_mod_event_bin(const void* header, int index, const char* name, void* data)
{
    Disc* d = current();
    if (!d || !d->mods || !name || !data || strncmp(name, "em/pl", 5) != 0) {
        return data;
    }
    if (gSkinsScanned != gCurrent || gSkinsGeneration != gModsGeneration) {
        scanSkins(*d);
    }
    if (gSkins.empty()) {
        return data;
    }
    // the bin's room: up to the next bin's data in the table (the last one: the fingerprints alone decide)
    const unsigned char* hdr = (const unsigned char*) header;
    const u32 nBin = native32(hdr + 0x48), binOfs = native32(hdr + 0x4C);
    const u32 own = native32(hdr + binOfs + (u32) index * 0x40 + 0x30);
    u32 room = 0;
    for (u32 i = 0; i < nBin && i < 4096; i++) {
        const u32 o = native32(hdr + binOfs + i * 0x40 + 0x30);
        if (o > own && (!room || o - own < room)) {
            room = o - own;
        }
    }
    const unsigned char* p = (const unsigned char*) data;
    // (Mods, 21.11.2026, DevJunior: Ada's skin not in the mayor's house's cutscene) the lines per cutscene, not per
    // session: the first cutscenes of the village used them all up before the later ones were looked at
    static int told;
    static const void* toldFor;
    if (header != toldFor || index == 0) {
        toldFor = header;
        told = 0;
    }
    for (SkinFile& f : gSkins) {
        if (f.unusable) {
            continue;
        }
        for (u32 i = 0; i < f.entries.size(); i++) {
            const SkinEntry& e = f.entries[i];
            if (!e.len || (room && (e.len > room || room - e.len >= 64))) {
                continue;
            }
            if (fnv(p, e.len < 64 ? e.len : 64) != e.head || fnv(p, e.len) != e.full) {
                continue;
            }
            void* skin = skinEntry(*d, f, i);
            if (told++ < 64) {
                re4_log("mods: event bin %s = %s entry %u: %s", name, f.name, (unsigned) i,
                        skin ? "the skin's" : "the event's (the skin has none)");
            }
            return skin ? skin : data;
        }
    }
    if (told++ < 64) {
        re4_log("mods: event bin %s (%u bytes) is no entry of a skinned character archive: the event's own", name,
                (unsigned) room);
    }
    return data;
}

// Patch 0954 (event.cpp ExePacket_SetOm and ExePacket_SetPartsSub; Mods, 25.11.2026, DevJunior: Leon Remake Lite
// in the cutscenes "cuando está infectado y se desmaya", "cuando se quiere quitar la soga del pez": white forearms, a
// black face with only the eyes). A model of a skin (the cutscene's copy of it, patch 0915, or the player's loaded
// archive) drawn with a texture set that is not the skin's: the event's copy of the disc's set, laid out for the
// disc's model. The set the game draws that model with in the field (studio_model.cpp Characters: the archive part
// and its TPL) is returned instead; anything else keeps `tpl`. `plArc` is pG->pPlayer.
namespace {
struct TplPair {
    unsigned char bin, tpl;  // archive parts (entry + 4)
};
const TplPair* tplPairs(const char* stem, int* n)
{
    static const TplPair leon[] = {{4, 5}, {0xA, 5}, {0x10, 5}, {8, 7}, {6, 7}, {9, 7}, {0x12, 0x11}, {0x15, 0x11}};
    static const TplPair ashley[] = {{4, 5}, {7, 9}, {6, 0xB}, {8, 5}, {0xA, 5}, {0x11, 5}, {0x14, 5}};
    static const TplPair partner[] = {{4, 5}, {7, 0xB}, {6, 8}, {9, 5}, {0xA, 5}, {0xC, 5}, {0xF, 5}};
    static const TplPair ada[] = {{4, 5}, {6, 7}, {8, 7}, {9, 0xA}, {0x11, 5}, {0x12, 5}};
    *n = 0;
    if (!stem) {
        return 0;
    }
    if (!strncmp(stem, "pl00", 4) || !strncmp(stem, "pl08", 4) || !strncmp(stem, "pl09", 4) || !strncmp(stem, "pl10", 4)) {
        *n = (int) (sizeof(leon) / sizeof(leon[0]));
        return leon;
    }
    if (!strncmp(stem, "pl01", 4) || !strncmp(stem, "pl05", 4)) {
        *n = (int) (sizeof(ashley) / sizeof(ashley[0]));
        return ashley;
    }
    if (!strncmp(stem, "pl11", 4)) {
        *n = (int) (sizeof(partner) / sizeof(partner[0]));
        return partner;
    }
    if (!strncmp(stem, "pl0b", 4) || !strncmp(stem, "pl0c", 4)) {
        *n = (int) (sizeof(ada) / sizeof(ada[0]));
        return ada;
    }
    return 0;
}
}  // namespace

void* re4_mod_event_tpl(const void* bin, void* tpl, const void* plArc)
{
    if (!bin || !tpl) {
        return tpl;
    }
    static int told;
    int n = 0;
    // a cutscene's copy of a skinned archive's part: the skin's copy (re4_mod_event_bin)
    for (SkinFile& f : gSkins) {
        if (!f.skin || (const unsigned char*) bin < f.skin || (const unsigned char*) bin >= f.skin + f.skinSize) {
            continue;
        }
        if ((const unsigned char*) tpl >= f.skin && (const unsigned char*) tpl < f.skin + f.skinSize) {
            return tpl;  // the skin's own set already
        }
        const char* slash = strrchr(f.name, '/');
        const TplPair* pairs = tplPairs(slash ? slash + 1 : f.name, &n);
        for (int k = 0; k < n; k++) {
            const u32 b = pairs[k].bin - 4u, t = pairs[k].tpl - 4u;
            if (b < f.skinStart.size() && f.skinStart[b] && f.skin + f.skinStart[b] == bin && t < f.skinStart.size() &&
                f.skinStart[t]) {
                if (told++ < 64) {
                    re4_log("mods: event model %s part %u drawn with the skin's textures (part %u), not the event's",
                            f.name, (unsigned) pairs[k].bin, (unsigned) pairs[k].tpl);
                }
                return f.skin + f.skinStart[t];
            }
        }
        return tpl;
    }
    // the player's loaded archive (a mod's file)
    if (!gPlayerModded || !plArc) {
        return tpl;
    }
    const u32* ofs = (const u32*) plArc;
    const uintptr_t base = (uintptr_t) plArc;
    const TplPair* pairs = tplPairs(gPlayerStem, &n);
    for (int k = 0; k < n; k++) {
        if (ofs[pairs[k].bin] && (const void*) (base + ofs[pairs[k].bin]) == bin) {
            void* own = (void*) (base + ofs[pairs[k].tpl]);
            if (ofs[pairs[k].tpl] && own != tpl) {
                if (told++ < 64) {
                    re4_log("mods: event model, the player's part %u drawn with his archive's textures (part %u), not "
                            "the event's", (unsigned) pairs[k].bin, (unsigned) pairs[k].tpl);
                }
                return own;
            }
            return tpl;
        }
    }
    return tpl;
}

// (DevJunior, 01.01.2027, the mayor's house: "Ada Wong ... sale con los pelos deformados, con la falda de su traje normal") The
// skin's models are hung on the cutscene's skeleton, joint by joint of the same number. Ada's there has 225: the joints of the
// field's hair (64..77) are others, the event's own hair and dress, and every strand that hangs on one was drawn out to it. A
// joint that is not the same one there (another parent or place, its parents too) gives its share to the nearest of its parents that is. Only the
// cutscenes' copy of the skin is changed (skinEntry), from its own weights anew for every cutscene.
namespace {

const unsigned char* jointTable(const unsigned char* model)
{
    const u32 at = native32(model);
    return at < 0x10000u ? model + at : (const unsigned char*) (uintptr_t) at;  // (a file's offset until the game's read of it)
}

// a joint's parent: the record's first word, in host order once converted (formats_model.cpp; patch 0016), is partsNo << 24 |
// parentNo << 16. (Read as the disc's second byte every parent was 0: the strands went to the hips; DevJunior's report 01.01.2027 20:56)
int parentOf(const unsigned char* table, int i) { return (int) (native32(table + i * 16) >> 16 & 0xFFu); }

// to[i]: the joint that stands for joint i of `skin` on the skeleton of `event`; how many are another
int fitJoints(const unsigned char* skin, const unsigned char* event, unsigned char* to)
{
    const int n = skin[0x19], m = event[0x19];
    const unsigned char* a = jointTable(skin);
    const unsigned char* b = jointTable(event);
    int moved = 0;
    for (int i = 0; i < n; i++) {
        to[i] = (unsigned char) i;
        const int up = parentOf(a, i);
        if (up >= i) {
            continue;  // a root (or a table out of order: left alone)
        }
        bool same = to[up] == up && i < m && parentOf(b, i) == up;
        for (int k = 0; k < 3 && same; k++) {
            float x, y;
            memcpy(&x, a + i * 16 + 4 + k * 4, 4);
            memcpy(&y, b + i * 16 + 4 + k * 4, 4);
            same = x - y < 25.0f && y - x < 25.0f;
        }
        // the body itself (hips to feet, hands, head: 0..25) stays as it is: another build is no other joint
        if (!same && i > 25) {
            to[i] = to[up];
            moved++;
        }
    }
    return moved;
}

// the weights of a model (converted, in the cutscenes' copy) after `to`, from `first` (its own)
void fitWeights(unsigned char* model, const std::vector<unsigned char>& first, const unsigned char* to, int n)
{
    const u32 at = native32(model + 0x14);
    unsigned char* w = at < 0x4000000u ? model + at : (unsigned char*) (uintptr_t) at;
    unsigned short ext;
    memcpy(&ext, model + 0x2A, 2);
    memcpy(w, first.data(), first.size());
    const bool wide = ext > 0xFF;
    const size_t step = wide ? 12 : 8;
    for (size_t o = 0; o + step <= first.size(); o += step) {
        for (int k = 0; k < 3; k++) {
            if (wide) {
                unsigned short id;
                memcpy(&id, w + o + k * 2, 2);
                id = id < n ? to[id] : id;
                memcpy(w + o + k * 2, &id, 2);
            } else {
                w[o + k] = w[o + k] < n ? to[w[o + k]] : w[o + k];
            }
        }
    }
}

std::vector<unsigned char> ownWeights(const unsigned char* model)
{
    unsigned short ext;
    memcpy(&ext, model + 0x2A, 2);
    const u32 at = native32(model + 0x14);
    const unsigned char* w = at < 0x4000000u ? model + at : (const unsigned char*) (uintptr_t) at;
    const size_t size = !at ? 0 : ext > 0xFF ? ext * 12u : model[0x18] * 8u;
    return size ? std::vector<unsigned char>(w, w + size) : std::vector<unsigned char>();
}


void fitFigure(const char* name, const void* const* models, int count, const void* body)
{
    unsigned char to[256];
    const unsigned char* skin = (const unsigned char*) models[0];
    const int moved = fitJoints(skin, (const unsigned char*) body, to);
    for (int i = 0; i < count; i++) {
        unsigned char* m = (unsigned char*) models[i];
        OwnWeights* own = 0;
        for (OwnWeights& o : gOwnWeights) {
            own = o.model == m ? &o : own;
        }
        if (!own) {
            gOwnWeights.push_back({m, ownWeights(m)});
            own = &gOwnWeights.back();
        }
        if (!own->w.empty()) {
            fitWeights(m, own->w, to, skin[0x19]);
        }
    }
    char text[200];
    int len = 0;
    for (int i = 0; i < skin[0x19] && len < 180; i++) {
        if (to[i] != i) {
            len += snprintf(text + len, sizeof(text) - (size_t) len, " %d>%d", i, to[i]);
        }
    }
    text[len] = 0;
    re4_log("Event: %s: %d joints of the skin are others in this cutscene:%s", name, moved, text);
}

}  // namespace

// For the runtime test: joints 26.. of a skin's model on another skeleton
int re4_event_fit_probe(unsigned char* model, const unsigned char* event)
{
    const void* m[1] = {model};
    gOwnWeights.clear();
    fitFigure("test", m, 1, event);
    fitFigure("test", m, 1, event);  // (again: from its own weights, the same)
    gOwnWeights.clear();
    unsigned char to[256];
    return fitJoints(model, event, to);
}

// Patch 0946 (event.cpp ExePacket_SetPartsSub, after 0906): Ashley (pl0100) and Ada (pl0200) in a cutscene with a skin
// (Mods, 22./23.11.2026, DevJunior: "Ashley no aparece con las skins nuevas ... tampoco Ada Wong en la cinemática").
// The events draw them with models of their own (event/model/ev0100: ev0101..ev0105 on pl0100, ev0200 on pl0200).
//  * The oya's body came from the skin (patch 0915, the event's bins copies of the skinned archive): the event's head
//    (ev0X01) and eyes (ev0X02) give way to the skin's head or face, the rest is the skin's already. Returns 1 (head) or
//    2 (face), one model in bins[0] / tpls[0].
//  * The oya's body is the event's own (DevJunior's report 23.11.2026, r117s00: only event/model/ev0100 parts): every
//    part of the character gives way to the skin's whole figure, as the game puts it together in the field (pl11.cpp
//    cSubAshley: body, face, head, outfits, hands; entries = PL_ARC - 4). Returns 0x100 | the count: the patch hides
//    the event's part and, once per model, the oya's own body and hangs the skin's parts on. Only when the skin's body
//    has no more parts (joints) than the oya: the same skeleton then (the events' Ashley is the field's rig).
//  0: the event's own (no skin, a skin with the disc's models, another skeleton).
int re4_mod_event_skin_part(const char* name, const char* oya, const void* body, int oyaParts, void** bins, void** tpls,
                            int max)
{
    Disc* d = current();
    if (!d || !d->mods || !name || !oya || !bins || !tpls || max < 8 || strlen(name) != 6) {
        return 0;
    }
    const bool ashley = strcmp(oya, "pl0100") == 0 && strncmp(name, "ev01", 4) == 0;
    // (01.01.2027: also the parts with the character's own name, pl020e and pl020g in r105s10: her dress's skirt and what hangs on
    // it were drawn over the skin's suit)
    const bool ada = strcmp(oya, "pl0200") == 0 && (strncmp(name, "ev02", 4) == 0 || strncmp(name, "pl020", 5) == 0);
    if (!ashley && !ada) {
        return 0;
    }
    const int part = name[0] != 'e' ? 0 : strcmp(name + 4, "01") == 0 ? 1 : strcmp(name + 4, "02") == 0 ? 2 : 0;
    if (gSkinsScanned != gCurrent || gSkinsGeneration != gModsGeneration) {
        scanSkins(*d);
    }
    struct Piece {
        unsigned char model, tpl;
    };
    // body first, then head and face (as the field's), outfits, hands
    static const Piece kPl01[] = {{0, 1}, {3, 5}, {2, 7}, {4, 1}, {6, 1}, {13, 1}, {16, 1}};
    static const Piece kPl11[] = {{0, 1}, {3, 7}, {2, 4}, {5, 1}, {6, 1}, {8, 1}, {11, 1}};
    static const Piece kPl0b[] = {{0, 1}, {2, 3}, {4, 3}, {5, 6}, {13, 1}, {14, 1}};
    static const char* const kAshley[] = {"em/pl11.", "em/pl01."};  // the partner's archive since r117 first
    static const char* const kAda[] = {"em/pl0b.", "em/pl0c."};
    const char* const* names = ashley ? kAshley : kAda;
    for (int k = 0; k < 2; k++) {
        for (SkinFile& f : gSkins) {
            if (f.unusable || strncmp(f.name, names[k], 8) != 0) {
                continue;
            }
            const bool pl11 = strncmp(f.name, "em/pl11.", 8) == 0;
            const Piece* set = ada ? kPl0b : pl11 ? kPl11 : kPl01;
            const int count = ada ? 6 : 7;
            const unsigned char* b = (const unsigned char*) body;
            if (f.skin && b && b >= f.skin && b < f.skin + f.skinSize) {
                // (11.12.2026, DevJunior: "Ashley no aparece en las cinemáticas", the Ashley of the Studio's FBX
                // converter; Ada in a cutscene with a pink cloth over the Remake suit) a skin with a head of its own
                // and no face shapes on it: the field's whole figure of the skin (head and face first, then outfits,
                // hands, the body last) for every event part of the character, as for an event's own body. The
                // converters put a big figure into the body AND the outfits (the FBX Ashley: 0, 4, 6; head and face
                // shrunk to a point): the body alone was a third of her, and the event's own clothes of the
                // character were drawn over the skin. The skin's body is the oya's: the same skeleton
                {
                    const Piece hp = ada ? set[1] : set[2];
                    void* hm = skinEntry(*d, f, hp.model);
                    bool discHead = false;
                    if (hm && hp.model < f.entries.size() && hp.model < f.skinLen.size()) {
                        const SkinEntry& disc = f.entries[hp.model];
                        discHead = disc.len == f.skinLen[hp.model] &&
                                   fnv((const unsigned char*) hm, disc.len) == disc.full;
                    }
                    u32 shapes = 0;
                    if (hm && hp.model < f.skinLen.size() && f.skinLen[hp.model] >= 0x30) {
                        memcpy(&shapes, (const unsigned char*) hm + 0x2C, 4);  // cModelData::shapeOfs (converted)
                    }
                    if (hm && !discHead && shapes == 0) {
                        int n = 0;
                        for (int i = 1; i <= count && n < max; i++) {
                            const Piece& pc = set[i % count];  // 1 .. count - 1, then the body (0)
                            void* m = skinEntry(*d, f, pc.model);
                            void* t = skinEntry(*d, f, pc.tpl);
                            if (m && t) {
                                bins[n] = m;
                                tpls[n] = t;
                                n++;
                            }
                        }
                        static const void* toldBody;
                        if (toldBody != body) {
                            toldBody = body;
                            re4_log("Event: %s's whole figure on %s (its body the skin's; %d models) for the event's "
                                    "own parts of the character", f.name, oya, n);
                        }
                        return n ? 0x100 | n : 0;
                    }
                }
                // the body is the skin's: its head and face for the event's
                if (part == 0) {
                    return 0;
                }
                const Piece pc = ada ? (part == 1 ? set[1] : set[2]) : (part == 1 ? set[2] : set[1]);
                void* m = skinEntry(*d, f, pc.model);
                void* t = skinEntry(*d, f, pc.tpl);
                if (!m || !t || pc.model >= f.entries.size() || pc.model >= f.skinLen.size()) {
                    return 0;
                }
                const SkinEntry& disc = f.entries[pc.model];
                if (disc.len == f.skinLen[pc.model] && fnv((const unsigned char*) m, disc.len) == disc.full) {
                    return 0;  // the skin keeps the disc's head: the event's own
                }
                bins[0] = m;
                tpls[0] = t;
                re4_log("Event: part %s on %s: drawn as %s's %s (entries %u, %u)", name, oya, f.name,
                        part == 1 ? "head" : "face", (unsigned) pc.model, (unsigned) pc.tpl);
                return part;
            }
            // the event's own figure: the skin's whole one
            int n = 0;
            for (int i = 0; i < count; i++) {
                void* m = skinEntry(*d, f, set[i].model);
                void* t = skinEntry(*d, f, set[i].tpl);
                if (!m || !t) {
                    if (i == 0) {
                        re4_log("Event: part %s on %s: the event's own (%s has no body to read)", name, oya, f.name);
                        return 0;
                    }
                    continue;
                }
                bins[n] = m;
                tpls[n] = t;
                n++;
            }
            const int skinParts = ((const unsigned char*) bins[0])[0x19];  // cModelData::nParts
            static const void* toldFor;
            if (skinParts > oyaParts || oyaParts <= 0) {
                if (toldFor != body) {
                    toldFor = body;
                    re4_log("Event: %s's figure on %s: the event's own (the skin's body has %d joints, the cutscene's "
                            "%d: another skeleton)", f.name, oya, skinParts, oyaParts);
                }
                return 0;
            }
            static const void* fittedSkin;
            if (toldFor != body || fittedSkin != f.skin) {
                toldFor = body;
                fittedSkin = f.skin;
                re4_log("Event: %s's whole figure on %s (%d models, %d of the cutscene's %d joints) for the event's "
                        "own", f.name, oya, n, skinParts, oyaParts);
                if (ada && b && b[0x19] >= 26) {
                    fitFigure(f.name, bins, n, b);
                }
            }
            return 0x100 | n;
        }
    }
    return 0;
}

}  // extern "C"

// ---- CubeEvil4 Studio (runtime/studio_host.cpp, port/docs/studio-plan.md; Mods, 19.11.2026) -------------------------

namespace {

// The entries of the body at `body` (big-endian, as on the disc): kinds of 4 characters, lengths.
int studioTable(const unsigned char* body, u32 len, Re4StudioEntry* out, int max)
{
    std::vector<std::pair<u32, u32>> ent;
    bodyEntries(body, len, ent);
    const u32 n = (u32) ent.size();
    int count = 0;
    for (u32 i = 0; i < n && count < max; i++, count++) {
        Re4StudioEntry& e = out[count];
        memcpy(e.kind, body + 16 + n * 4 + i * 4, 4);
        e.kind[4] = 0;
        e.start = ent[i].first;
        e.length = ent[i].second;
    }
    return count;
}

}  // namespace

extern "C" {

// The disc's files directly in `dir` (below files/, "em"), as "dir/name", one per line; the count. A file a mod
// replaces is listed once (its own path is the disc's).
int re4_studio_disc_files(const char* dir, char* out, int outSize)
{
    Disc* d = current();
    if (!d || !out || outSize < 2) {
        return 0;
    }
    out[0] = 0;
    const s32 at = lookup(*d, dir);
    if (at < 0 || !isDir(*d, (u32) at)) {
        return 0;
    }
    int count = 0;
    size_t len = 0;
    for (u32 i = (u32) at + 1; i < word(*d, (u32) at, 2);) {
        if (!isDir(*d, i)) {
            const int n = snprintf(out + len, (size_t) outSize - len, "%s/%s\n", dir, entryName(*d, i));
            if (n < 0 || len + (size_t) n >= (size_t) outSize) {
                break;
            }
            len += (size_t) n;
            count++;
        }
        i = isDir(*d, i) ? word(*d, i, 2) : i + 1;
    }
    return count;
}

// The kinds and lengths of the entries of the archive `rel` (a mod's file when a pack replaces it), from its part
// table and body table only; 0 when it is none (or its body is packed with Yz2).
int re4_studio_archive_table(const char* rel, Re4StudioEntry* out, int max)
{
    Disc* d = current();
    const s32 i = d ? lookup(*d, rel) : -1;
    if (i <= 0 || isDir(*d, (u32) i) || !out || max <= 0) {
        return 0;
    }
    char path[2048];
    filePath(*d, (u32) i, path, sizeof(path));
    FILE* f = re4_mod_fopen(path);
    if (!f) {
        return 0;
    }
    unsigned char head[0x440];
    int count = 0;
    if (fread(head, 1, sizeof(head), f) == sizeof(head) && be32(head + 0x20) == 0) {
        const u32 len = be32(head + 0x24), off = be32(head + 0x2C);
        unsigned char first[16];
        if (len >= 16 && fseek(f, (long) off, SEEK_SET) == 0 && fread(first, 1, 16, f) == 16) {
            const u32 n = be32(first);
            char text[17];
            memcpy(text, first, 16);
            text[16] = 0;
            const bool packed = isxdigit((unsigned char) text[0]) && strchr(text, '\t');
            if (!packed && n > 0 && n <= 4096 && 16 + n * 8 <= len) {
                std::vector<unsigned char> table(16 + n * 8);
                if (fseek(f, (long) off, SEEK_SET) == 0 && fread(table.data(), 1, table.size(), f) == table.size()) {
                    // the lengths need the body's length behind the last entry: the table alone, with `len`
                    count = studioTable(table.data(), len, out, max);
                }
            }
        }
    }
    fclose(f);
    return count;
}

// The archive `rel` converted as the game's read converts it (re4_formats_part_loaded, in a block of the mods' place,
// copied out and given back), in malloc'd memory; *len the body's length, its entries in `out`. 0 when it is none.
unsigned char* re4_studio_archive(const char* rel, unsigned* len, Re4StudioEntry* out, int max, int* count)
{
    *len = 0;
    *count = 0;
    Disc* d = current();
    const s32 i = d ? lookup(*d, rel) : -1;
    if (i <= 0 || isDir(*d, (u32) i)) {
        return 0;
    }
    char path[2048];
    filePath(*d, (u32) i, path, sizeof(path));
    u32 size = 0, bodyLen = 0;
    unsigned char* file = readWhole(path, &size);
    const unsigned char* body = file ? archiveBody(file, size, &bodyLen) : 0;
    unsigned char* copy = 0;
    if (body) {
        *count = studioTable(body, bodyLen, out, max);
        unsigned char* conv = *count ? placeConverted(rel, body, bodyLen, "the Studio's look at an archive") : 0;
        if (conv) {
            copy = (unsigned char*) malloc(bodyLen);
            if (copy) {
                memcpy(copy, conv, bodyLen);
                *len = bodyLen;
            }
            re4_mod_em_release(conv);
        }
    }
    free(file);
    if (!copy) {
        *count = 0;
    }
    return copy;
}

}  // extern "C"

// ---- a character's look for a figure of the port's own (24.12.2026, runtime/netplay.cpp) ------------------------------
//
// With two players each sees the other one's own character and skin, when the same file is on both devices: it is named by
// the character ("pl08"), its size and a fingerprint, and looked for in the mods used now, the disc and every pack there
// is, the switched off ones too. Otherwise this device's own file of that character stands in.

namespace {

// (8 bytes a step: some MB each time a player's file is read)
u32 fingerprint(const unsigned char* p, u32 n)
{
    unsigned long long h = 1469598103934665603ull ^ n;
    u32 i = 0;
    for (; i + 8 <= n; i += 8) {
        unsigned long long v;
        memcpy(&v, p + i, 8);
        h = (h ^ v) * 1099511628211ull;
        h ^= h >> 29;
    }
    for (; i < n; i++) {
        h = (h ^ p[i]) * 1099511628211ull;
    }
    return (u32) (h ^ h >> 32);
}

long sizeOf(const char* path)
{
    FILE* f = re4_mod_fopen(path);
    if (!f) {
        return -1;
    }
    const long n = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    fclose(f);
    return n;
}

// the file at `path` when it is the one looked for (size 0: any)
unsigned char* lookFile(const char* path, u32 size, u32 print, u32* got)
{
    if (size && sizeOf(path) != (long) size) {
        return 0;
    }
    unsigned char* file = readWhole(path, got);
    if (file && size && fingerprint(file, *got) != print) {
        free(file);
        file = 0;
    }
    return file;
}

// a pack's folder and the folders right in it (a pack zipped with its own folder, a collection of skins)
unsigned char* lookInPack(const char* pack, const char* name, u32 size, u32 print, u32* got)
{
    char path[1800];
    snprintf(path, sizeof(path), "%s/%s", pack, name);
    unsigned char* file = lookFile(path, size, print, got);
    int n = 0;
    char** in = file ? 0 : listDir(pack, &n);
    for (int k = 0; k < n; k++) {
        if (!file && k < 64) {
            snprintf(path, sizeof(path), "%s/%s/%s", pack, in[k], name);
            file = lookFile(path, size, print, got);
        }
        free(in[k]);
    }
    free(in);
    return file;
}

}  // namespace

extern "C" {

static u32 gLookSize, gLookPrint;  // the file read last (re4_look_last)

// The file the player's archive came from: its character ("pl00"), size and fingerprint; 0: none read yet.
int re4_look_own(char stem[8], unsigned* size, unsigned* print)
{
    static char told[1600];
    static u32 toldSize, toldPrint;
    if (!gPlayerPath[0]) {
        return 0;
    }
    if (strcmp(told, gPlayerPath) != 0) {
        u32 n = 0;
        unsigned char* file = readWhole(gPlayerPath, &n);
        if (!file) {
            return 0;
        }
        toldSize = n;
        toldPrint = fingerprint(file, n);
        snprintf(told, sizeof(told), "%s", gPlayerPath);
        free(file);
    }
    memcpy(stem, gPlayerStem, sizeof(gPlayerStem));
    *size = toldSize;
    *print = toldPrint;
    return 1;
}

// The archive of the character `stem` in a block of the mods' place, converted as the game's own read does (given back with
// re4_mod_em_release); size 0: the file this device uses for him. *exact 1: the very file asked for. 0: none, or no room.
void* re4_look_read(const char* stem, unsigned size, unsigned print, int* exact)
{
    *exact = 0;
    Disc* d = current();
    if (!d || strlen(stem) != 4 || stem[0] != 'p' || stem[1] != 'l' || !isxdigit((unsigned char) stem[2]) ||
        !isxdigit((unsigned char) stem[3])) {
        return 0;
    }
    char name[32], path[1800];
    snprintf(name, sizeof(name), "em/%s.drs", stem);
    const s32 entry = lookup(*d, name);
    const bool there = entry > 0 && !isDir(*d, (u32) entry);
    u32 got = 0;
    unsigned char* file = 0;
    const char* from = "the file used here";
    if (size) {
        if (there) {
            filePath(*d, (u32) entry, path, sizeof(path));
            file = lookFile(path, size, print, &got);
            if (!file && d->mod && d->mod[entry]) {
                entryPath(*d, (u32) entry, path, sizeof(path));
                file = lookFile(path, size, print, &got);
                from = "the disc's";
            }
        }
        for (int w = 0; w < 2 && !file; w++) {
            char mods[1200];
            const char* shop = getenv("RE4_SHOP_DIR");  // (the packs from the app's shop: applyMods)
            snprintf(mods, sizeof(mods), w ? "%s" : "%s/mods", w ? shop ? shop : "" : gDataDir);
            int n = 0;
            char** packs = *mods ? listDir(mods, &n) : 0;
            for (int k = 0; k < n; k++) {
                if (!file) {
                    snprintf(path, sizeof(path), "%s/%s", mods, packs[k]);
                    if ((file = lookInPack(path, name, size, print, &got)) != 0) {
                        from = "a pack's";
                    }
                }
                free(packs[k]);
            }
            free(packs);
        }
        *exact = file != 0;
    }
    if (!file && there) {
        filePath(*d, (u32) entry, path, sizeof(path));
        file = lookFile(path, 0, 0, &got);
        from = size ? "this device's own, the other one's file is not here" : "the file used here";
        *exact = file && !size;
    }
    if (file) {
        gLookSize = got;
        gLookPrint = size && *exact ? print : fingerprint(file, got);
    }
    u32 len = 0;
    const unsigned char* body = file ? archiveBody(file, got, &len) : 0;
    void* place = body && len <= RE4_MOD_PLAYER_MAX ? placeConverted(name, body, len, "a character's look") : 0;
    re4_log("look: %s (%u bytes): %s", name, (unsigned) len, !file ? "no such file" : !body ? "no body to read"
            : !place ? "no room" : from);
    free(file);
    return place;
}

void re4_look_last(unsigned* size, unsigned* print)
{
    *size = gLookSize;
    *print = gLookPrint;
}

// runtime-test netplay: 0 all right
int re4_look_selftest(void)
{
    unsigned char a[37];
    for (int i = 0; i < 37; i++) a[i] = (unsigned char) (i * 7);
    const u32 one = fingerprint(a, 37);
    int bad = one == fingerprint(a, 36) ? 1 : 0;
    for (int i = 0; i < 37; i++) {
        a[i] ^= 1;
        if (fingerprint(a, 37) == one) bad |= 2;
        a[i] ^= 1;
    }
    int exact = 5;
    if (re4_look_read("../x", 1, 1, &exact) || exact) bad |= 4;
    return bad;
}

}  // extern "C"
