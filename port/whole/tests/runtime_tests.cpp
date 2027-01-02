// re4_host --runtime-test: checks of the platform runtime that need no disc
// data. Each test prints one line; the return value counts failures.
//
//   link   OSLink/OSUnlink with a synthetic big-endian REL header and the test
//          module re4test_rel (tests/rel_module.cpp)
//   dvd    the DVD API over a synthetic two-disc folder written to a temp dir
//   yz2    the game's yz2 set-up (yz2code.cpp) plus yz2Decode_Decode on the
//          synthetic fixtures of port/tests/yz2_fixtures.h
//   dvdq   the game's own DVD queue (dvd.cpp) reading a synthetic headered file:
//          big-endian part table (patch 0013), parts into the game heap
//   gx     the SDK's GX library feeds the port's GX FIFO: register encodings,
//          vertex sizes, display lists, PE interrupts (tests/gx_probe.cpp)
//   stream the sound driver's stream code (snd_str*.cpp) plays two synthetic
//          stream files with its refill in the audio frame (an interrupt):
//          DVD reads and ARAM DMAs started there complete after the handler
//   math   PS*/C_* matrix and vector functions (SDK C versions); the C
//          versions of the game's Gekko asm (patches 0020-0022: fabsf, SQRTF,
//          SINF, COSF, LIMIT_ANGLE bit-exact against an exact oracle,
//          quantised loads/stores, the CalcSk1 skinning loops with GQR6);
//          EmRoutineSetW (patch 0023), the big-endian views and the length
//          of __FILE__ (tests/game_probe.cpp, compiled as game code)
//   trace  the per-frame state trace (RE4_TRACE, runtime/state_trace.cpp)
//          through PADRead, and the coverage log of GetDataExt (patch 0025)
//   tasks  the game's own task scheduler (scheduler.cpp: TaskExec, TaskSleep,
//          TaskExit, iTaskExec) on the OS thread emulation, plus VI retraces
#include "../runtime/lock_aim.h"
#include "../runtime/shop_file.h"
#include "re4_cpu_info.h"
#include "re4_gx_frame.h"
#include "re4_runtime.h"

#include <ctype.h>
#include "re4_ppc.h"
#include "re4/port/sha256.h"
#include "yz2_fixtures.h"

#include <arpa/inet.h>
#include <dlfcn.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <link.h>
#include <unistd.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <string>
#include <vector>
#include "../runtime/combat_cfg.h"
#include "../runtime/ganado_cfg.h"
#include "../runtime/fists_cfg.h"
#include "../runtime/follow_cam_cfg.h"
#include "../runtime/net_link.h"

// u32 of the game (port/whole/include/types.h): unsigned long on ILP32 (as the
// GameCube headers write it), 32 bits on LP64; part of the C++ names of the
// game functions declared here
#if __SIZEOF_LONG__ == 4
typedef unsigned long game_u32;
#else
typedef unsigned int game_u32;
#endif

namespace {

int gFailures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            re4_log("  check failed: %s (%s:%d)", #cond, __FILE__, __LINE__); \
            ok = false;                                                   \
        }                                                                 \
    } while (0)

void report(const char* name, bool ok)
{
    re4_log("runtime-test %s: %s", name, ok ? "ok" : "FAILED");
    if (!ok) {
        gFailures++;
    }
}

void putBe32(unsigned char* p, unsigned v)
{
    p[0] = (unsigned char) (v >> 24);
    p[1] = (unsigned char) (v >> 16);
    p[2] = (unsigned char) (v >> 8);
    p[3] = (unsigned char) v;
}

}  // namespace

// --- OSLink -------------------------------------------------------------------

struct TestModuleHeader {  // OSModuleHeader (OSModule.h), host view after OSLink
    unsigned id, next, prev, numSections, sectionInfoOffset, nameOffset, nameSize, version;
    unsigned bssSize, relOffset, impOffset, impSize;
    unsigned char prologSection, epilogSection, unresolvedSection, bssSection;
    unsigned prolog, epilog, unresolved, align, bssAlign, fixSize;
};

extern "C" int re4_event_fit_probe(unsigned char* model, const unsigned char* event);  // runtime/dvd.cpp
extern "C" int OSLink(void* info, void* bss);
extern "C" int OSUnlink(void* info);

static void writeDiscRel(unsigned char* p, unsigned id)
{
    memset(p, 0, sizeof(TestModuleHeader));
    putBe32(p + 0x00, id);
    putBe32(p + 0x0C, 4);       // numSections
    putBe32(p + 0x10, 0x4C);    // sectionInfoOffset
    putBe32(p + 0x1C, 3);       // version
    putBe32(p + 0x20, 0x40);    // bssSize
    p[0x30] = 1;                // prologSection
    p[0x31] = 1;                // epilogSection
    putBe32(p + 0x34, 0x10);    // prolog: offset in its section, as on disc
    putBe32(p + 0x38, 0x20);    // epilog
    putBe32(p + 0x3C, 0x30);    // unresolved
    putBe32(p + 0x40, 0x20);    // align
}

static void testLink()
{
    bool ok = true;
    const unsigned kId = 0xF001;
    re4_module_register(kId, "re4test_rel");
    CHECK(re4_mem1_init());
    // Two REL images in MEM1, as the game reads them from disc.
    unsigned char* rel = (unsigned char*) (unsigned long) (RE4_MEM1_BASE + 0x01000000);
    unsigned char* rel2 = rel + 0x1000;
    unsigned char* bss = rel + 0x2000;
    TestModuleHeader* h = (TestModuleHeader*) rel;
    writeDiscRel(rel, kId);
    memset(bss, 0xAA, 0x40);

    CHECK(re4_rel_header_to_host(rel) == 1);
    CHECK(h->id == kId && h->version == 3 && h->bssSize == 0x40 && h->prologSection == 1);
    CHECK(re4_rel_header_to_host(rel) == 0);  // idempotent

    // a section of the REL's image in game memory (1.4.0, the shooting gallery's rounds)
    putBe32(rel + 0x4C + 2 * 8, 0x101);  // section 2: at 0x100 (bit 0: code), 0x40 bytes
    putBe32(rel + 0x4C + 2 * 8 + 4, 0x40);
    unsigned sectionSize = 1;
    CHECK(re4_module_section("re4test_rel", 2, &sectionSize) == 0 && sectionSize == 0);  // not linked yet

    CHECK(OSLink(rel, bss) == 1);
    CHECK(re4_module_section("re4test_rel", 2, &sectionSize) == rel + 0x100 && sectionSize == 0x40);
    CHECK(re4_module_section("re4test_rel", 1, &sectionSize) == 0 && sectionSize == 0);
    CHECK(re4_module_section("re4test_rel", 4, &sectionSize) == 0);
    void* handle = re4_module_load("re4test_rel");
    CHECK(handle != 0);
    if (!handle) {
        report("link", false);
        return;
    }
    int (*state)() = (int (*)()) dlsym(handle, "re4test_rel_state");
    void (*bump)() = (void (*)()) dlsym(handle, "re4test_rel_bump");
    void (*setCounter)(int*) = (void (*)(int*)) dlsym(handle, "re4test_rel_set_dtor_counter");
    CHECK(state && bump && setCounter);
    CHECK(h->prolog == (unsigned) (unsigned long) dlsym(handle, "_prolog"));
    CHECK(h->epilog == (unsigned) (unsigned long) dlsym(handle, "_epilog"));
    CHECK(h->unresolved == (unsigned) (unsigned long) dlsym(handle, "_unresolved"));
    CHECK(bss[0] == 0 && bss[0x3F] == 0);
    CHECK(*(unsigned*) (unsigned long) (RE4_MEM1_BASE + 0x30C8) == (unsigned) (unsigned long) rel);

    int dtors = 0;
    setCounter(&dtors);
    ((void (*)()) (unsigned long) h->prolog)();  // DLL_PROLOG
    bump();
    CHECK(state() == 108);

    // Pause and resume (cRoomData::stopRelData / restartRelData): same header,
    // state kept; the GameCube epilog ran the static destructors.
    ((void (*)()) (unsigned long) h->epilog)();
    CHECK(OSUnlink(rel) == 1);
    CHECK(dtors == 1);
    CHECK(*(unsigned*) (unsigned long) (RE4_MEM1_BASE + 0x30C8) == 0);
    CHECK(OSUnlink(rel) == 0);  // not linked any more
    CHECK(OSLink(rel, bss) == 1);
    CHECK(re4_module_load("re4test_rel") == handle);
    CHECK(state() == 108);
    CHECK(OSUnlink(rel) == 1);
    // A relink is told by the header alone, however many other headers were
    // linked in between (a list of 64 forgot the room REL after a long session).
    for (int k = 0; k < 80; k++) {
        unsigned char* copy = rel + 0x3000 + k * 0x60;
        memcpy(copy, rel, sizeof(TestModuleHeader));
        CHECK(OSLink(copy, 0) == 1);
        CHECK(OSUnlink(copy) == 1);
    }
    CHECK(OSLink(rel, bss) == 1);
    CHECK(re4_module_load("re4test_rel") == handle);
    CHECK(state() == 108);
    CHECK(OSUnlink(rel) == 1);

    // The REL read from disc again: the library starts from its initial data,
    // and the destructors that already ran do not run again on unload.
    writeDiscRel(rel2, kId);
    CHECK(OSLink(rel2, 0) == 1);
    handle = re4_module_load("re4test_rel");
    state = (int (*)()) dlsym(handle, "re4test_rel_state");
    CHECK(state && state() == 7);
    CHECK(dtors == 1);
    CHECK(OSUnlink(rel2) == 1);

    // (1.2.2) A header the game freed without unlinking it (its archive gone, e.g. a cutscene's module) and the memory
    // used again: OSLink and OSUnlink never follow its next / prev (until 1.2.1 the list in game memory: SIGSEGV).
    {
        unsigned char* a = rel + 0x5000;
        unsigned char* b = rel + 0x5100;
        unsigned char* c = rel + 0x5200;
        writeDiscRel(a, kId);
        writeDiscRel(b, kId);
        writeDiscRel(c, kId);
        CHECK(OSLink(a, 0) == 1);
        CHECK(OSLink(b, 0) == 1);
        memset(a, 0x5A, 0x4C);  // freed, an enemy's data over it: next / prev point nowhere
        CHECK(OSLink(c, 0) == 1);
        CHECK(OSUnlink(b) == 1);
        CHECK(OSUnlink(c) == 1);
        CHECK(OSUnlink(b) == 0);
        CHECK(*(unsigned*) (unsigned long) (RE4_MEM1_BASE + 0x30C8) == (unsigned) (unsigned long) a);  // still listed
        writeDiscRel(a, kId);  // a new module read to the same place
        CHECK(OSLink(a, 0) == 1);
        CHECK(OSUnlink(a) == 1);
        CHECK(*(unsigned*) (unsigned long) (RE4_MEM1_BASE + 0x30C8) == 0);
        CHECK(*(unsigned*) (unsigned long) (RE4_MEM1_BASE + 0x30CC) == 0);
    }

    // Not a module of this game / not a REL header.
    writeDiscRel(rel2, 0xBEEF);
    CHECK(OSLink(rel2, 0) == 0);
    memset(rel2, 0x5A, 0x4C);
    CHECK(OSLink(rel2, 0) == 0);
    report("link", ok);
}

// --- DVD ----------------------------------------------------------------------

struct TestCommandBlock {  // DVDCommandBlock (dvd.h): 0x30 bytes, 0x48 on LP64 (four pointers)
    unsigned char bytes[sizeof(void*) == 4 ? 0x30 : 0x48];
} __attribute__((aligned(sizeof(void*))));
struct TestFileInfo {  // DVDFileInfo (dvd.h)
    TestCommandBlock cb;
    unsigned startAddr;
    unsigned length;
    void* callback;
};
static_assert(sizeof(TestFileInfo) == (sizeof(void*) == 4 ? 0x3C : 0x58), "DVDFileInfo (dvd.cpp)");
struct TestDiskID {
    char gameName[4];
    char company[2];
    unsigned char diskNumber, gameVersion, streaming, streamingBufSize, padding[22];
};
struct TestDir {
    unsigned entryNum, location, next;
};
struct TestDirEntry {
    unsigned entryNum;
    int isDir;
    char* name;
};

extern "C" {
int DVDConvertPathToEntrynum(const char* path);
int DVDFastOpen(int entrynum, TestFileInfo* fi);
int DVDOpen(const char* path, TestFileInfo* fi);
int DVDReadAsyncPrio(TestFileInfo* fi, void* addr, int length, int offset,
                     void (*cb)(int, TestFileInfo*), int prio);
void* DVDGetFSTLocation(void);
TestDiskID* DVDGetCurrentDiskID(void);
int DVDOpenDir(const char* path, TestDir* dir);
int DVDReadDir(TestDir* dir, TestDirEntry* entry);
int DVDChangeDiskAsync(TestCommandBlock* block, TestDiskID* id, void (*cb)(int, TestCommandBlock*));
int DVDGetCommandBlockStatus(const void* block);
int DVDCancelAsync(void* block, void (*cb)(int, TestCommandBlock*));
}

namespace {

struct FstEntry {
    bool dir;
    std::string name;
    unsigned a, b;  // file: data, size / dir: parent, end
};

// Big-endian FST as on the disc: entries, then the name table.
std::vector<unsigned char> buildFst(const std::vector<FstEntry>& entries)
{
    std::string names;
    std::vector<unsigned char> out((entries.size() + 1) * 12);
    out[0] = 1;
    putBe32(&out[8], (unsigned) entries.size() + 1);
    for (size_t i = 0; i < entries.size(); i++) {
        unsigned char* e = &out[(i + 1) * 12];
        putBe32(e, (unsigned) names.size());
        e[0] = entries[i].dir ? 1 : 0;
        putBe32(e + 4, entries[i].a);
        putBe32(e + 8, entries[i].b);
        names += entries[i].name;
        names += '\0';
    }
    out.insert(out.end(), names.begin(), names.end());
    return out;
}

bool writeFile(const std::string& path, const void* data, size_t size)
{
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) {
        return false;
    }
    bool ok = fwrite(data, 1, size, f) == size;
    fclose(f);
    return ok;
}

bool makeDirs(const std::string& path)
{
    std::string cmd = "mkdir -p '" + path + "'";
    return system(cmd.c_str()) == 0;
}

int gReadResult = -99;
void onRead(int result, TestFileInfo*)
{
    gReadResult = result;
}
int gChangeResult = -99;
void onChange(int result, TestCommandBlock*)
{
    gChangeResult = result;
}

}  // namespace

static void testDvd()
{
    bool ok = true;
    char tmpl[] = "/tmp/re4-dvd-test-XXXXXX";
    const char* root = mkdtemp(tmpl);
    CHECK(root != 0);
    if (!root) {
        report("dvd", false);
        return;
    }
    std::string base = root;
    // disc 0: /bgm/Bio4Str.hed, /bgm/sub/x.dat, /etc.dat ; disc 1: /disc2.txt
    const char hed[] = "HED0123456789abcdef";  // 19 bytes
    std::vector<FstEntry> fst0 = {
        {true, "bgm", 0, 5},
        {false, "Bio4Str.hed", 0x1000, sizeof(hed) - 1},
        {true, "sub", 1, 5},
        {false, "x.dat", 0x2000, 4},
        {false, "etc.dat", 0x3000, 3},
    };
    std::vector<FstEntry> fst1 = {{false, "disc2.txt", 0x1000, 5}};
    std::vector<unsigned char> f0 = buildFst(fst0), f1 = buildFst(fst1);
    unsigned char boot0[0x40] = "G4BE08", boot1[0x40] = "G4BE08";
    boot1[6] = 1;
    CHECK(makeDirs(base + "/disc0/sys") && makeDirs(base + "/disc0/files/bgm/sub") &&
          makeDirs(base + "/disc1/sys") && makeDirs(base + "/disc1/files"));
    CHECK(writeFile(base + "/disc0/sys/fst.bin", f0.data(), f0.size()));
    CHECK(writeFile(base + "/disc0/sys/boot.bin", boot0, sizeof(boot0)));
    CHECK(writeFile(base + "/disc0/files/bgm/Bio4Str.hed", hed, sizeof(hed) - 1));
    CHECK(writeFile(base + "/disc0/files/bgm/sub/x.dat", "XDAT", 4));
    CHECK(writeFile(base + "/disc0/files/etc.dat", "ETC", 3));
    CHECK(writeFile(base + "/disc1/sys/fst.bin", f1.data(), f1.size()));
    CHECK(writeFile(base + "/disc1/sys/boot.bin", boot1, sizeof(boot1)));
    CHECK(writeFile(base + "/disc1/files/disc2.txt", "disc2", 5));

    char saved[1024];
    snprintf(saved, sizeof(saved), "%s", re4_data_dir());
    re4_set_data_dir(root);

    CHECK(DVDConvertPathToEntrynum("bgm/Bio4Str.hed") == 2);
    CHECK(DVDConvertPathToEntrynum("BGM/BIO4STR.HED") == 2);
    CHECK(DVDConvertPathToEntrynum("/bgm/sub/../../etc.dat") == 5);
    CHECK(DVDConvertPathToEntrynum("bgm/sub/x.dat") == 4);
    CHECK(DVDConvertPathToEntrynum("bgm") == 1);
    CHECK(DVDConvertPathToEntrynum("bgm/missing.dat") == -1);
    CHECK(DVDConvertPathToEntrynum("etc.dat/x") == -1);
    CHECK(re4_dvd_inserted_disc() == 0);
    CHECK(memcmp(DVDGetCurrentDiskID()->gameName, "G4BE", 4) == 0 && DVDGetCurrentDiskID()->diskNumber == 0);
    void* fstAddr = DVDGetFSTLocation();
    CHECK(re4_in_mem1(fstAddr) && memcmp(fstAddr, f0.data(), f0.size()) == 0);

    TestFileInfo fi;
    memset(&fi, 0, sizeof(fi));
    CHECK(DVDFastOpen(2, &fi) == 1 && fi.length == sizeof(hed) - 1 && fi.startAddr == 0x1000);
    CHECK(DVDFastOpen(1, &fi) == 0);  // a directory
    CHECK(DVDOpen("bgm/Bio4Str.hed", &fi) == 1);
    // Reads are 32-byte multiples; the part beyond the file end reads as zero.
    unsigned char buf[64];
    memset(buf, 0xEE, sizeof(buf));
    CHECK(DVDReadAsyncPrio(&fi, buf, 32, 0, onRead, 2) == 1);
    CHECK(gReadResult == 32 && memcmp(buf, hed, sizeof(hed) - 1) == 0 && buf[19] == 0 && buf[31] == 0 &&
          buf[32] == 0xEE);
    CHECK(DVDReadAsyncPrio(&fi, buf, 32, 3, onRead, 2) == 1 && gReadResult == 32 && buf[0] == '0');
    // Started inside an interrupt handler (the sound driver's stream refill in
    // the audio frame), a read completes when the handler has returned: the
    // data is there, the block stays busy and the callback waits.
    gReadResult = -99;
    re4_os_interrupt_begin();
    CHECK(DVDReadAsyncPrio(&fi, buf, 32, 0, onRead, 2) == 1 && gReadResult == -99 &&
          DVDGetCommandBlockStatus(&fi) == 1 && memcmp(buf, hed, 8) == 0);
    re4_os_interrupt_end();
    CHECK(gReadResult == 32 && DVDGetCommandBlockStatus(&fi) == 0);
    // cancelled before the handler returned: the callback gets -3
    gReadResult = -99;
    re4_os_interrupt_begin();
    CHECK(DVDReadAsyncPrio(&fi, buf, 32, 0, onRead, 2) == 1);
    CHECK(DVDCancelAsync(&fi, 0) == 1 && gReadResult == -99);
    re4_os_interrupt_end();
    CHECK(gReadResult == -3 && DVDGetCommandBlockStatus(&fi) == 10);

    TestDir dir;
    TestDirEntry ent;
    CHECK(DVDOpenDir("bgm", &dir) == 1);
    CHECK(DVDReadDir(&dir, &ent) == 1 && ent.entryNum == 2 && !ent.isDir && strcmp(ent.name, "Bio4Str.hed") == 0);
    CHECK(DVDReadDir(&dir, &ent) == 1 && ent.entryNum == 3 && ent.isDir && strcmp(ent.name, "sub") == 0);
    CHECK(DVDReadDir(&dir, &ent) == 0);

    // Disc change to disc 2 (the game's cDvd::DiscChange).
    TestDiskID id;
    memset(&id, 0, sizeof(id));
    memcpy(id.gameName, "G4BE", 4);
    memcpy(id.company, "08", 2);
    id.diskNumber = 1;
    TestCommandBlock block;
    CHECK(DVDChangeDiskAsync(&block, &id, onChange) == 1 && gChangeResult == 0);
    CHECK(re4_dvd_inserted_disc() == 1 && DVDGetCurrentDiskID()->diskNumber == 1);
    CHECK(DVDConvertPathToEntrynum("disc2.txt") == 1 && DVDConvertPathToEntrynum("etc.dat") == -1);
    CHECK(DVDOpen("disc2.txt", &fi) == 1);
    CHECK(DVDReadAsyncPrio(&fi, buf, 32, 0, onRead, 2) == 1 && gReadResult == 32 && memcmp(buf, "disc2", 5) == 0);

    re4_set_data_dir(saved);
    std::string cmd = "rm -rf '" + base + "'";
    CHECK(system(cmd.c_str()) == 0);
    report("dvd", ok);
}

// Mods (runtime/dvd.cpp applyMods): <data>/mods/<pack>/ mirrors files/ (or holds files/), any case;
// a replacement of another size is read whole, a later pack wins, files not on the disc stay out.
static void testDvdMods()
{
    bool ok = true;
    char tmpl[] = "/tmp/re4-mods-test-XXXXXX";
    const char* root = mkdtemp(tmpl);
    CHECK(root != 0);
    if (!root) {
        report("dvd mods", false);
        return;
    }
    std::string base = root;
    std::vector<FstEntry> fst0 = {
        {true, "em", 0, 5},
        {false, "pl08.das", 0x1000, 4},
        {false, "pl09.das", 0x2000, 4},
        {false, "pl10.drs", 0x4000, 0x440},
        {false, "etc.dat", 0x3000, 3},
        {false, "wep11.drs", 0x5000, 0x40},
        {false, "wep12.drs", 0x6000, 0x40},
        {false, "wep13.drs", 0x7000, 0x40},
    };
    std::vector<unsigned char> f0 = buildFst(fst0);
    unsigned char boot0[0x40] = "G4BE08";
    CHECK(makeDirs(base + "/disc1/sys") && makeDirs(base + "/disc1/files/em") && makeDirs(base + "/mods/a/EM") &&
          makeDirs(base + "/mods/b/files/em") && makeDirs(base + "/mods/.hidden"));
    CHECK(writeFile(base + "/disc1/sys/fst.bin", f0.data(), f0.size()));
    CHECK(writeFile(base + "/disc1/sys/boot.bin", boot0, sizeof(boot0)));
    CHECK(writeFile(base + "/disc1/files/em/pl08.das", "PL08", 4));
    CHECK(writeFile(base + "/disc1/files/em/pl09.das", "PL09", 4));
    CHECK(writeFile(base + "/disc1/files/etc.dat", "ETC", 3));
    const char skin[] = "a skin of Leon, longer than the disc's file";  // 43 bytes
    CHECK(writeFile(base + "/mods/a/EM/PL08.DAS", skin, sizeof(skin) - 1));
    CHECK(writeFile(base + "/mods/a/EM/pl09.das", "A09", 3));
    CHECK(writeFile(base + "/mods/b/files/em/pl09.das", "B-09!", 5));  // pack b after a: b wins
    CHECK(writeFile(base + "/mods/a/notes.txt", "x", 1));              // not on the disc
    // (05.12.2026) pack z, a collection of skins in folders, after a and b: its variant never replaces their own files
    CHECK(makeDirs(base + "/mods/z/Leon Asia/em") &&
          writeFile(base + "/mods/z/Leon Asia/em/pl09.das", "Z-nested-09", 11));
    CHECK(writeFile(base + "/mods/.hidden/etc.dat", "NO", 2));         // hidden: not a pack
    // (12.12.2026) a weapon archive whose first part does not fit the weapon's place is left out; since patch 0987
    // (16.12.2026) the place of a mod's weapon holds RE4_MOD_WEP_MAX (2 MB): 0x716e0 fits, 0x200100 does not
    {
        std::vector<unsigned char> wep(0x440), fits(0x440), over(0x440);
        wep[0x25] = 0x07, wep[0x26] = 0x16, wep[0x27] = 0xE0;   // 0x716e0
        fits[0x25] = 0x06, fits[0x26] = 0xC6, fits[0x27] = 0x60;  // 0x6c660
        over[0x25] = 0x20, over[0x26] = 0x01;                     // 0x200100
        CHECK(writeFile(base + "/disc1/files/wep11.drs", wep.data(), 0x40) &&
              writeFile(base + "/disc1/files/wep12.drs", fits.data(), 0x40) &&
              writeFile(base + "/disc1/files/wep13.drs", over.data(), 0x40));
        CHECK(writeFile(base + "/mods/a/WEP11.DRS", wep.data(), wep.size()) &&
              writeFile(base + "/mods/a/wep12.drs", fits.data(), fits.size()) &&
              writeFile(base + "/mods/a/wep13.drs", over.data(), over.size()));
    }
    CHECK(makeDirs(base + "/mods/b/files/sound") &&
          writeFile(base + "/mods/b/files/sound/quickslot.wav", "RIFF", 4));  // the quick slots' sound, no disc file
    // a player archive: the disc's with a body of 0x1000 bytes, the mod's of 0x200000 (patch 0901)
    std::vector<unsigned char> small(0x440), large(0x440), huge(0x440), over(0x440);
    small[0x26] = 0x10;  // part 0 (type 0): 0x1000 bytes
    large[0x25] = 0x20;  // 0x200000 bytes
    huge[0x25] = 0x78;   // 0x780000 bytes: larger than the place in MEM1 (6 MB), the mods' place's player part
    over[0x25] = 0x81;   // 0x810000 bytes: larger than both
    CHECK(writeFile(base + "/disc1/files/em/pl10.drs", small.data(), small.size()));

    char saved[1024];
    snprintf(saved, sizeof(saved), "%s", re4_data_dir());
    re4_set_data_dir(root);
    TestFileInfo fi;
    memset(&fi, 0, sizeof(fi));
    unsigned char buf[64];
    CHECK(DVDOpen("em/pl08.das", &fi) == 1 && fi.length == sizeof(skin) - 1 && fi.startAddr == 0x1000);
    memset(buf, 0xEE, sizeof(buf));
    CHECK(DVDReadAsyncPrio(&fi, buf, 64, 0, onRead, 2) == 1 && gReadResult == 64 &&
          memcmp(buf, skin, sizeof(skin) - 1) == 0 && buf[sizeof(skin) - 1] == 0);
    CHECK(DVDOpen("em/pl09.das", &fi) == 1 && fi.length == 5);
    CHECK(DVDReadAsyncPrio(&fi, buf, 32, 0, onRead, 2) == 1 && gReadResult == 32 && memcmp(buf, "B-09!", 5) == 0);
    CHECK(strcmp(re4_mod_sound_path(), (base + "/mods/b/files/sound/quickslot.wav").c_str()) == 0);
    CHECK(DVDOpen("etc.dat", &fi) == 1 && fi.length == 3);
    CHECK(DVDReadAsyncPrio(&fi, buf, 32, 0, onRead, 2) == 1 && gReadResult == 32 && memcmp(buf, "ETC", 3) == 0);
    CHECK(DVDOpen("wep11.drs", &fi) == 1 && fi.length == 0x440);  // larger than 0x70000: the mod's (patch 0987)
    CHECK(DVDOpen("wep12.drs", &fi) == 1 && fi.length == 0x440);  // fits: the mod's
    CHECK(DVDOpen("wep13.drs", &fi) == 1 && fi.length == 0x40);   // larger than 2 MB: the disc's
    // (26.12.2026) a pack from the app's shop: in a folder of its own, enciphered, after the others by its name
    {
        unsigned char key[32] = {}, file[32 + 7] = {'C', 'E', '4', 'S', 'H', 'O', 'P', '1', 9, 8, 7};
        memcpy(file + 32, "FROM IT", 7);
        re4_shop_cipher(key, file + 8, 0, file + 32, 7);
        CHECK(makeDirs(base + "/shop/bb") && writeFile(base + "/shop/bb/etc.dat", file, sizeof(file)) &&
              makeDirs(base + "/shop/c") && writeFile(base + "/shop/c/etc.dat", "OFF", 3) &&
              writeFile(base + "/shop/c/.off", "", 0));
        setenv("RE4_SHOP_DIR", (base + "/shop").c_str(), 1);
        setenv("RE4_SHOP_KEY", std::string(64, '0').c_str(), 1);
        re4_set_data_dir(root);
        CHECK(DVDOpen("etc.dat", &fi) == 1 && fi.length == 7);
        CHECK(DVDReadAsyncPrio(&fi, buf, 32, 0, onRead, 2) == 1 && gReadResult == 32 && memcmp(buf, "FROM IT", 7) == 0);
        CHECK(DVDOpen("em/pl09.das", &fi) == 1 && fi.length == 5);  // the other packs as before
        unsetenv("RE4_SHOP_DIR");
        unsetenv("RE4_SHOP_KEY");
        re4_set_data_dir(root);
        CHECK(DVDOpen("etc.dat", &fi) == 1 && fi.length == 3);
    }
    // the weapon's place (patch 0987): the fixed one up to 0x70000, then one block of the mods' place, kept
    {
        void* wp = re4_wep_data_place("wep11.drs");
        CHECK(re4_weapon_sound_bank() == 11);
        re4_wep_data_place("em/wep02.drs");
        CHECK(re4_weapon_sound_bank() == 2);
        re4_wep_data_place("em/pl00.drs");
        CHECK(re4_weapon_sound_bank() == -1);
        CHECK(re4_wep_data_place("wep12.drs") == 0 && wp != 0 && re4_wep_data_place("wep11.drs") == wp &&
              re4_mod_place_holds(wp, RE4_MOD_WEP_MAX) && re4_wep_data_place("wep13.drs") == 0);
        // (17.12.2026) the game freeing the weapon's module leaves the block: no other taker gets it
        CHECK(re4_mod_em_release(wp) == 0);
        void* other = re4_mod_place_alloc(0x1000, "a test block beside the weapon's");
        CHECK(other != 0 && other != wp && re4_wep_data_place("wep11.drs") == wp);
        CHECK(re4_mod_em_release(other) == 1);
    }
    // the FST in MEM1 carries the new size too
    const unsigned char* fst = (const unsigned char*) DVDGetFSTLocation();
    CHECK(fst[2 * 12 + 11] == sizeof(skin) - 1 && fst[3 * 12 + 11] == 5 && fst[5 * 12 + 11] == 3);
    // the player's place (patch 0901): the disc's archive keeps the fixed one
    CHECK(re4_player_data_place("em/pl10.drs", 0x118000) == 0 && !re4_player_modded());
    CHECK(re4_mod_event_part("ev000e", "b", "t", "pl0000", 0) == 0); // the disc's Leon keeps the jacket
    CHECK(re4_mod_event_head("ev0001", "pl0000") == 0 && re4_mod_event_head("ev0002", "pl0000") == 0); // and his head
    CHECK(re4_mod_codec_head() == 0); // in the codec too (patch 0910)
    CHECK(re4_player_data_place("em/missing.drs", 0x118000) == 0);

    // a larger mod: the place behind the cheats' (and the primitive buffer's overflow, per half)
    CHECK(makeDirs(base + "/mods/c/em") && writeFile(base + "/mods/c/em/pl10.drs", large.data(), large.size()));
    re4_set_data_dir(root);
    // larger than 6 MB: the player's part of the mods' place, larger than 8 MB: none (the fixed place)
    CHECK(writeFile(base + "/mods/c/em/pl10.drs", huge.data(), huge.size()));
    re4_set_data_dir(root);
    {
        void* p = re4_player_data_place("em/pl10.drs", 0x118000);
        CHECK(p && p == re4_mod_player_place(0x780000) && re4_mod_place_holds(p, RE4_MOD_PLAYER_MAX));
    }
    CHECK(writeFile(base + "/mods/c/em/pl10.drs", over.data(), over.size()));
    re4_set_data_dir(root);
    CHECK(re4_player_data_place("em/pl10.drs", 0x118000) == 0);
    CHECK(writeFile(base + "/mods/c/em/pl10.drs", large.data(), large.size()));
    re4_set_data_dir(root);
    {
        // (22.11.2026) up to 6 MB too in the mods' place: MEM1's former place lies in the heaps since 1.1.0
        void* p = re4_player_data_place("em/pl10.drs", 0x118000);
        CHECK(p && p == re4_mod_player_place(0x780000) && re4_player_modded());
    }
    // cutscenes: a skin's jacket parts in costume 0 take its pl000e, nothing else
    CHECK(re4_mod_event_part("ev000e", "b", "t", "pl0000", 0) && re4_mod_event_part("ev001e", "b", "t", "pl0000", 0));
    CHECK(!re4_mod_event_part("ev000e", "b", "t", "pl0000", 1) && !re4_mod_event_part("ev0002", "b", "t", "pl0000", 0));
    // and its head (patch 0906): the event's head ev0001 and eyes ev0002 on Leon's body, nothing else
    CHECK(re4_mod_event_head("ev0001", "pl0000") == 6 && re4_mod_event_head("ev0002", "pl0000") == 8);
    CHECK(re4_mod_event_head("ev0003", "pl0000") == 0 && re4_mod_event_head("ev0001", "em1000") == 0 &&
          re4_mod_event_head("ev1001", "pl0000") == 0);
    CHECK(re4_mod_codec_head() == 1); // the codec's Leon too (patch 0910)
    // the skin's head plays the event head's face animation (patch 0907) while the event head holds its model
    {
        int ev = 0, ev2 = 0, skin = 0, skin2 = 0, model = 0, model2 = 0, other = 0;
        void* m = 0;
        CHECK(re4_mod_shape_twin(&ev, &model, &m) == 0);
        re4_mod_shape_pair(&ev, &model, &skin, &model2);
        CHECK(re4_mod_shape_twin(&ev, &model, &m) == &skin && m == &model2);
        CHECK(re4_mod_shape_twin(&skin, &model2, &m) == 0); // one way only
        re4_mod_shape_pair(&ev2, &model, &skin2, &model2);
        CHECK(re4_mod_shape_twin(&ev2, &model, 0) == &skin2 && re4_mod_shape_twin(&ev, &model, 0) == &skin);
        CHECK(re4_mod_shape_twin(&ev, &other, 0) == 0 && re4_mod_shape_twin(&ev, &model, 0) == 0); // reused: gone
        re4_mod_shape_pair(&ev2, &model, &skin, &model2); // a new pair for the same event head replaces the old
        CHECK(re4_mod_shape_twin(&ev2, &model, 0) == &skin);
        re4_mod_shape_pair(&ev, &model, &ev, &model);
        CHECK(re4_mod_shape_twin(&ev, &model, 0) == 0);
    }
    re4_prim_extra_reset(0);
    re4_prim_extra_reset(1);
    {
        // (22.11.2026) a block of the mods' place, one half per frame buffer
        unsigned char* const x = (unsigned char*) re4_prim_extra(1, 0x21);
        CHECK(x && re4_mod_place_holds(x - RE4_MEM1_PRIM_EXTRA_HALF, 2 * RE4_MEM1_PRIM_EXTRA_HALF));
        unsigned char* const base = x - RE4_MEM1_PRIM_EXTRA_HALF;
        CHECK(re4_prim_extra(1, 0x20) == (void*) (base + RE4_MEM1_PRIM_EXTRA_HALF + 0x40));
        CHECK(re4_prim_extra(0, RE4_MEM1_PRIM_EXTRA_HALF + 1) == 0);
        CHECK(re4_prim_extra(0, 0x20) == (void*) base);
        re4_prim_extra_reset(1);
        CHECK(re4_prim_extra(1, 0x20) == (void*) (base + RE4_MEM1_PRIM_EXTRA_HALF));
    }
    re4_prim_extra_reset(0);
    re4_prim_extra_reset(1);

    // pack b switched off in the menu (a file .off): pack a's pl09 again
    CHECK(writeFile(base + "/mods/b/.off", "", 0));
    re4_set_data_dir(root);
    CHECK(DVDOpen("em/pl09.das", &fi) == 1 && fi.length == 3);
    CHECK(DVDReadAsyncPrio(&fi, buf, 32, 0, onRead, 2) == 1 && gReadResult == 32 && memcmp(buf, "A09", 3) == 0);
    // (11.12.2026) one file of pack a switched off on its own (.off-files, ModSwitch.java): the next pack's (z, its own
    // folder) or the disc's; the rest of pack a stays
    CHECK(writeFile(base + "/mods/a/.off-files", "em/pl09.das\n", 12));
    re4_set_data_dir(root);
    CHECK(DVDOpen("em/pl09.das", &fi) == 1 && fi.length == 11);
    CHECK(DVDReadAsyncPrio(&fi, buf, 32, 0, onRead, 2) == 1 && gReadResult == 32 && memcmp(buf, "Z-nested-09", 11) == 0);
    CHECK(writeFile(base + "/mods/a/.off-files", "", 0));

    // without mods/ the disc's own files again
    CHECK(system(("rm -rf '" + base + "/mods'").c_str()) == 0);
    re4_set_data_dir(root);
    CHECK(DVDOpen("em/pl08.das", &fi) == 1 && fi.length == 4);
    CHECK(DVDReadAsyncPrio(&fi, buf, 32, 0, onRead, 2) == 1 && gReadResult == 32 && memcmp(buf, "PL08", 4) == 0);

    re4_set_data_dir(saved);
    CHECK(system(("rm -rf '" + base + "'").c_str()) == 0);
    // a skin hung on a cutscene's skeleton (re4_mod_event_skin_part, r105s10's Ada): strands on a joint that is another one there go
    // to its nearest parent that is the same, all others stay
    {
        static unsigned char skin[0x800], event[0x800];
        const auto put32 = [](unsigned char* p, unsigned v) { memcpy(p, &v, 4); };
        const auto joints = [&](unsigned char* m, int n) {
            put32(m, 0x60);
            m[0x19] = (unsigned char) n;
            for (int i = 0; i < n; i++) {
                unsigned char* r = m + 0x60 + i * 16;
                const float c[3] = {0.0f, (float) i, 0.0f};
                // as the converter leaves it: the disc's bytes partsNo, parentNo, 0, 0 as one word in host order
                put32(r, (unsigned) i << 24 | (unsigned) (i == 0 ? 0xFF : i == 31 ? 30 : i >= 26 ? 4 : i - 1) << 16);
                memcpy(r + 4, c, 12);
            }
        };
        joints(skin, 32);
        joints(event, 40);
        put32(event + 0x60 + 28 * 16, 28u << 24 | 17u << 16);  // another parent
        const float far = 300.0f;
        memcpy(event + 0x60 + 30 * 16 + 4, &far, 4);  // another place: its child 31 goes with it
        memcpy(event + 0x60 + 7 * 16 + 4, &far, 4);   // the body: stays
        put32(skin + 0x14, 0x400);
        skin[0x18] = 4;
        const unsigned char w[4][8] = {{4, 28, 0, 2, 40, 60}, {30, 31, 0, 2, 50, 50}, {27, 29, 7, 3, 20, 30, 50}, {7, 0, 0, 1, 100}};
        memcpy(skin + 0x400, w, sizeof(w));
        const int moved = re4_event_fit_probe(skin, event);
        const unsigned char* g = skin + 0x400;
        const bool fit = moved == 3 && g[0] == 4 && g[1] == 4 && g[4] == 40 && g[8] == 4 && g[9] == 4 && g[16] == 27 && g[17] == 29 &&
                         g[18] == 7 && g[24] == 7;
        if (!fit) {
            re4_log("  a skin on a cutscene's skeleton: %d joints moved, ids %d %d %d %d %d %d %d", moved, g[0], g[1], g[8], g[9], g[16], g[17],
                    g[18]);
        }
        ok = ok && fit;
    }
    report("dvd mods", ok);
}

// The skins in the cutscenes (runtime/dvd.cpp re4_mod_event_bin, patch 0915): an event's copy of an entry of a
// character archive a mod replaces is drawn from the skin's same entry; any other bin stays the event's.
extern "C" void* re4_mod_event_bin(const void* header, int index, const char* name, void* data);
static std::vector<unsigned char> testArchive(const unsigned char* e0, const unsigned char* e1)
{
    std::vector<unsigned char> f(0x440 + 0x80, 0);
    auto put = [&](size_t at, unsigned v) { f[at] = v >> 24; f[at + 1] = v >> 16; f[at + 2] = v >> 8; f[at + 3] = v; };
    put(0x20, 0);           // part 0: the data archive
    put(0x24, 0x80);        // its size
    put(0x2C, 0x440);       // its place in the file
    put(0x40, 0xFFFFFFFFu); // the end of the table
    unsigned char* b = &f[0x440];
    b[3] = 2;                                           // two entries
    b[16 + 3] = 0x20, b[20 + 3] = 0x50;                 // at 0x20 and 0x50
    memcpy(b + 24, "DUM\0DUM\0", 8);
    memcpy(b + 0x20, e0, 0x30);
    memcpy(b + 0x50, e1, 0x30);
    return f;
}

static void testEventSkins()
{
    bool ok = true;
    char tmpl[] = "/tmp/re4-evskin-test-XXXXXX";
    const char* root = mkdtemp(tmpl);
    CHECK(root != 0);
    if (!root) {
        report("event skins", false);
        return;
    }
    std::string base = root;
    unsigned char disc0[0x30], disc1[0x30], skin0[0x30], skin1[0x30];
    for (int i = 0; i < 0x30; i++) {
        disc0[i] = (unsigned char) (i * 7 + 1), disc1[i] = (unsigned char) (i * 13 + 5);
        skin0[i] = (unsigned char) (0xA0 + i), skin1[i] = (unsigned char) (0x50 + i);
    }
    std::vector<unsigned char> discArc = testArchive(disc0, disc1), skinArc = testArchive(skin0, skin1);
    std::vector<FstEntry> fst0 = {
        {true, "em", 0, 3},
        {false, "pl01.drs", 0x1000, (unsigned) discArc.size()},
    };
    std::vector<unsigned char> f0 = buildFst(fst0);
    unsigned char boot0[0x40] = "G4BE08";
    CHECK(makeDirs(base + "/disc1/sys") && makeDirs(base + "/disc1/files/em") && makeDirs(base + "/mods/x/em"));
    CHECK(writeFile(base + "/disc1/sys/fst.bin", f0.data(), f0.size()));
    CHECK(writeFile(base + "/disc1/sys/boot.bin", boot0, sizeof(boot0)));
    CHECK(writeFile(base + "/disc1/files/em/pl01.drs", discArc.data(), discArc.size()));
    CHECK(writeFile(base + "/mods/x/em/pl01.drs", skinArc.data(), skinArc.size()));
    char saved[1024];
    snprintf(saved, sizeof(saved), "%s", re4_data_dir());
    re4_set_data_dir(root);
    // an event of three bins, as the game holds it (native words): a copy of the disc's entry 1, a model of its own,
    // and a copy of entry 0 under a name of another character
    std::vector<unsigned char> ev(0x200, 0);
    auto w = [&](size_t at, unsigned v) { memcpy(&ev[at], &v, 4); };
    w(0x48, 3);
    w(0x4C, 0x60);
    snprintf((char*) &ev[0x60], 0x30, "em/pl01/pl010b.bin"), w(0x60 + 0x30, 0x140);
    snprintf((char*) &ev[0xA0], 0x30, "em/pl01/ev0101.bin"), w(0xA0 + 0x30, 0x170);
    snprintf((char*) &ev[0xE0], 0x30, "em/pl02/pl020a.bin"), w(0xE0 + 0x30, 0x1A0);
    memcpy(&ev[0x140], disc1, 0x30);
    memset(&ev[0x170], 0x33, 0x30);
    memcpy(&ev[0x1A0], disc0, 0x30);
    unsigned char* got = (unsigned char*) re4_mod_event_bin(ev.data(), 0, "em/pl01/pl010b.bin", &ev[0x140]);
    CHECK(got != &ev[0x140] && got && memcmp(got, skin1, 0x30) == 0);
    CHECK(re4_mod_event_bin(ev.data(), 1, "em/pl01/ev0101.bin", &ev[0x170]) == &ev[0x170]);
    got = (unsigned char*) re4_mod_event_bin(ev.data(), 2, "em/pl02/pl020a.bin", &ev[0x1A0]);
    CHECK(got && memcmp(got, skin0, 0x30) == 0);  // by its bytes, whatever its name
    CHECK(re4_mod_event_bin(ev.data(), 0, "obj/objmodel/obm0300.bin", &ev[0x140]) == &ev[0x140]);
    // without the mod: the event's own
    CHECK(system(("rm -rf '" + base + "/mods'").c_str()) == 0);
    re4_set_data_dir(root);
    CHECK(re4_mod_event_bin(ev.data(), 0, "em/pl01/pl010b.bin", &ev[0x140]) == &ev[0x140]);
    re4_set_data_dir(saved);
    CHECK(system(("rm -rf '" + base + "'").c_str()) == 0);
    report("event skins", ok);
}

// (11.12.2026) Ashley in a cutscene whose body is the skin's (patch 0915) and whose head is the skin's own without face
// shapes (the Studio's FBX Ashley: her figure in entries 0, 4 and 6, head 2 and face 3 shrunk to a point): every event
// part of her gives way to the skin's whole field figure, head and face first and the body last (patch 0946's
// 0x100 path); a skin head with face shapes keeps the head swap (1), a skin with the disc's head the event's own (0).
extern "C" int re4_mod_event_skin_part(const char* name, const char* oya, const void* body, int oyaParts, void** bins,
                                       void** tpls, int max);
static std::vector<unsigned char> testArchiveN(const std::vector<std::vector<unsigned char>>& e)
{
    const unsigned n = (unsigned) e.size(), head = (16 + n * 8 + 31) & ~31u;
    std::vector<unsigned char> f(0x440 + head + n * 0x30, 0);
    auto put = [&](size_t at, unsigned v) { f[at] = v >> 24; f[at + 1] = v >> 16; f[at + 2] = v >> 8; f[at + 3] = v; };
    put(0x20, 0);
    put(0x24, head + n * 0x30);
    put(0x2C, 0x440);
    put(0x40, 0xFFFFFFFFu);
    put(0x440, n);
    for (unsigned i = 0; i < n; i++) {
        put(0x440 + 16 + i * 4, head + i * 0x30);
        memcpy(&f[0x440 + 16 + n * 4 + i * 4], "DUM", 4);
        memcpy(&f[0x440 + head + i * 0x30], e[i].data(), 0x30);
    }
    return f;
}

static void testEventSkinFigure()
{
    bool ok = true;
    char tmpl[] = "/tmp/re4-evfig-test-XXXXXX";
    const char* root = mkdtemp(tmpl);
    CHECK(root != 0);
    if (!root) {
        report("event skin figure", false);
        return;
    }
    std::string base = root;
    const unsigned kN = 17;
    std::vector<std::vector<unsigned char>> disc(kN, std::vector<unsigned char>(0x30)), skin = disc;
    for (unsigned i = 0; i < kN; i++)
        for (unsigned j = 0; j < 0x30; j++) {
            disc[i][j] = (unsigned char) (i * 11 + j * 7 + 1);
            skin[i][j] = j >= 0x2C ? 0 : (unsigned char) (0x80 + i * 5 + j);  // shapeOfs 0: no face shapes
        }
    std::vector<unsigned char> discArc = testArchiveN(disc);
    std::vector<FstEntry> fst0 = {
        {true, "em", 0, 3},
        {false, "pl01.drs", 0x1000, (unsigned) discArc.size()},
    };
    std::vector<unsigned char> f0 = buildFst(fst0);
    unsigned char boot0[0x40] = "G4BE08";
    CHECK(makeDirs(base + "/disc1/sys") && makeDirs(base + "/disc1/files/em"));
    CHECK(writeFile(base + "/disc1/sys/fst.bin", f0.data(), f0.size()));
    CHECK(writeFile(base + "/disc1/sys/boot.bin", boot0, sizeof(boot0)));
    CHECK(writeFile(base + "/disc1/files/em/pl01.drs", discArc.data(), discArc.size()));
    char saved[1024];
    snprintf(saved, sizeof(saved), "%s", re4_data_dir());
    // an event with a copy of the disc's body (entry 0)
    std::vector<unsigned char> ev(0x200, 0);
    auto w = [&](size_t at, unsigned v) { memcpy(&ev[at], &v, 4); };
    w(0x48, 1);
    w(0x4C, 0x60);
    snprintf((char*) &ev[0x60], 0x30, "em/pl01/pl0100.bin"), w(0x60 + 0x30, 0x140);
    memcpy(&ev[0x140], disc[0].data(), 0x30);
    auto run = [&](const std::vector<std::vector<unsigned char>>& sk, int* result, void** sb, void** st) {
        std::vector<unsigned char> arc = testArchiveN(sk);
        CHECK(system(("rm -rf '" + base + "/mods'").c_str()) == 0);
        CHECK(makeDirs(base + "/mods/x/em") && writeFile(base + "/mods/x/em/pl01.drs", arc.data(), arc.size()));
        re4_set_data_dir(root);
        unsigned char* body = (unsigned char*) re4_mod_event_bin(ev.data(), 0, "em/pl01/pl0100.bin", &ev[0x140]);
        CHECK(body && body != &ev[0x140] && memcmp(body, sk[0].data(), 0x30) == 0);
        *result = re4_mod_event_skin_part("ev0101", "pl0100", body, 141, sb, st, 8);
        return body;
    };
    void* sb[8] = {};
    void* st[8] = {};
    int got = 0;
    // the FBX Ashley: the whole figure, face (3) first, then head 2, outfits 4 and 6, hands 13 and 16, the body last
    void* body = run(skin, &got, sb, st);
    CHECK(got == (0x100 | 7));
    static const unsigned kOrder[7] = {3, 2, 4, 6, 13, 16, 0};
    static const unsigned kTpl[7] = {5, 7, 1, 1, 1, 1, 1};
    for (int k = 0; k < 7 && got == (0x100 | 7); k++) {
        CHECK(sb[k] && memcmp(sb[k], skin[kOrder[k]].data(), 0x30) == 0);
        CHECK(st[k] && memcmp(st[k], skin[kTpl[k]].data(), 0x30) == 0);
    }
    CHECK(got != (0x100 | 7) || sb[6] == body);
    // the eyes and any other part of hers the same (patch 0946 hangs once, hides each)
    CHECK(re4_mod_event_skin_part("ev0105", "pl0100", body, 141, sb, st, 8) == (0x100 | 7));
    // a skin head with face shapes: the head swap as before
    std::vector<std::vector<unsigned char>> shaped = skin;
    shaped[2][0x2F] = 0x40;
    body = run(shaped, &got, sb, st);
    CHECK(got == 1 && sb[0] && memcmp(sb[0], shaped[2].data(), 0x30) == 0);
    CHECK(re4_mod_event_skin_part("ev0103", "pl0100", body, 141, sb, st, 8) == 0);
    // the disc's head kept: the event's own head
    std::vector<std::vector<unsigned char>> discHead = skin;
    discHead[2] = disc[2];
    body = run(discHead, &got, sb, st);
    CHECK(got == 0);
    re4_set_data_dir(saved);
    CHECK(system(("rm -rf '" + base + "'").c_str()) == 0);
    report("event skin figure", ok);
}

// CubeEvil4 Studio S1 (runtime/studio_host.cpp, patch 0930): the SN file server on the device. Off without the folder;
// with it the viewer's table made from the disc's em/ archives, entries and motions of an archive, real files read and
// written below the folder (any case), the PC's path forms.
extern "C" {
int PCopen(const char* path, int flags, int mode);
int PCcreat(const char* path, int mode);
int PCclose(int fd);
int PCread(int fd, void* buf, int size);
int PCwrite(int fd, const void* buf, int size);
int PClseek(int fd, int offset, int whence);
}
static void testStudio()
{
    bool ok = true;
    char tmpl[] = "/tmp/re4-studio-test-XXXXXX";
    const char* root = mkdtemp(tmpl);
    CHECK(root != 0);
    if (!root) {
        report("studio", false);
        return;
    }
    std::string base = root;
    // an archive of 5 entries: BIN, TPL, BIN, FCV, DUM (the last one's bytes stay as they are)
    const char* kinds[5] = {"BIN", "TPL", "BIN", "FCV", "DUM"};
    const unsigned at[5] = {0x40, 0x60, 0x80, 0xA0, 0xC0};
    std::vector<unsigned char> arc(0x440 + 0xE0, 0);
    auto put = [&](size_t a, unsigned v) { arc[a] = v >> 24; arc[a + 1] = v >> 16; arc[a + 2] = v >> 8; arc[a + 3] = v; };
    put(0x20, 0), put(0x24, 0xE0), put(0x2C, 0x440), put(0x40, 0xFFFFFFFFu);
    unsigned char* b = &arc[0x440];
    b[3] = 5;
    for (int i = 0; i < 5; i++) {
        b[16 + i * 4 + 2] = (unsigned char) (at[i] >> 8), b[16 + i * 4 + 3] = (unsigned char) at[i];
        memcpy(b + 16 + 20 + i * 4, kinds[i], 3);
    }
    for (int i = 0; i < 0x20; i++) {
        b[0xC0 + i] = (unsigned char) (0x41 + i);
    }
    std::vector<FstEntry> fst = {
        {true, "em", 0, 3},
        {false, "pl08.drs", 0x1000, (unsigned) arc.size()},
    };
    std::vector<unsigned char> f0 = buildFst(fst);
    unsigned char boot[0x40] = "G4BE08";
    CHECK(makeDirs(base + "/disc1/sys") && makeDirs(base + "/disc1/files/em"));
    CHECK(writeFile(base + "/disc1/sys/fst.bin", f0.data(), f0.size()));
    CHECK(writeFile(base + "/disc1/sys/boot.bin", boot, sizeof(boot)));
    CHECK(writeFile(base + "/disc1/files/em/pl08.drs", arc.data(), arc.size()));
    char saved[1024];
    snprintf(saved, sizeof(saved), "%s", re4_data_dir());
    re4_set_data_dir(root);
    // off without the folder
    CHECK(re4_host_files() == 0);
    CHECK(PCopen("Room/Em/mot_tbl.txt", 0, 0) == -1);
    CHECK(makeDirs(base + "/studio"));
    CHECK(re4_host_files() == 1);
    // the table: a set per BIN with the next palette (BIN 2: the last one before it), the archive's motions
    int fd = PCopen("Room/Em/mot_tbl.txt", 0, 0);
    CHECK(fd > 0);
    char table[8192] = {0};
    const int n = fd > 0 ? PCread(fd, table, sizeof(table) - 1) : 0;
    CHECK(n > 0 && PCclose(fd) == 0);
    std::string t(table, n > 0 ? n : 0);
    CHECK(t.find("_SET {\r\npl08_000 {\r\n\tpl08_000b, pl08_000t, pl08_m\r\n}\r\n") != std::string::npos);
    CHECK(t.find("pl08_002b {\r\n\t@/em/pl08.drs/e002\r\n}") != std::string::npos);
    CHECK(t.find("pl08_002t {\r\n\t@/em/pl08.drs/e001\r\n}") != std::string::npos);
    CHECK(t.find("pl08_m {\r\n\t@/em/pl08.drs/m###\r\n}") != std::string::npos);
    CHECK(t.find("wep_none {") != std::string::npos && t.find("pl_none") == std::string::npos);
    CHECK(t.find("_ONTO {\r\n}\r\n") != std::string::npos);
    FILE* copy = fopen((base + "/studio/mot_tbl.generated.txt").c_str(), "rb");
    CHECK(copy != 0);
    if (copy) {
        fclose(copy);
    }
    // an entry (as the PC's absolute path), seek and read
    fd = PCopen("d:\\bio4\\@/em/pl08.drs/e004", 0, 0);
    CHECK(fd > 0);
    unsigned char got[0x40];
    CHECK(PClseek(fd, 0, 2) == 0x20 && PClseek(fd, 4, 0) == 4);
    CHECK(PCread(fd, got, sizeof(got)) == 0x1C && got[0] == 0x45);
    CHECK(PCclose(fd) == 0 && PCclose(fd) == -1);
    // the first motion; no second one, no entry 9
    fd = PCopen("@/em/pl08.drs/m000", 0, 0);
    CHECK(fd > 0 && PClseek(fd, 0, 2) == 0x20);
    PCclose(fd);
    CHECK(PCopen("@/em/pl08.drs/m001", 0, 0) == -1);
    CHECK(PCopen("@/em/pl08.drs/e009", 0, 0) == -1);
    CHECK(PCopen("@/em/none.drs/e000", 0, 0) == -1);
    // a real file: written (folders made), read back by another case, its own table wins over the made one
    fd = PCcreat("d:\\bio4\\Room\\Em\\mot_tbl.txt", 0);
    CHECK(fd > 0 && PCwrite(fd, "_SET {\r\n}\r\n", 11) == 11 && PCclose(fd) == 0);
    fd = PCopen("ROOM/em/MOT_TBL.TXT", 0, 0);
    CHECK(fd > 0 && PClseek(fd, 0, 2) == 11);
    PCclose(fd);
    CHECK(PCopen("SETROOT:d:\\bio4", 0, 0) == 0);
    re4_set_data_dir(saved);
    CHECK(system(("rm -rf '" + base + "'").c_str()) == 0);
    report("studio", ok);
}

// The release from each disc header (port/docs/retail-eu-plan.md): debug build, European and US
// release, a header without the table's place (the test above), another game.
extern "C" void re4_core_debug_menu(void);    // runtime/core_api.cpp
extern "C" int re4_debug_menu_request(void);

static void testDiscRelease()
{
    bool ok = true;
    char tmpl[] = "/tmp/re4-release-test-XXXXXX";
    const char* root = mkdtemp(tmpl);
    CHECK(root != 0);
    if (!root) {
        report("disc release", false);
        return;
    }
    std::string base = root;
    std::vector<unsigned char> fst = buildFst({{false, "a.dat", 0x1000, 1}});
    char saved[1024];
    snprintf(saved, sizeof(saved), "%s", re4_data_dir());
    struct Case {
        const char* id;
        unsigned fstOffset;
        unsigned size;
        int release;
    } cases[] = {
        {"G4BE08", 0x28FE00, 0x440, RE4_DISC_DEBUG},  {"G4BP08", 0x236500, 0x440, RE4_DISC_RETAIL_EU},
        {"G4BE08", 0x231A00, 0x440, RE4_DISC_RETAIL_US}, {"G4BE08", 0, 0x40, RE4_DISC_DEBUG},
        {"GXXE01", 0x28FE00, 0x440, RE4_DISC_UNKNOWN},   {"G4BJ08", 0x235300, 0x440, RE4_DISC_RETAIL_JP},
        {"G4BJ08", 0x235300, 0x440, RE4_DISC_RETAIL_JP},
    };
    int n = 0;
    for (const Case& c : cases) {
        std::string dir = base + "/case" + std::to_string(n++);
        unsigned char boot[0x440];
        memset(boot, 0, sizeof(boot));
        memcpy(boot, c.id, 6);
        if (c.size >= 0x428) {
            boot[0x424] = (unsigned char) (c.fstOffset >> 24);
            boot[0x425] = (unsigned char) (c.fstOffset >> 16);
            boot[0x426] = (unsigned char) (c.fstOffset >> 8);
            boot[0x427] = (unsigned char) c.fstOffset;
        }
        CHECK(makeDirs(dir + "/disc0/sys") && makeDirs(dir + "/disc0/files"));
        CHECK(writeFile(dir + "/disc0/sys/fst.bin", fst.data(), fst.size()));
        CHECK(writeFile(dir + "/disc0/sys/boot.bin", boot, c.size));
        CHECK(writeFile(dir + "/disc0/files/a.dat", "A", 1));
        // the last Japanese case: the Korean translation's main.dol (two instructions, retail-jp-plan.md)
        const bool korean = &c == &cases[sizeof(cases) / sizeof(cases[0]) - 1];
        if (korean) {
            std::vector<unsigned char> dol(0x29cd8, 0);
            const unsigned char li30[4] = {0x3B, 0xC0, 0x00, 0x01}, li31[4] = {0x3B, 0xE0, 0x00, 0x01};
            memcpy(&dol[0x14b7c], li30, 4);
            memcpy(&dol[0x29cd4], li31, 4);
            CHECK(writeFile(dir + "/disc0/sys/main.dol", dol.data(), dol.size()));
        }
        re4_set_data_dir(dir.c_str());
        CHECK(re4_disc_release() == c.release);
        CHECK(re4_disc_retail_kr() == (korean ? 1 : 0));
        CHECK(re4_disc_retail_us() == (c.release == RE4_DISC_RETAIL_US));
        const bool retail = c.release == RE4_DISC_RETAIL_EU || c.release == RE4_DISC_RETAIL_US ||
                            c.release == RE4_DISC_RETAIL_JP;
        CHECK(re4_disc_retail() == (retail ? 1 : 0));
        // the game sees the header's id, the debug build's for the European and Japanese discs (memory
        // card files)
        const bool asDebug = c.release == RE4_DISC_RETAIL_EU || c.release == RE4_DISC_RETAIL_JP;
        CHECK(memcmp(DVDGetCurrentDiskID()->gameName, asDebug ? "G4BE" : c.id, 4) == 0);
        // SELECT held (the app): the debug menu, none with the retail discs (R6)
        re4_core_debug_menu();
        CHECK(re4_debug_menu_request() == (retail ? 0 : 1));
    }
    re4_set_data_dir((base + "/none").c_str());
    CHECK(re4_disc_release() == RE4_DISC_UNKNOWN);
    re4_set_data_dir(saved);
    std::string cmd = "rm -rf '" + base + "'";
    CHECK(system(cmd.c_str()) == 0);
    report("disc release", ok);
}

extern "C" int re4_formats_retail_order(void* data, unsigned size, const char* name);

// A big-endian archive body (count, rel, 0, 0, offsets, tags) with entries 0x20 apart.
static std::vector<unsigned char> retailBody(const std::vector<std::string>& tags)
{
    unsigned n = (unsigned) tags.size(), first = (0x10 + n * 8 + 0x1F) & ~0x1Fu;
    std::vector<unsigned char> b(first + n * 0x20);
    auto put = [&](unsigned at, unsigned v) {
        b[at] = (unsigned char) (v >> 24);
        b[at + 1] = (unsigned char) (v >> 16);
        b[at + 2] = (unsigned char) (v >> 8);
        b[at + 3] = (unsigned char) v;
    };
    put(0, n);
    for (unsigned i = 0; i < n; i++) {
        put(0x10 + i * 4, first + i * 0x20);
        memcpy(&b[0x10 + n * 4 + i * 4], tags[i].c_str(), tags[i].size());
    }
    return b;
}

static unsigned bodyOffset(const std::vector<unsigned char>& b, unsigned i)
{
    const unsigned char* p = &b[0x10 + i * 4];
    return (unsigned) p[0] << 24 | (unsigned) p[1] << 16 | (unsigned) p[2] << 8 | p[3];
}

static std::string bodyTag(const std::vector<unsigned char>& b, unsigned n, unsigned i)
{
    return std::string((const char*) &b[0x10 + n * 4 + i * 4]);
}

// The European archive order put back into the debug build's (formats.cpp retailOrder,
// port/docs/retail-eu-plan.md R2): Ada's rifle and Krauser, a table already in the debug order and
// one of another size left alone.
static void testRetailOrder()
{
    bool ok = true;
    std::vector<unsigned char> w = retailBody({"TPL", "BIN", "BIN", "BIN", "FCV"});
    unsigned o[5];
    for (unsigned i = 0; i < 5; i++) {
        o[i] = bodyOffset(w, i);
    }
    CHECK(re4_formats_retail_order(w.data(), (unsigned) w.size(), "ss/cmn/ss_wep40.dat") == 1);
    CHECK(bodyOffset(w, 0) == o[0] && bodyOffset(w, 1) == o[1] && bodyOffset(w, 2) == o[3] &&
          bodyOffset(w, 3) == o[4] && bodyOffset(w, 4) == o[2]);
    CHECK(bodyTag(w, 5, 2) == "BIN" && bodyTag(w, 5, 3) == "FCV" && bodyTag(w, 5, 4) == "BIN");
    CHECK(re4_formats_retail_order(w.data(), (unsigned) w.size(), "ss/cmn/ss_wep40.dat") == 0);  // put back already
    std::vector<unsigned char> d = retailBody({"TPL", "BIN", "BIN", "FCV"});  // the debug build's file
    std::vector<unsigned char> d0 = d;
    CHECK(re4_formats_retail_order(d.data(), (unsigned) d.size(), "ss/cmn/ss_wep40.dat") == 0 && d == d0);

    std::vector<std::string> kt(146, "FCV");
    const char* eu[] = {"BIN", "TPL", "BIN", "TPL", "BIN", "TPL", "BIN", "BIN", "BIN", "BIN", "BIN", "TPL", "TPL", "TPL"};
    for (unsigned i = 0; i < 14; i++) {
        kt[i] = eu[i];
    }
    std::vector<unsigned char> k = retailBody(kt);
    unsigned ko[146];
    for (unsigned i = 0; i < 146; i++) {
        ko[i] = bodyOffset(k, i);
    }
    CHECK(re4_formats_retail_order(k.data(), (unsigned) k.size(), "em/pl0a.drs") == 1);
    const unsigned from[8] = {6, 12, 7, 8, 9, 10, 11, 13};
    const char* dbg[8] = {"BIN", "TPL", "BIN", "BIN", "BIN", "BIN", "TPL", "TPL"};
    for (unsigned i = 0; i < 8; i++) {
        CHECK(bodyOffset(k, 6 + i) == ko[from[i]] && bodyTag(k, 146, 6 + i) == dbg[i]);
    }
    CHECK(bodyOffset(k, 5) == ko[5] && bodyOffset(k, 14) == ko[14]);
    std::vector<unsigned char> s = retailBody({"BIN", "TPL"});  // another archive: no rule
    std::vector<unsigned char> s0 = s;
    CHECK(re4_formats_retail_order(s.data(), (unsigned) s.size(), "em/pl00.drs") == 0 && s == s0);
    report("retail order", ok);
}

// --- yz2 ----------------------------------------------------------------------

// The game's set-up half (src/game/yz2code.cpp, in libre4_main).
game_u32 Yz2DecodeSet(char* str, void* buf);
void Yz2DecodeExec(void* dst);

static bool decodeFixture(const unsigned char* data, size_t size, size_t outSize, const char* sha)
{
    // The stream starts at the next 32-byte boundary after the header text,
    // counted from the absolute address: the input must be 32-byte aligned.
    std::vector<unsigned char> input(size + 64), work(0x142800 + 32), out(outSize + 1, 0xCD);
    unsigned char* in = (unsigned char*) (((unsigned long) input.data() + 31) & ~31ul);
    unsigned char* w = (unsigned char*) (((unsigned long) work.data() + 31) & ~31ul);
    memcpy(in, data, size);
    if (Yz2DecodeSet((char*) in, w) != outSize) {
        return false;
    }
    Yz2DecodeExec(out.data());
    return re4::port::sha256(out.data(), outSize) == sha && out[outSize] == 0xCD;
}

static void testYz2()
{
    namespace f = re4::port::fixtures;
    bool ok = true;
    // Output digests from port/tests/yz2_fixtures.json (tools/motion/yz2.py).
    CHECK(decodeFixture(f::literals, sizeof(f::literals), f::literalsOutputBytes,
                        "40aff2e9d2d8922e47afd4648e6967497158785fbd1da870e7110266bf944880"));
    CHECK(decodeFixture(f::matches, sizeof(f::matches), f::matchesOutputBytes,
                        "06f469c97c14e84c74853bb96aa79305eb4f6635291bf1202c4fdadb82706204"));
    CHECK(decodeFixture(f::adaptive, sizeof(f::adaptive), f::adaptiveOutputBytes,
                        "9b4b7f1dbab3c2b32e8761be77968d129e9859f5b38c08c524e4850bf2ee228b"));
    report("yz2", ok);
}

// --- task scheduler and VI ----------------------------------------------------

// The game's scheduler (src/game/scheduler.cpp) and heap set-up, in libre4_main.
struct TaskFunc {  // port/whole/include/re4_task_func.h: one pointer
    void* p;
};
struct TASK;
void SystemMemInit();
void TaskSchedulerInit();
struct HEAP_TBL {  // include/main_mem.h
    int handle;
    void* start;
    void* end;
    unsigned char status;
    unsigned char pad_D[3];
};
extern HEAP_TBL Heap[13];
TASK* TaskExec(int level, TaskFunc func, void* arg);
TASK* iTaskExec(TaskFunc func);
void TaskScheduler();
void iTaskScheduler();
void TaskSleep(int frames);
void TaskExit();
void iTaskExit();
unsigned char TaskStatus(int level);

extern "C" {
void OSInit(void);
typedef void (*VIRetraceCallback)(unsigned);
VIRetraceCallback VISetPostRetraceCallback(VIRetraceCallback cb);
void VIInit(void);
void VIWaitForRetrace(void);
unsigned VIGetRetraceCount(void);
int re4probe_valid_ptr(int onThread);  // tests/game_probe.cpp
}

namespace {

char gTrace[128];
int gTraceLen;
unsigned gLastRetrace;
int gRetraceCalls;

void trace(char c)
{
    if (gTraceLen < (int) sizeof(gTrace) - 1) {
        gTrace[gTraceLen++] = c;
    }
}

void taskA(int)
{
    for (;;) {
        trace('A');
        TaskSleep(1);
    }
}

void taskB(int)
{
    for (int i = 0; i < 3; i++) {
        trace('B');
        TaskSleep(2);
    }
    TaskExit();
}

void taskIsr(int)
{
    trace('C');
    iTaskExit();
}

void onRetrace(unsigned count)
{
    gLastRetrace = count;
    gRetraceCalls++;
}

int gValidPtrOnThread = -1;
unsigned long gHeapEnd;

// /proc/self/maps: the mapping holding `a` ([*lo, *hi), its protection in prot[5]); false when none
bool findMapping(unsigned long a, unsigned long* lo, unsigned long* hi, char* prot)
{
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) {
        return false;
    }
    char line[512];
    bool found = false;
    while (!found && fgets(line, sizeof(line), f)) {
        unsigned long b = 0, e = 0;
        char pr[8] = {};
        if (sscanf(line, "%lx-%lx %4s", &b, &e, pr) == 3 && a >= b && a < e) {
            *lo = b;
            *hi = e;
            memcpy(prot, pr, 5);
            found = true;
        }
    }
    fclose(f);
    return found;
}

// re4_valid_port_ptr on this OS thread's stack: the stack counts, its guard pages (PROT_NONE, the
// same mapping) do not (reports of 08.11.2026: a model pointer into a guard page passed the state
// bridge's check, SIGSEGV SEGV_ACCERR). Bits: 1 the stack refused, 2 the low guard taken, 4 the
// high guard taken; 8 no guard found next to the stack (nothing to check)
int gStackGuardCheck = -1;

int stackGuardCheck()
{
    volatile int local = 0;
    unsigned long a = (unsigned long) &local, lo = 0, hi = 0, glo = 0, ghi = 0;
    char prot[5] = {}, gprot[5] = {};
    int bits = re4_valid_port_ptr((const void*) &local) ? 0 : 1;
    int guards = 0;
    if (findMapping(a, &lo, &hi, prot)) {
        if (findMapping(lo - 1, &glo, &ghi, gprot) && gprot[0] == '-') {
            guards++;
            bits |= re4_valid_port_ptr((const void*) (lo - 1)) ? 2 : 0;
        }
        if (findMapping(hi, &glo, &ghi, gprot) && gprot[0] == '-') {
            guards++;
            bits |= re4_valid_port_ptr((const void*) hi) ? 4 : 0;
        }
    }
    return bits | (guards == 0 ? 8 : 0);
}

int taskTestMain()
{
    gValidPtrOnThread = re4probe_valid_ptr(1);
    gStackGuardCheck = stackGuardCheck();
    OSInit();
    SystemMemInit();
    gHeapEnd = (unsigned long) Heap[0].end;
    TaskSchedulerInit();
    TaskExec(1, TaskFunc{(void*) taskA}, 0);
    TaskExec(3, TaskFunc{(void*) taskB}, 0);
    iTaskExec(TaskFunc{(void*) taskIsr});
    for (int frame = 0; frame < 8; frame++) {
        trace('|');
        TaskScheduler();
        iTaskScheduler();
    }
    // the video clock may have run since an earlier test (stream: SceSleep
    // outside a scenario task waits for retraces): catch up first, so the
    // three waits below see one retrace each
    VIWaitForRetrace();
    VISetPostRetraceCallback(onRetrace);
    unsigned before = VIGetRetraceCount();
    for (int i = 0; i < 3; i++) {
        VIWaitForRetrace();
    }
    return (int) (VIGetRetraceCount() - before);
}

}  // namespace

static void testTasks()
{
    bool ok = true;
    int retraces = re4_os_run(taskTestMain);
    // Task A sleeps one frame, B two frames and exits after its third turn,
    // the background (ISR) task runs once, in the frame it was started.
    CHECK(strcmp(gTrace, "|ABC|A|AB|A|AB|A|A|A") == 0);
    if (strcmp(gTrace, "|ABC|A|AB|A|AB|A|A|A") != 0) {
        re4_log("  trace: %s", gTrace);
    }
    CHECK(TaskStatus(3) == 0 && TaskStatus(1) != 0);
    // the game's heaps end where the runtime puts the FST (patch 0245 Heap_end_addr and re4_mem1_map.h
    // RE4_MEM1_HEAP_END: 0x826F4000 on ILP32 and LP64 since 1.1.0)
    CHECK(gHeapEnd == RE4_MEM1_FST_ADDR);
    if (gHeapEnd != RE4_MEM1_FST_ADDR) {
        re4_log("  heap end 0x%lx, FST at 0x%x", gHeapEnd, RE4_MEM1_FST_ADDR);
    }
    // VALID_PTR (patch 0037) on an OS thread's stack and outside one
    CHECK(gValidPtrOnThread == 0);
    CHECK(re4probe_valid_ptr(0) == 0);
    if (gValidPtrOnThread != 0) {
        re4_log("  VALID_PTR failures: 0x%x", gValidPtrOnThread);
    }
    // ... and not on its guard pages
    CHECK(gStackGuardCheck == 0);
    if (gStackGuardCheck != 0) {
        re4_log("  stack guard check: 0x%x", gStackGuardCheck);
    }
    CHECK(retraces == 3 && gRetraceCalls == 3 && gLastRetrace == VIGetRetraceCount());
    // hang search: every OS thread with the place it waits; task A sleeps in
    // TaskSleep (recorded when RE4_WAIT_TRACE=1, as whole_build.sh runs it)
    char path[] = "/tmp/re4-threads-XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    if (fd >= 0) {
        re4_os_dump_threads(fd);
        lseek(fd, 0, SEEK_SET);
        static char dump[32768];
        ssize_t n = read(fd, dump, sizeof(dump) - 1);
        dump[n > 0 ? n : 0] = 0;
        close(fd);
        unlink(path);
        const char* waitTrace = getenv("RE4_WAIT_TRACE");
        CHECK(strstr(dump, "OS thread") != 0);
        CHECK(!(waitTrace && *waitTrace == '1') || strstr(dump, "TaskSleep") != 0);
        if (waitTrace && *waitTrace == '1' && !strstr(dump, "TaskSleep")) {
            re4_log("  thread dump:\n%s", dump);
        }
    }
    report("tasks", ok);
}

// --- the game's DVD queue ------------------------------------------------------

extern "C" void OSInit(void);
void SystemMemInit();

struct DVD_READINFO {  // include/dvd.h; the name is part of the C++ symbols
    unsigned start_addr[2][32];
    unsigned read_size[2][32];
    unsigned mram_readsize;
    unsigned aram_readsize;
};
struct cDvd {  // the members used here (include/dvd.h); the object is the game's
    void Init();
    void Watcher();
    int ReadCheck(int id, DVD_READINFO* info);
};
extern cDvd Dvd;
int DvdReadN(const char* name, void* dst, int a, int b, int c, int mode, const char* file, int line);

namespace {

std::string gQueueDir;
bool gQueueOk;
int gFastFrames, gTitleFrames, gPacedFrames;

// An asynchronous read through the queue as the game's frame runs it (the
// watcher starts the read task, the scheduler runs it): the frames until it is in.
int readFrames(const char* name)
{
    int req = DvdReadN(name, 0, 0, 0, 0, 0x8000 | 0x4, __FILE__, __LINE__);
    if (req < 0) {
        return -1;
    }
    DVD_READINFO info;
    for (int frame = 1; frame <= 100; frame++) {
        Dvd.Watcher();
        TaskScheduler();
        iTaskScheduler();
        if (Dvd.ReadCheck(req, &info) == 1) {
            return frame;
        }
    }
    return 1000;
}

int dvdQueueMain()
{
    bool ok = true;
    OSInit();
    SystemMemInit();
    Dvd.Init();
    // mode: 0x8000 part table at the file start, 0x4 destination from the
    // current heap, 0x1 synchronous (as the boot code reads its tables)
    int req = DvdReadN("hdr.dat", 0, 0, 0, 0, 0x8000 | 0x4 | 0x1, __FILE__, __LINE__);
    DVD_READINFO info;
    memset(&info, 0, sizeof(info));
    CHECK(req >= 0 && Dvd.ReadCheck(req, &info) == 1);
    const unsigned char* a = (const unsigned char*) (unsigned long) info.start_addr[0][0];
    const unsigned char* b = (const unsigned char*) (unsigned long) info.start_addr[0][1];
    CHECK(info.read_size[0][0] == 0x40 && info.read_size[0][1] == 0x20 && info.mram_readsize == 0x60);
    CHECK(re4_in_mem1(a) && b == a + 0x40);
    bool data = re4_in_mem1(a);
    for (int i = 0; data && i < 0x40; i++) {
        data = a[i] == (unsigned char) (0xA0 + i);
    }
    for (int i = 0; data && i < 0x20; i++) {
        data = b[i] == (unsigned char) (0x10 + i);
    }
    CHECK(data);
    // the start without the frame pace (patch 0085, runtime/dvd.cpp): a read
    // at the start is in within the frame, the first title.dat ends the
    // start, after it one step a frame as in the original
    TaskSchedulerInit();
    gFastFrames = readFrames("hdr.dat");
    gTitleFrames = readFrames("ss/eng/title.dat");
    gPacedFrames = readFrames("hdr.dat");
    CHECK(gFastFrames == 1 && gTitleFrames == 1 && gPacedFrames >= 8 && gPacedFrames < 100);
    // a part table of zeros (a damaged file of the device; patch 0113): read again, then the read ends
    // with an error instead of walking past the table for ever
    int zeroReq = DvdReadN("zero.dat", 0, 0, 0, 0, 0x8000 | 0x4, __FILE__, __LINE__);
    int zeroResult = 0, zeroFrames = 0;
    for (int frame = 1; zeroReq >= 0 && frame <= 100 && zeroResult == 0; frame++) {
        Dvd.Watcher();
        TaskScheduler();
        iTaskScheduler();
        zeroResult = Dvd.ReadCheck(zeroReq, &info);
        zeroFrames = frame;
    }
    CHECK(zeroReq >= 0 && zeroResult < 0 && zeroFrames < 100);
    gQueueOk = ok;
    return 0;
}

}  // namespace

extern "C" const char* re4_core_disc_problem(void);  // runtime/dvd.cpp

static void testDvdQueue()
{
    bool ok = true;
    char tmpl[] = "/tmp/re4-dvdq-test-XXXXXX";
    const char* root = mkdtemp(tmpl);
    CHECK(root != 0);
    if (!root) {
        report("dvdq", false);
        return;
    }
    gQueueDir = root;
    // hdr.dat: 0x400-byte part table (entry 0 unused, two MRAM parts, end),
    // then the parts; every table field a big-endian word as on the disc.
    std::vector<unsigned char> file(0x460, 0);
    unsigned char* t = &file[0];
    putBe32(t + 0x20 + 0x00, 0);       // part 1: TRANS_MRAM
    putBe32(t + 0x20 + 0x04, 0x40);    // size
    putBe32(t + 0x20 + 0x0C, 0x400);   // offset in the file
    putBe32(t + 0x40 + 0x00, 0);       // part 2: TRANS_MRAM
    putBe32(t + 0x40 + 0x04, 0x20);
    putBe32(t + 0x40 + 0x0C, 0x440);
    putBe32(t + 0x60, 0xFFFFFFFF);     // TRANS_EOF
    for (int i = 0; i < 0x40; i++) {
        file[0x400 + i] = (unsigned char) (0xA0 + i);
    }
    for (int i = 0; i < 0x20; i++) {
        file[0x440 + i] = (unsigned char) (0x10 + i);
    }
    std::vector<FstEntry> fst = {{true, "ss", 0, 4}, {true, "eng", 1, 4},
                                 {false, "title.dat", 0x2000, (unsigned) file.size()},
                                 {false, "hdr.dat", 0x1000, (unsigned) file.size()},
                                 {false, "zero.dat", 0x3000, (unsigned) file.size()}};
    std::vector<unsigned char> f = buildFst(fst);
    unsigned char boot[0x40] = "G4BE08";
    CHECK(makeDirs(gQueueDir + "/disc0/sys") && makeDirs(gQueueDir + "/disc0/files"));
    CHECK(writeFile(gQueueDir + "/disc0/sys/fst.bin", f.data(), f.size()));
    CHECK(writeFile(gQueueDir + "/disc0/sys/boot.bin", boot, sizeof(boot)));
    CHECK(writeFile(gQueueDir + "/disc0/files/hdr.dat", file.data(), file.size()));
    std::vector<unsigned char> zeros(file.size(), 0);
    CHECK(writeFile(gQueueDir + "/disc0/files/zero.dat", zeros.data(), zeros.size()));
    CHECK(makeDirs(gQueueDir + "/disc0/files/ss/eng"));
    CHECK(writeFile(gQueueDir + "/disc0/files/ss/eng/title.dat", file.data(), file.size()));
    char saved[1024];
    snprintf(saved, sizeof(saved), "%s", re4_data_dir());
    re4_set_data_dir(root);
    re4_os_run(dvdQueueMain);
    re4_set_data_dir(saved);
    std::string cmd = "rm -rf '" + gQueueDir + "'";
    CHECK(system(cmd.c_str()) == 0);
    if (gFastFrames != 1 || gTitleFrames != 1 || gPacedFrames < 8) {
        re4_log("  reads at the start: %d and %d frames (title.dat), after it: %d", gFastFrames, gTitleFrames,
                gPacedFrames);
    }
    // the app learns which file it was and why (re4_core_disc_problem, the in-game message)
    const char* problem = re4_core_disc_problem();
    re4_log("  disc problem for the app: %s", problem);
    CHECK(strncmp(problem, "1\tzero.dat\t", 11) == 0 && strstr(problem, "zeros") != 0);
    report("dvdq", ok && gQueueOk);
}

// --- the sound driver's streams -------------------------------------------------

extern "C" int re4probe_stream_test(const char* name, int blocks, int mode, int* readyField, int* endField);

// The game's stream code (snd_str*.cpp, tests/stream_probe.cpp) plays two
// files of a synthetic disc to their end: one that fits the ARAM ring
// (2 blocks) and one that wraps it (11 blocks); then the long one is stopped
// while playing and while buffering. Before the interrupt
// rule of dvd.cpp/aram.cpp the first read left the stream busy for good and
// it never got ready (the radio call of r100 waited in SndStrPlayBlock).
static void testStream()
{
    bool ok = true;
    char tmpl[] = "/tmp/re4-stream-test-XXXXXX";
    const char* root = mkdtemp(tmpl);
    CHECK(root != 0);
    if (!root) {
        report("stream", false);
        return;
    }
    std::string base = root;
    const unsigned kShort = 2, kLong = 11;
    std::vector<unsigned char> data(kLong * 0x8000);
    for (unsigned i = 0; i < data.size(); i++) {
        data[i] = (unsigned char) (i * 7 + (i >> 15) * 13 + 3);
    }
    std::vector<FstEntry> fst = {{false, "short.str", 0x10000, kShort * 0x8000},
                                 {false, "long.str", 0x100000, kLong * 0x8000}};
    std::vector<unsigned char> f = buildFst(fst);
    unsigned char boot[0x40] = "G4BE08";
    CHECK(makeDirs(base + "/disc0/sys") && makeDirs(base + "/disc0/files"));
    CHECK(writeFile(base + "/disc0/sys/fst.bin", f.data(), f.size()));
    CHECK(writeFile(base + "/disc0/sys/boot.bin", boot, sizeof(boot)));
    CHECK(writeFile(base + "/disc0/files/short.str", data.data(), kShort * 0x8000));
    CHECK(writeFile(base + "/disc0/files/long.str", data.data(), data.size()));
    char saved[1024];
    snprintf(saved, sizeof(saved), "%s", re4_data_dir());
    re4_set_data_dir(root);
    struct {
        const char* file;
        unsigned blocks;
        int mode;
        const char* what;
    } runs[] = {{"short.str", kShort, 0, "short stream"},
                {"long.str", kLong, 0, "long stream"},
                {"long.str", kLong, 1, "stopped while playing"},
                {"long.str", kLong, 2, "stopped while buffering"},
                {"long.str", kLong, 3, "stopped and waited for like the radio screen"}};
    for (const auto& r : runs) {
        int ready = -1, end = -1;
        int failed = re4probe_stream_test(r.file, (int) r.blocks, r.mode, &ready, &end);
        re4_log("  %s: checks 0x%x, ready after %d fields, gone after %d", r.what, failed, ready, end);
        CHECK(failed == 0);
    }
    re4_set_data_dir(saved);
    std::string cmd = "rm -rf '" + base + "'";
    CHECK(system(cmd.c_str()) == 0);
    report("stream", ok);
}

// --- GX: the FIFO of the emulated graphics processor -------------------------------

extern "C" void re4_mod_try_again(void);  // runtime/mod_place.cpp
extern "C" int re4probe_gx_test(void* fifo, void* list);
extern "C" int re4probe_gx_frame_test(void* fifo, void* mem);
extern "C" int re4probe_gx_modplace_test(void* fifo, void* mem);
extern "C" void re4probe_gx_produce(void* fifo, void* xfb, int frames, int init);
extern "C" unsigned long long re4probe_gx_fingerprint(void* fifo, void* mem, void* xfb, int frames);
extern "C" int re4_gx_threads(int n);
extern "C" int re4probe_gx_keep(void* fifo, void* mem, void* xfb, unsigned* kept);
extern "C" int re4probe_gx_weld(void* fifo, void* mem, void* xfb, unsigned* share);
extern "C" int re4_gx_threads(int n);
extern "C" unsigned long long re4_gx_content_hash(const void* bytes, size_t n, unsigned long long seed);
extern "C" unsigned re4probe_gx_bench(void* fifo, void* mem, void* xfb, int frames);

// The SDK's GX library and the game's inline vertex functions feed the port's
// GX FIFO (runtime/gx_fifo.cpp, tests/gx_probe.cpp). The FIFO and the display
// list live in MEM1 as on the GameCube (the GP addresses memory physically).
static void testGx()
{
    bool ok = true;
    void* fifo = (void*) (unsigned long) 0x82800000u;
    void* list = (void*) (unsigned long) 0x82810000u;
    int failed = re4probe_gx_test(fifo, list);
    if (failed) {
        re4_log("  gx checks failed: 0x%x", failed);
    }
    CHECK(failed == 0);
    // G2: the decoder turns a synthetic frame into the expected chunk
    failed = re4probe_gx_frame_test(fifo, (void*) (unsigned long) 0x82820000u);
    if (failed) {
        re4_log("  gx frame checks failed: 0x%x", failed);
    }
    CHECK(failed == 0);
    // the queue between the game thread and a renderer thread: 60 frames
    // arrive in order (the first starts over), none dropped; a renderer that
    // stops taking chunks does not hold the game up for long (the queue is
    // dropped after a second), and the next chunk it takes starts over
    {
        void* xfb = (void*) (unsigned long) 0x82830000u;
        std::atomic<bool> stop(false);
        std::atomic<int> received(0), outOfOrder(0), resets(0);
        re4_core_gx_acquire();  // attach
        re4probe_gx_produce(fifo, xfb, 1, 1);  // the boundary where recording starts
        std::thread renderer([&] {
            unsigned last = 0;
            while (!stop.load() && received.load() < 60) {
                const Re4GxChunk* c = re4_core_gx_acquire();
                if (!c) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    continue;
                }
                if (last && c->sequence != last + 1) {
                    outOfOrder++;
                }
                if (c->flags & RE4_GX_CHUNK_RESET) {
                    resets++;
                }
                last = c->sequence;
                std::this_thread::sleep_for(std::chrono::milliseconds(2));  // a slow renderer
                re4_core_gx_release(c);
                received++;
            }
        });
        re4probe_gx_produce(fifo, xfb, 60, 0);
        renderer.join();
        CHECK(received.load() == 60 && outOfOrder.load() == 0 && resets.load() == 1);
        // nobody takes chunks now: the producer must not wait for ever
        auto t0 = std::chrono::steady_clock::now();
        re4probe_gx_produce(fifo, xfb, 12, 0);
        double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        CHECK(waited < 3.0);
        const Re4GxChunk* first = 0;
        for (int i = 0; i < 4 && !first; i++) {  // attach again; the next chunk starts over
            first = re4_core_gx_acquire();
            if (!first) {
                re4probe_gx_produce(fifo, xfb, 1, 0);
            }
        }
        CHECK(first && (first->flags & RE4_GX_CHUNK_RESET));
        if (first) {
            re4_core_gx_release(first);
        }
        re4_core_gx_detach();
        if (received.load() != 60 || outOfOrder.load() || resets.load() != 1 || waited >= 3.0) {
            re4_log("  gx queue: %d received, %d out of order, %d resets, %.2f s waited", received.load(),
                    outOfOrder.load(), resets.load(), waited);
        }
    }
    // the decoder's output for a randomised stream of every vertex format and
    // command (tests/gx_probe.cpp): the value of the decoder before its rewrite
    // for speed (16.10.2026, the same on i686 and armhf); a different value
    // means the chunks changed. 1.3.7: the content hash's new rounds gave the
    // textures other keys (until then 02524012c6419af2); the 24 chunks were
    // otherwise the same byte for byte, the 361 keys mapping one to one
    {
        void* mem = (void*) (unsigned long) 0x82900000u;
        void* xfb = (void*) (unsigned long) 0x82830000u;
        // the vertices on 3 more threads (the vertex jobs, gx_decode.cpp), or as RE4_GX_THREADS
        // says (0: on the core thread alone; whole_build.sh runs both): the same chunks byte for
        // byte. Once per process: the decoder keeps state from one run to the next (texture keys,
        // copy serials)
        const char* threads = getenv("RE4_GX_THREADS");
        const int workers = threads && *threads ? atoi(threads) : 3;
        re4_gx_threads(workers);
        auto t0 = std::chrono::steady_clock::now();
        unsigned long long hash = re4probe_gx_fingerprint((void*) (unsigned long) 0x82800000u, mem, xfb, 24);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (hash != 0x326ff090ec03225bull || getenv("RE4_GX_FINGERPRINT_PARTS")) {
            re4_log("  gx fingerprint: %016llx (expected 326ff090ec03225b), %.0f ms, %d vertex threads", hash, ms,
                    workers);
        }
        CHECK(hash == 0x326ff090ec03225bull);
        re4_gx_threads(-1);
    }
    // a marked chunk (re4_gx_mark: a hit on the player) starts over and carries the mark
    {
        void* fifo = (void*) (unsigned long) 0x82800000u;
        void* xfb = (void*) (unsigned long) 0x82830000u;
        re4_core_gx_acquire();  // attach
        re4probe_gx_produce(fifo, xfb, 2, 1);
        while (const Re4GxChunk* c = re4_core_gx_acquire()) {
            re4_core_gx_release(c);
        }
        re4_gx_mark();
        re4probe_gx_produce(fifo, xfb, 3, 0);
        unsigned flags[3] = {0, 0, 0};
        for (int i = 0; i < 3; i++) {
            if (const Re4GxChunk* c = re4_core_gx_acquire()) {
                flags[i] = c->flags | 0x100;
                re4_core_gx_release(c);
            }
        }
        // the chunk recorded when marked, then one that starts over, then a usual one
        CHECK((flags[0] & 0x100) && (flags[0] & RE4_GX_CHUNK_MARK) && !(flags[0] & RE4_GX_CHUNK_RESET));
        CHECK((flags[1] & 0x100) && (flags[1] & RE4_GX_CHUNK_RESET) && !(flags[1] & RE4_GX_CHUNK_MARK));
        CHECK((flags[2] & 0x100) && !(flags[2] & (RE4_GX_CHUNK_MARK | RE4_GX_CHUNK_RESET)));
        if (!(flags[0] & RE4_GX_CHUNK_MARK) || !(flags[1] & RE4_GX_CHUNK_RESET)) {
            re4_log("  gx mark: chunk flags %x %x %x", flags[0], flags[1], flags[2]);
        }
        re4_core_gx_detach();
    }
    // a menu screen of the game (re4_gx_still, runtime/picture.cpp): the chunks closed while it is
    // open carry RE4_GX_CHUNK_STILL (the app's 60 FPS leaves out the pictures between them)
    {
        void* fifo = (void*) (unsigned long) 0x82800000u;
        void* xfb = (void*) (unsigned long) 0x82830000u;
        re4_core_gx_acquire();  // attach
        re4probe_gx_produce(fifo, xfb, 2, 0);
        while (const Re4GxChunk* c = re4_core_gx_acquire()) {
            re4_core_gx_release(c);
        }
        // one frame at a time, taking what is queued after each (4 slots: a renderer that takes
        // none for a second loses the queue)
        unsigned still = 0, chunks = 0, last = 0;
        for (int i = 0; i < 4; i++) {
            re4_gx_still(i < 2);
            re4probe_gx_produce(fifo, xfb, 1, 0);
            while (const Re4GxChunk* c = re4_core_gx_acquire()) {
                chunks++;
                still += (c->flags & RE4_GX_CHUNK_STILL) ? 1 : 0;
                last = c->flags;
                re4_core_gx_release(c);
            }
        }
        re4_gx_still(0);
        CHECK(still == 2 && chunks >= 3 && !(last & RE4_GX_CHUNK_STILL));
        if (still != 2 || chunks < 3 || (last & RE4_GX_CHUNK_STILL)) {
            re4_log("  gx still: %u of %u chunks marked, the last 0x%x", still, chunks, last);
        }
        re4_core_gx_detach();
    }
    // a texture and a palette in the mods' place reach the chunk with their data (patch 0920)
    {
        const int failed = re4probe_gx_modplace_test((void*) (unsigned long) 0x82800000u,
                                                     (void*) (unsigned long) 0x82830000u);
        if (failed) {
            re4_log("  gx mods' place checks failed: 0x%x", failed);
        }
        CHECK(failed == 0);
    }
    // the decoder's content hash (the keys of textures, palettes and display lists, 1.3.7): random bytes of
    // every length 0..200, each as it is and with each single bit changed, 161 001 inputs: every one a value
    // of its own. The rounds before 1.3.7 gave 751 values twice (a change undone by a second one 16 bytes later)
    {
        std::vector<unsigned long long> values;
        values.reserve(161001);
        unsigned state = 0x12345678u;
        unsigned char bytes[200];
        for (int len = 0; len <= 200; len++) {
            for (int i = 0; i < len; i++) {
                state ^= state << 13;
                state ^= state >> 17;
                state ^= state << 5;
                bytes[i] = (unsigned char) state;
            }
            values.push_back(re4_gx_content_hash(bytes, (size_t) len, 0));
            for (int bit = 0; bit < len * 8; bit++) {
                bytes[bit >> 3] ^= (unsigned char) (1u << (bit & 7));
                values.push_back(re4_gx_content_hash(bytes, (size_t) len, 0));
                bytes[bit >> 3] ^= (unsigned char) (1u << (bit & 7));
            }
        }
        const size_t inputs = values.size();
        std::sort(values.begin(), values.end());
        values.erase(std::unique(values.begin(), values.end()), values.end());
        const size_t twice = inputs - values.size();
        if (twice || inputs != 161001) {
            re4_log("  gx content hash: %u inputs, %u values taken twice", (unsigned) inputs, (unsigned) twice);
        }
        CHECK(twice == 0 && inputs == 161001);
    }
    // RE4_GX_BENCH=N: the decoder's time for N village-like frames (120 000 vertices each)
    if (const char* bench = getenv("RE4_GX_BENCH")) {
        unsigned us = re4probe_gx_bench((void*) (unsigned long) 0x82800000u, (void*) (unsigned long) 0x82900000u,
                                        (void*) (unsigned long) 0x82830000u, atoi(bench) > 0 ? atoi(bench) : 10);
        re4_log("  gx bench: %.2f ms per frame of 120000 vertices", us / 1000.0);
    }
    unsigned kept = 0;
    re4_gx_threads(2);
    const int differs = re4probe_gx_keep((void*) (unsigned long) 0x82800000u, (void*) (unsigned long) 0x82900000u,
                                         (void*) (unsigned long) 0x82830000u, &kept);
    re4_log("  gx kept vertices: %u of %u copied, %s (%d)", kept, 40u * 12u * 300u, differs ? "WRONG" : "the same", differs);
    // (26.12.2026) the corners of a model's triangle list that are the same vertex, drawn once
    unsigned share = 100;
    const int welded = re4probe_gx_weld((void*) (unsigned long) 0x82800000u, (void*) (unsigned long) 0x82900000u,
                                        (void*) (unsigned long) 0x82A00000u, &share);
    re4_log("test: a model's triangles with shared vertices: %s (%d), %u %% of the vertices left", welded ? "different" : "the same",
            welded, share);
    re4_gx_threads(-1);
    ok = ok && !differs && kept > 40000u && !welded && share < 50u;
    report("gx", ok);
}

// --- matrix math ----------------------------------------------------------------

typedef float TMtx[3][4];
struct TVec {
    float x, y, z;
};
extern "C" {
void PSMTXIdentity(TMtx m);
void PSMTXRotRad(TMtx m, char axis, float rad);
void PSMTXTrans(TMtx m, float x, float y, float z);
void PSMTXConcat(const TMtx a, const TMtx b, TMtx ab);
game_u32 PSMTXInverse(const TMtx src, TMtx inv);
void PSMTXMultVec(const TMtx m, const TVec* src, TVec* dst);
void PSMTXReorder(const TMtx src, float dest[4][3]);
void PSMTXROMultVecArray(const float m[4][3], const TVec* src, TVec* dst, game_u32 count);
void PSVECNormalize(const TVec* src, TVec* dst);
float PSVECDotProduct(const TVec* a, const TVec* b);
void PSVECCrossProduct(const TVec* a, const TVec* b, TVec* axb);
}

static bool near(float a, float b)
{
    return a - b < 1e-5f && b - a < 1e-5f;
}

// --- C versions of the Gekko asm (patches 0020-0024) -------------------------

float SQRTF(float x);
float SINF(float x);
float COSF(float x);
float LIMIT_ANGLE(float x);
void CalcSk1_x(void* dst, void* src, game_u32 n);
void CalcSk1_x2(void* dst, void* src, game_u32 n);
void setupGQR6(game_u32 v);
extern "C" {
float re4probe_fabsf(float x);
void re4probe_routine(unsigned char out[4]);
int re4probe_byte_views(void);
const char* re4probe_file(void);
unsigned re4probe_poly_attr(unsigned status);
int re4probe_camera_double_delete(void);
unsigned re4probe_cast_u8(float f);
int re4probe_cast_s16(float f);
int re4probe_debug_mode(int set);
void re4probe_stale_list(int set);
int re4probe_light05(void);
int re4probe_luis_damage(void);
int re4probe_route_far(void);
void re4probe_enemy_log(void);
int re4probe_em_at_flags(void);
void re4probe_death_log(void);
int re4probe_arc(void);
int re4probe_arc_table(void);
int re4probe_partner_damage(void);
int re4probe_case_free_place(void);
int re4probe_quick_weapon_parts(void);
int re4probe_stack_combine(void);
int re4probe_berserker(char* out, int size);
int re4probe_menu_touch(void);
int re4probe_coop_row(void);
const char* re4probe_menu_touch_tail(void);
int re4probe_letterbox(void);
int re4probe_picture_still(void);
int re4probe_knife_swipe(void);
int re4probe_free_move(void);
int re4probe_quick_slots(void);
int re4probe_lock_on(void);
int re4probe_parry(void);
int re4probe_wardrobe(void);
int re4probe_melee(const char* file);
int re4probe_finish(const char* file);
int re4probe_finish_cam(const char* dir);
void re4_mod_finish_path_set(const char* path);
int re4_finish_probe(int i);
void re4_finish_reset(void);
int re4_finish_root_test(void);
int re4_knife_combo_count(void);
int re4_box_strike_motion(void);
int re4_box_kick_motion(void);
void* re4_csaw_motion(int i);
int re4_move_count(void);
int re4_move_set_test(void);
int re4_move_clips(void);
int re4_react_count(void);
int re4_gait_probe(void);  // runtime/react.cpp
int re4_crawl_probe(const char* bones, const char* out);  // runtime/crawl.cpp
int re4_remake_leon_test(const char* path, int* bones, int* verts, int* tris, int* tex, float* height);
int re4_react_zone_count(int zone);
void re4_ganado_attack(void* em, int kind, void** m0, void** m1, int* flag, int* frame);
void re4_react_set(int v);
void re4_mod_salvador_path_set(const char* path);
int re4_dodge_twice_probe(void);
int re4_salvador_damage_probe(void);
int re4_mod_preload_all(const char* when);
int re4_weapon_sound_preload(void);
int re4_salvador_probe(void);
void re4_mod_items_path_set(const char* path);
int re4_mod_items_probe(int row, int* item, int* kind);
unsigned short* re4_backpack_text(int no, int type, int count, int lang);
int re4_fists_count(void);
int re4_fists_slot_row(int slot);
int re4_fists_counter_row(void);
int re4_plays_test(void);  // runtime/cheats.cpp
int re4_hunk_test(void);   // runtime/melee.cpp
int re4_music_calm_test(void);  // runtime/music.cpp
int re4_krauser_timer_test(void);  // runtime/krauser_timer.cpp
int re4_challenge_test(void);  // runtime/challenge.cpp
int re4_challenge_foes_test(void);  // runtime/challenge_foes.cpp
int re4_dogs_test(void);
int re4_fists_armed_count(void);
int re4_move_shotgun_clips(int check);
void re4_bullet_time(int* every, float* plSpeed);
int re4_bullet_test(int* every, float* plSpeed);
int re4_weapon_step_test(int every);
float re4_bullet_share(void);
void re4_mod_fists_path_set(const char* path);
void re4_mod_react_path_set(const char* path);
void re4_mod_move_path_set(const char* path);
int re4_move_start_test(void);
int re4_carry_room_test(void);
void* re4_move_dodge(int k, unsigned* last, unsigned* cancel, unsigned* safe);
int re4_lie_probe(const char* skeleton);  // runtime/lying.cpp
void* re4_fists_clip(const char* name, unsigned* last, unsigned* safe, unsigned* cancel);
void* re4_move_tmp_aim(int weapon, int k, void* mot);
int re4_move_tmp_shouldered(void);
void re4_move_set(int on);
int re4_move_crouch_clips(void);
int re4_move_grenade_clips(void);
int re4_move_reload_mags(void);
void re4_mag_place(const float gun[3][4], const float* seat, const unsigned char* row, float out[3][4]);
void re4_mod_melee_path_set(const char* path);
int re4probe_qte_touch(void);
int re4probe_qte_level(void);
int re4probe_qte_auto(void);
int re4probe_struggle(void);  // (1.4.0)
int re4probe_cheat_extras(void);
int re4probe_potato(void);
int re4probe_handcannon(void);
int re4probe_merchant_ammo(void);
int re4probe_gyro_boat(void);
int re4probe_aim_knife(void);
int re4probe_snd_bank(void);
int re4probe_frame_sections(void);
int re4probe_path_entry(void);
int re4_log_tail(char* out, int size);
void re4_view_fog_at(float f, int dense, int farMode, float farDensity, int type, float farRatio, float* start,
                     float* end, float* farPlane);
float re4_view_fog_reach(int type, float start, float end, float density);
}

static unsigned bitsOf(float f)
{
    unsigned u;
    memcpy(&u, &f, sizeof u);
    return u;
}

static float floatOf(unsigned u)
{
    float f;
    memcpy(&f, &u, sizeof f);
    return f;
}

// x, SINF(x), COSF(x), LIMIT_ANGLE(x) as f32 bits. Computed by an exact
// oracle (Python fractions: every ps_muls/fsubs/fadds rounded once to single,
// every ps_madd fused, as on Gekko), independent of the C code under test.
static const unsigned kTrig[][4] = {
    {0x00000000, 0x00000000, 0x3F80011F, 0x00000000},
    {0x3F000000, 0x3EF57765, 0x3F60B4FF, 0x3F000000},
    {0xBF000000, 0xBEF57747, 0x3F60A971, 0xBF000000},
    {0x3F800000, 0x3F576AC6, 0x3F0A772E, 0x3F800000},
    {0xBF800000, 0xBF576AAA, 0x3F0A5153, 0xBF800000},
    {0x3FC90FDB, 0x3F80011F, 0xB89D63A0, 0x3FC90FDB},
    {0xBFC90FDB, 0xBF800009, 0x00000000, 0xBFC90FDB},
    {0x40000000, 0x3F68D169, 0xBED510F2, 0x40000000},
    {0x40400000, 0x3E123DCD, 0xBF7D7049, 0x40400000},
    {0x40490FDB, 0xB89D63A0, 0xBF800009, 0xC0490FDB},
    {0xC0490FDB, 0xB89D63A0, 0xBF800009, 0xC0490FDB},
    {0x404CCCCD, 0xBD6F41D6, 0xBF7F904F, 0xC04552E9},
    {0xC04CCCCD, 0x3D77F588, 0xBF7F9058, 0x404552E9},
    {0x40800000, 0xBF41BE73, 0xBF275532, 0xC0121FB6},
    {0x40C90FDB, 0x00000000, 0x3F80011F, 0x00000000},
    {0x40F00000, 0x3F70212A, 0x3EB1F83E, 0x3F9BC094},
    {0xC0F00000, 0xBF7020CA, 0x3EB17A50, 0xBF9BC094},
    {0x41200000, 0xBF0B4548, 0xBF56CD6F, 0xC0243F6C},
    {0xC1440000, 0x3E9F4B29, 0x3F735275, 0x3EA1FB60},
    {0x42C80000, 0xBF01A1B9, 0x3F5CC0BA, 0xBF07EDF0},
    {0x3A83126F, 0x3A831278, 0x3F80011C, 0x3A83126F},
    {0xC0300000, 0xBEC36897, 0xBF6C9F1C, 0xC0300000},
    {0x3AA3D70A, 0x3AA3D714, 0x3F800119, 0x3AA3D70A},
    {0x41F80000, 0xBECEDE51, 0x3F6A2CCD, 0xBED4F4A0},
};

static bool testGekkoMath()
{
    bool ok = true;
    // fabsf (math_sub.h inline, compiled as game code): sign bit only
    CHECK(bitsOf(re4probe_fabsf(-2.5f)) == bitsOf(2.5f) && bitsOf(re4probe_fabsf(-0.0f)) == 0);
    CHECK(re4probe_fabsf(3.0f) == 3.0f);
    // SQRTF: 0 up to 0.00001, then the square root
    CHECK(SQRTF(0.0f) == 0.0f && SQRTF(0.00001f) == 0.0f && SQRTF(-4.0f) == 0.0f);
    CHECK(SQRTF(16.0f) == 4.0f && SQRTF(2.0f) == sqrtf(2.0f) && SQRTF(12345.678f) == sqrtf(12345.678f));
    int mismatches = 0;
    for (const auto& row : kTrig) {
        float x = floatOf(row[0]);
        unsigned s = bitsOf(SINF(x)), c = bitsOf(COSF(x)), l = bitsOf(LIMIT_ANGLE(x));
        if (s != row[1] || c != row[2] || l != row[3]) {
            if (mismatches++ < 4) {
                re4_log("  trig x=%08x: SINF %08x (want %08x) COSF %08x (want %08x) LIMIT_ANGLE %08x (want %08x)",
                        row[0], s, row[1], c, row[2], l, row[3]);
            }
        }
    }
    CHECK(mismatches == 0);
    // accuracy of the original series (about 0.0026 at most) and the range
    float worst = 0;
    for (int k = -2000; k <= 2000; k++) {
        float x = k * 0.00157f;
        float e1 = fabsf(SINF(x) - sinf(x)), e2 = fabsf(COSF(x) - cosf(x));
        worst = e1 > worst ? e1 : worst;
        worst = e2 > worst ? e2 : worst;
        float w = LIMIT_ANGLE(x * 7.0f);
        CHECK(w >= -3.1415927f && w < 3.1415927f);
    }
    CHECK(worst < 0.003f);
    // a NaN angle comes back (the GameCube loop would never end)
    float nan = floatOf(0x7FC00000);
    CHECK(LIMIT_ANGLE(nan) != LIMIT_ANGLE(nan));
    // quantised loads and stores (GQR2 u8, GQR5 s16)
    unsigned char u8v = 200;
    short s16v = -1234, out = 0;
    CHECK(re4_psq_l_u8(&u8v) == 200.0f && re4_psq_l_s16(&s16v) == -1234.0f);
    re4_psq_st_s16(-4.75f, &out);
    CHECK(out == -4);  // truncation towards zero
    re4_psq_st_s16(40000.0f, &out);
    CHECK(out == 32767);
    re4_psq_st_s16(-40000.0f, &out);
    CHECK(out == -32768);
    re4_psq_st_s16(nan, &out);
    CHECK(out == 0);
    // (1.3.6, patch 0283) the skinning's stores: to the nearest, halves away from zero, clamped first
    CHECK(re4_quantize_round(-4.75f, -32768.0f, 32767.0f) == -5 && re4_quantize_round(4.49f, -32768.0f, 32767.0f) == 4);
    CHECK(re4_quantize_round(6.5f, -128.0f, 127.0f) == 7 && re4_quantize_round(-8.5f, -128.0f, 127.0f) == -9);
    CHECK(re4_quantize_round(127.4f, -128.0f, 127.0f) == 127 && re4_quantize_round(-200.0f, -128.0f, 127.0f) == -128);
    CHECK(re4_quantize_round(nan, -128.0f, 127.0f) == 0);
    CHECK(re4_gqr_scale(0x32) == -14 && re4_gqr_scale(0x20) == -32 && re4_gqr_scale(5) == 5);
    return ok;
}

// CalcSk1_x / CalcSk1_x2 (trans.cpp, patch 0021): palette ROMtx in the locked
// cache, GQR6 scales, fused multiply-adds, clamp and truncate (since 1.3.6, patch 0283: round to the nearest).
static bool testSkinning()
{
    bool ok = true;
    float* lc = (float*) re4_locked_cache;
    // matrix 0: scale 1.5 and translation (10, -20, 0.5); matrix 1: swap x/y
    TMtx a = {{1.5f, 0, 0, 10}, {0, 1.5f, 0, -20}, {0, 0, 1.5f, 0.5f}};
    TMtx b = {{0, 1, 0, 0}, {1, 0, 0, 0}, {0, 0, 1, 0}};
    PSMTXReorder(a, (float(*)[3]) (lc + 0));
    PSMTXReorder(b, (float(*)[3]) (lc + 12));
    // positions: s16 x/y/z + index, shift 2 (GQR6 = shift << 24 | shift << 8 | 0x70007)
    short src[4 * 4] = {
        4, -8, 3, 0,             // (1, -2, 0.75) * 1.5 + t = (11.5, -23, 1.625) -> *4: 46, -92, 6.5 -> 7
        -3, 100, -7, 0,          // (-0.75, 25, -1.75) -> (8.875, 17.5, -2.125) -> 35.5, 70, -8.5 -> 36, 70, -9
                                 // (truncated as the GameCube until 1.3.6: 6; 35, -8)
        32000, -32000, 0, 0,     // (8000, -8000) * 1.5 + t -> 48040, -48080 -> clamp
        12, 34, 56, 1,           // matrix 1: (3, 8.5, 14) -> (8.5, 3, 14) -> 34, 12, 56
    };
    short dst[4 * 3 + 1];
    memset(dst, 0x55, sizeof dst);
    game_u32 shift = 2;
    setupGQR6((shift << 24) | (shift << 8) | 0x00070007);
    CalcSk1_x(dst, src, 4);
    const short want[12] = {46, -92, 7, 36, 70, -9, 32767, -32768, 2, 34, 12, 56};
    for (int i = 0; i < 12; i++) {
        if (dst[i] != want[i]) {
            re4_log("  CalcSk1_x[%d] = %d, want %d", i, dst[i], want[i]);
            ok = false;
        }
    }
    CHECK(dst[12] == 0x5555);  // nothing written past the last vertex
    // normals: s8 x/y/z + u8 index, GQR6 0x20062006 (load * 2^32, store * 2^-32:
    // the translation vanishes next to the scaled normal)
    signed char nsrc[2 * 4] = {64, -64, 10, 0, 100, 20, -128, 1};
    signed char ndst[2 * 3];
    setupGQR6(0x20062006);
    CalcSk1_x2(ndst, nsrc, 2);
    // matrix 0: 1.5 * (64, -64, 10) = (96, -96, 15); matrix 1: (20, 100, -128)
    CHECK(ndst[0] == 96 && ndst[1] == -96 && ndst[2] == 15);
    CHECK(ndst[3] == 20 && ndst[4] == 100 && ndst[5] == -128);
    // n == 0 writes nothing (the hardware loop would run 2^32 times)
    ndst[0] = 7;
    CalcSk1_x2(ndst, nsrc, 0);
    CHECK(ndst[0] == 7);
    return ok;
}

// What exists only inside game units (tests/game_probe.cpp).
static bool testGameProbe()
{
    bool ok = true;
    unsigned char r[4];
    re4probe_routine(r);
    CHECK(r[0] == 1 && r[1] == 0x2E && r[2] == 3 && r[3] == 4);  // EmRoutineSetW, patch 0023
    // collision attributes: fence 0x20 must not read as "up" 0x200000 (patch 0041)
    // a special camera deleted twice keeps a usable vtable pointer (patch 0046)
    CHECK(re4probe_camera_double_delete() == 0);
    CHECK(re4probe_poly_attr(0x00100020u) == 0x00100020u);
    CHECK(re4probe_poly_attr(0x00400000u) == 0x00400000u);
    // float to u8 / s16 clamps like the GameCube's quantised store
    CHECK(re4probe_cast_u8(300.0f) == 255 && re4probe_cast_u8(-4.3f) == 0 && re4probe_cast_u8(252.7f) == 252);
    CHECK(re4probe_cast_s16(70000.0f) == 32767 && re4probe_cast_s16(-70000.0f) == -32768 &&
          re4probe_cast_s16(-4.3f) == -4);
    int views = re4probe_byte_views();
    if (views != 0) {
        re4_log("  byte views failed: mask 0x%x", views);
    }
    CHECK(views == 0);
    // __FILE__ fits DVD_REQ_WORK::reqfile (0x30 bytes) whatever the build path
    const char* f = re4probe_file();
    CHECK(strlen(f) < 0x30 && strcmp(f, "port/whole/tests/game_probe.cpp") == 0);
    CHECK(strlen(__FILE__) < 0x30);
    return ok;
}

static void testMath()
{
    bool ok = true;
    TMtx rot, trans, m, inv, id;
    PSMTXRotRad(rot, 'y', 3.14159265f / 2);
    PSMTXTrans(trans, 10, 20, 30);
    PSMTXConcat(trans, rot, m);  // rotate, then translate
    TVec x = {1, 0, 0}, r;
    PSMTXMultVec(m, &x, &r);
    CHECK(near(r.x, 10) && near(r.y, 20) && near(r.z, 29));  // +x turns to -z about y
    CHECK(PSMTXInverse(m, inv) == 1);
    PSMTXConcat(m, inv, id);
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++) {
            CHECK(near(id[i][j], i == j ? 1.0f : 0.0f));
        }
    }
    float ro[4][3];
    PSMTXReorder(m, ro);
    TVec v[2] = {{1, 2, 3}, {-4, 5, 0.5f}}, a[2], b;
    PSMTXROMultVecArray(ro, v, a, 2);
    for (int i = 0; i < 2; i++) {
        PSMTXMultVec(m, &v[i], &b);
        CHECK(near(a[i].x, b.x) && near(a[i].y, b.y) && near(a[i].z, b.z));
    }
    TVec n, y = {0, 3, 4}, c;
    PSVECNormalize(&y, &n);
    CHECK(near(n.y, 0.6f) && near(n.z, 0.8f));
    TVec e1 = {1, 0, 0}, e2 = {0, 1, 0};
    PSVECCrossProduct(&e1, &e2, &c);
    CHECK(near(c.z, 1) && near(PSVECDotProduct(&e1, &e2), 0));
    ok = testGekkoMath() && ok;
    ok = testSkinning() && ok;
    ok = testGameProbe() && ok;
    report("math", ok);
}

// --- state trace and coverage log ------------------------------------------------

extern "C" int re4_state_trace_open(const char* path);
extern "C" void re4_state_trace_reconfigure(void);
struct TestPadStatus {  // dolphin/pad.h PADStatus
    unsigned short button;
    signed char stickX, stickY, substickX, substickY;
    unsigned char triggerL, triggerR, analogA, analogB;
    signed char err;
};
extern "C" game_u32 PADRead(TestPadStatus* status);
extern "C" int PADInit(void);
void* GetDataExt(void* arc, const char* tag, int no);

static void testTrace()
{
    bool ok = true;
    char path[] = "/tmp/re4-trace-test-XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    if (fd >= 0) {
        close(fd);
    }
    CHECK(re4_state_trace_open(path) == 1);
    TestPadStatus pads[4];
    PADRead(pads);
    PADRead(pads);
    re4_state_trace_open(0);
    FILE* f = fopen(path, "r");
    char line[4096] = "";
    int lines = 0;
    while (f && fgets(line, sizeof(line), f)) {
        lines++;
        CHECK(strncmp(line, "{\"frame\":", 9) == 0 && strstr(line, "\"Rno0\":") && strstr(line, "\"room\":\"0x") &&
              strstr(line, "\"em\":[") && line[strlen(line) - 2] == '}');
    }
    if (f) {
        fclose(f);
    }
    CHECK(lines == 2);
    unlink(path);
    // after a soft reset (step 0 again) the trace leaves the managers alone, and in a room it
    // walks an alive list only through works of the manager's own array: two works, then a
    // next pointer into reused memory (PC check 18.10.2026, crash at the title's demo movie)
    f = fopen(path, "w");
    if (f) {
        fclose(f);
    }
    CHECK(re4_state_trace_open(path) == 1);
    PADRead(pads);
    re4probe_stale_list(1);
    PADRead(pads);
    re4probe_stale_list(0);
    re4_state_trace_open(0);
    f = fopen(path, "r");
    lines = 0;
    while (f && fgets(line, sizeof(line), f)) {
        lines++;
        const char* works = strstr(line, "\"n\":[");
        if (strstr(line, "\"Rno0\":0,")) {
            CHECK(works == 0 && !strstr(line, "\"plr\":") && !strstr(line, "\"evt\":") && !strstr(line, "\"pl\":") &&
                  strstr(line, "\"em\":[]"));
        } else {
            CHECK(strstr(line, "\"Rno0\":3,") && works && strncmp(works + 5, "2,", 2) == 0);
        }
    }
    if (f) {
        fclose(f);
    }
    CHECK(lines == 2);
    unlink(path);
    // the test script ends on request (run control: RE4_PAD_UNTIL_ROOM)
    setenv("RE4_PAD_SCRIPT", "A@0-100000/1", 1);
    PADInit();
    PADRead(pads);
    CHECK(pads[0].button == 0x0100 && pads[1].err == -1);
    re4_pad_script_stop();
    PADRead(pads);
    CHECK(pads[0].button == 0);
    unsetenv("RE4_PAD_SCRIPT");
    // then the room script, its frames counted from the stop; the main stick
    setenv("RE4_PAD_SCRIPT", "A@0-100000/1", 1);
    setenv("RE4_PAD_ROOM_SCRIPT", "START@2 STICKUP+B@0-10/1", 1);
    re4_pad_script_stop();  // nothing runs: no new script parsed yet
    PADInit();
    PADRead(pads);
    CHECK(pads[0].button == 0x0100 && pads[0].stickY == 0);
    re4_pad_script_stop();
    PADRead(pads);
    CHECK(pads[0].button == 0x0200 && pads[0].stickY == 100 && pads[0].stickX == 0);
    PADRead(pads);
    PADRead(pads);
    CHECK(pads[0].button == (0x1000 | 0x0200) && pads[0].stickY == 100);
    // once the player is free (state_trace.cpp), the free script replaces the
    // rest of the room script, its frames counted from then
    setenv("RE4_PAD_FREE_SCRIPT", "STICKLEFT@1-3/1", 1);
    re4_pad_script_free();
    PADRead(pads);
    CHECK(pads[0].button == 0 && pads[0].stickX == 0 && pads[0].stickY == 0);
    PADRead(pads);
    CHECK(pads[0].button == 0 && pads[0].stickX == -100 && pads[0].stickY == 0);
    unsetenv("RE4_PAD_FREE_SCRIPT");
    unsetenv("RE4_PAD_SCRIPT");
    unsetenv("RE4_PAD_ROOM_SCRIPT");
    re4_pad_script_stop();
    PADRead(pads);
    PADRead(pads);
    PADRead(pads);
    CHECK(pads[0].button == 0 && pads[0].stickY == 0 && pads[0].stickX == 0);
    // RE4_DEBUG_HUD=0 clears the debug page, except while the debug start menu
    // is open (patch 0043): its lines are debug text; its PAGE line may change it
    int savedPage = re4probe_debug_mode(-1);
    setenv("RE4_DEBUG_HUD", "0", 1);
    re4_state_trace_reconfigure();
    re4probe_debug_mode(3);
    PADRead(pads);
    CHECK(re4probe_debug_mode(-1) == 0 && !re4_title_room_menu_open());
    CHECK(re4_title_room_menu(1) == 1 && re4_title_room_menu_open() == 1);
    PADRead(pads);
    CHECK(re4probe_debug_mode(-1) == 1);
    re4probe_debug_mode(5);
    PADRead(pads);
    CHECK(re4probe_debug_mode(-1) == 5);
    CHECK(re4_title_room_menu(0) == 0);
    PADRead(pads);
    CHECK(re4probe_debug_mode(-1) == 0 && !re4_title_room_menu_open());
    unsetenv("RE4_DEBUG_HUD");
    re4_state_trace_open(0);  // the trace off again
    re4_state_trace_reconfigure();
    re4probe_debug_mode(savedPage);
    // GetDataExt on a host-order archive: one entry "CNS", one "SMD"
    unsigned arc[8] = {2, 0, 0, 0, 0x18, 0x1C, 0, 0};
    memcpy(&arc[6], "CNS\0SMD\0", 8);
    CHECK(GetDataExt(arc, "SMD", 0) == (char*) arc + 0x1C && GetDataExt(arc, "LIT", 0) == 0);
    report("trace", ok);
}

// The retrace clock locked to the display (vi.cpp, M9): the arithmetic, then
// a vsync thread at 60.0 Hz whose grid lies 8 ms after the retraces: the
// retraces must move to just after its vsyncs.
long long gVsyncT0;
std::atomic<bool> gVsyncRun;
const long long kP60 = 1000000000LL / 60;

static long long monoNs()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long) ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static long long gRetraceAt[90];

int vsyncTestMain()
{
    VIInit();
    VIWaitForRetrace();
    long long r0 = monoNs();
    gVsyncT0 = r0 + 8000000;
    gVsyncRun = true;
    std::thread vsync([] {
        for (int k = 0; gVsyncRun; k++) {
            long long at = gVsyncT0 + k * kP60;
            struct timespec ts = {(time_t) (at / 1000000000LL), (long) (at % 1000000000LL)};
            clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, 0);
            re4_vi_vsync(at);  // the frame time, as the Choreographer reports it
        }
    });
    for (int i = 0; i < 90; i++) {
        VIWaitForRetrace();
        gRetraceAt[i] = monoNs();
    }
    gVsyncRun = false;
    vsync.join();
    return 0;
}

static void testVsync()
{
    bool ok = true;
    const long long ntsc = 1000000000LL * 1001 / 60000, now = 5000000000LL;
    CHECK(re4_vi_locked_field(now, now - 1000000, kP60) == kP60);           // 60 Hz
    CHECK(re4_vi_locked_field(now, now - 1000000, ntsc) == ntsc);           // 59.94 Hz
    CHECK(re4_vi_locked_field(now, now - 1000000, kP60 / 2) == kP60 / 2 * 2);  // 120 Hz: two vsyncs
    // 90 Hz: two fields three vsyncs, a field of one and a half (0.99.9); the measured 89.4 Hz too
    CHECK(re4_vi_locked_field(now, now - 1000000, 1000000000LL / 90) == 1000000000LL / 90 * 3 / 2);
    CHECK(re4_vi_locked_field(now, now - 1000000, 11185682) == 11185682LL * 3 / 2);
    CHECK(re4_vi_locked_field(now, now - 1000000, 1000000000LL * 10 / 605) == 1000000000LL * 10 / 605);  // 60.5 Hz
    CHECK(re4_vi_locked_field(now, now - 1000000, 1000000000LL * 10 / 610) == 0);  // 61 Hz: 1.8 % off
    CHECK(re4_vi_locked_field(now, now - 1000000, 1000000000LL / 144) == 0);  // 144 Hz: own clock
    CHECK(re4_vi_locked_field(now, now - 1000000, 1000000000LL / 75) == 0);   // 75 Hz
    CHECK(re4_vi_locked_field(now, now - 1000000, 1000000000LL / 50) == 0);   // 50 Hz
    CHECK(re4_vi_locked_field(now, now - 300000000, kP60) == 0);              // stale
    CHECK(re4_vi_locked_field(now, 0, kP60) == 0);
    // the phase walks to 1 ms after the vsync, in small steps
    long long next = 9000000;
    for (int i = 0; i < 120; i++) {
        long long moved = re4_vi_lock_phase(next, kP60, 0, kP60);
        CHECK(moved - next <= kP60 / 50 && next - moved <= kP60 / 50);
        next = moved + kP60;
    }
    long long phase = next % kP60;
    CHECK(phase > 900000 && phase < 1100000);
    if (!ok) {
        re4_log("  vsync: phase %lld ns after 120 fields", phase);
    }
    // 90 Hz: the retraces walk onto the grid of half a vsync, 1 ms after it, every second one 1 ms after a vsync
    {
        const long long p90 = 1000000000LL / 90, f90 = p90 * 3 / 2;
        long long r = 4000000;
        int onVsync = 0;
        for (int i = 0; i < 240; i++) {
            long long moved = re4_vi_lock_phase(r, f90, 0, p90);
            CHECK(moved - r <= f90 / 50 && r - moved <= f90 / 50);
            if (i >= 200 && moved % p90 > 800000 && moved % p90 < 1200000) {
                onVsync++;
            }
            r = moved + f90;
        }
        long long half = (r - f90) % (p90 / 2);
        CHECK(half > 800000 && half < 1200000);
        CHECK(onVsync >= 19 && onVsync <= 21);
        if (!ok) {
            re4_log("  vsync 90 Hz: phase %lld ns on the half grid, %d of 40 just after a vsync", half, onVsync);
        }
    }
    // the real clock
    re4_os_run(vsyncTestMain);
    int near = 0;
    long long sum = 0;
    for (int i = 60; i < 90; i++) {
        long long ph = ((gRetraceAt[i] - gVsyncT0) % kP60 + kP60) % kP60;
        sum += ph;
        near += ph < 3500000;
    }
    CHECK(near >= 24);
    if (near < 24) {
        re4_log("  vsync: %d of 30 retraces within 3.5 ms after a vsync (mean phase %.1f ms)", near,
                sum / 30 / 1e6);
    }
    report("vsync", ok);
}

// Write watchpoints (runtime/watch.cpp, diagnosis on 64 bit): three writes to a watched word,
// one to its neighbour; where the kernel refuses breakpoints the test says so and passes.
extern "C" void re4_watch_write(const void* address, const char* label, const char* quiet);
extern "C" int re4_watch_hits(void);
static volatile unsigned gWatched[2];

__attribute__((noinline)) static void watchStore(int i, unsigned v)
{
    gWatched[i] = v;
}

static void testWatch()
{
    bool ok = true;
    re4_watch_write((const void*) &gWatched[1], "the runtime test's word", "");
    if (re4_watch_hits() < 0) {
        re4_log("  watch: no hardware breakpoints here (the kernel refused)");
        report("watch", ok);
        return;
    }
    const int before = re4_watch_hits();
    watchStore(1, 5);
    watchStore(1, 7);
    watchStore(0, 1);
    watchStore(1, 9);
    const int hits = re4_watch_hits() - before;
    CHECK(hits == 3);
    if (hits != 3) {
        re4_log("  watch: %d hits for 3 writes", hits);
    }
    report("watch", ok);
}

// Light type 5 over a room light record's work bytes in GameCube form (game_probe.cpp): plays the
// path the record names (needs MEM1, mapped since the tasks test)
static void testLight()
{
    bool ok = true;
    int r = re4probe_light05();
    CHECK(r == 100);
    if (r != 100) {
        re4_log("  light05: DispCol.r %d (path 1: 100, path 0: 200, -1: no path data)", r);
    }
    report("light", ok);
}

// An enemy grabs Luis (pl_sub SetSubDamage, patch 0087, game_probe.cpp): his routine 4 function
// and F_KARAMI land on his own members (on LP64 the original's cSubChar view missed them)
static void testPartner()
{
    bool ok = true;
    int r = re4probe_luis_damage();
    CHECK(r == 0);
    if (r != 0) {
        re4_log("  partner: faults 0x%x (1 m_pFunc, 2 F_KARAMI, 4 routine, 8 catcher, 0x10 analysis)", r);
    }
    report("partner", ok);
}

// A Ganado looks for its way from or to a position far outside the room (route_ck getNearPoint,
// patch 0088, game_probe.cpp): no route point instead of a read through stack garbage
static void testRoute()
{
    bool ok = true;
    int r = re4probe_route_far();
    CHECK(r == 0);
    if (r != 0) {
        re4_log("  route: faults 0x%x (1 near point, 2 far mode 1, 4 far mode 0)", r);
    }
    report("route", ok);
}

// Patch 0115 (game_probe.cpp re4probe_em_at_flags): a Ganado in the air is pushed out of a door,
// and every body keeps its whole collision flag (the 0.91.0 test: Leon walked through doors)
static void testEmAtFlags()
{
    int r = re4probe_em_at_flags();
    if (r != 0) {
        re4_log("  em at flags: faults 0x%x (1/4/32 not pushed, 2/8/16 flag changed)", r);
    }
    report("em at flags", r == 0);
}

// The error log's enemy and menu lines (state_trace.cpp, game_probe.cpp re4probe_enemy_log): a
// Ganado appears, is hit on the head, changes its routine, loses its head, is hidden, jumps, holds
// back and follows again (tester report 22.10.2026) and goes, a weapon work flies as dynamite and explodes (no hit lines for it); the C stick moves a
// sub screen's cursor
static void testEnemyLog()
{
    bool ok = true;
    re4probe_enemy_log();
    static char tail[24 * 130];
    re4_log_tail(tail, sizeof tail);
    const char* want[] = {
        "em: + s1 0x1a/3 list 5 set 0x24 f 0x00020000 hp 300 at (100 0 200) in r209",
        "em: hit s1 0x1a/3 hp 300 -> 100 part 5 wep 0x10 r 2/4/0/0 flg 0x00004000",
        "em: s1 r 2/9/0/0",
        "em: + s0 0x42/0 list 0 set 0x00 f 0x00000000 hp 0 at (0 0 0) in r209",
        "em: s0 dynamite thrown by s1 at (120 1500 210)",
        "em: s1 head lost",
        "em: s0 dynamite exploded at (900 0 210)",
        "em: s1 hidden",
        "em: s1 jumps (100 0 200) -> (5000 0 200)",
        "em: s1 at the dynamite post (list 5)",
        "em: s1 lights a dynamite stick (1 so far)",
        "em: s1 stays back (Stay): 6.0 m from Leon, 7.5 m on the route, 0 Ganados nearer",
        "em: s1 follows again after 4.0 s (r 1/16)",
        "em: - s1 0x1a/3 hp 100 r 1/16/0/0 at (5000 0 200) after 130 frames",
        "pad: menu frame 1008 rep 0x00100000 stick (0 0) c (12 0)",
    };
    for (const char* w : want) {
        if (!strstr(tail, w)) {
            ok = false;
            re4_log("  enemylog: missing \"%s\"", w);
        }
    }
    if (strstr(tail, "em: hit s0")) {
        ok = false;
        re4_log("  enemylog: a hit line for the dynamite");
    }
    report("enemylog", ok);
}

// Leon's side of a death in the error log (state_trace.cpp playerLog, game_probe.cpp
// re4probe_death_log): the room starts running, the death demo with the scene areas hit,
// Leon's position not a number, the continue; an enemy at NaN (tester report 22.10.2026, r21d)
static void testDeathLog()
{
    bool ok = true;
    re4probe_death_log();
    static char tail[24 * 160];
    re4_log_tail(tail, sizeof tail);
    const char* want[] = {
        "room: r21d runs (frame 2001), Leon at (100 0 200) facing 0.50, life 1200/1200, weapon 0x02",
        "die: r21d after 2 frames, life 1200, Leon at (100 0 200); scene areas hit: 0x05 0x13",
        "die: area 0x05 id 0 on 1 trg 1: floor 0 height 2000, (0 0) (1000 0) (1000 1000) (0 1000), for 1",
        "pl: Leon's position is not a number in r21d (frame 2004, 3 frames after the room started)",
        "room: r21d runs (frame 2006), Leon at (100 0 200) facing 0.50, life 1200/1200, weapon 0x02, game_mode 0, game_country 0, continue after a death",
        "em: + s1 0x2d/0 list 0 set 0x00 f 0x00000000 hp 100 at (0 0 0) in r21d",
        "em: s1 position is not a number, last at (0 0 0)",
    };
    // (the tail keeps 119 characters of a line, log.cpp kTailWidth: the room line with game_mode and
    // game_country is longer, its end is compared no further)
    for (const char* w : want) {
        const std::string kept(w, std::min<size_t>(strlen(w), 119));
        if (!strstr(tail, kept.c_str())) {
            ok = false;
            re4_log("  deathlog: missing \"%s\"", w);
        }
    }
    report("deathlog", ok);
}

// The insects' wall step with the port's vector functions stays a number (re4_acosf, game_probe.cpp
// re4probe_arc: the bits name what failed)
static void testArc()
{
    int bad = re4probe_arc();
    if (bad) {
        re4_log("  arc: failed checks 0x%x", bad);
    }
    report("arc", bad == 0);
}

// An archive index past the table reads its word as the GameCube does (patch 0134, game_probe.cpp
// re4probe_arc_table: the bits name what failed), and the log names it
static void testArcTable()
{
    bool ok = true;
    int bad = re4probe_arc_table();
    if (bad) {
        re4_log("  arctable: failed checks 0x%x", bad);
        ok = false;
    }
    static char tail[24 * 160];
    re4_log_tail(tail, sizeof tail);
    if (!strstr(tail, "(2 entries) read at index 0x6, past its table: word 0x46435600 as on the GameCube")) {
        re4_log("  arctable: the log line is missing");
        ok = false;
    }
    report("arctable", ok);
}

// The subtitle table of a movie header (patch 0136, runtime/movie_status.cpp): a pack, then the
// private stream 0xBF with the tags as the European opening.sfd has them; one entry on channel 3,
// none on channel 2 (English), none in a header without the table
extern "C" int re4_movie_subtitles(const void* head, int size, int channel);

static int putTag(unsigned char* b, int at, const char* name, const char* value, int len)
{
    memset(b + at, 0, 8);
    memcpy(b + at, name, strlen(name));
    snprintf((char*) b + at + 8, 8, "%07x", len);
    if (value) {
        memcpy(b + at + 16, value, len);
    }
    return at + 16 + (value ? len : 0);
}

static void testMovieSubtitles()
{
    static unsigned char head[0x400];
    unsigned char t[0x200];
    memset(head, 0, sizeof head);
    memset(t, 0, sizeof t);
    // tags from the inside out: TIMEDAT, CHDAT, USRINFS, CRITAGS
    unsigned char td[0x60];
    int n = putTag(td, 0, "INTIME", "1000\0", 5);
    n = putTag(td, n, "DURTIME", "500\0", 4);
    n = putTag(td, n, "CONTENT", "7\0", 2);
    unsigned char ch[0x100];
    int c = putTag(ch, 0, "CHNO", "3\0", 2);
    c = putTag(ch, c, "TUNIT", "29970\0", 6);
    c = putTag(ch, c, "TIMEDAT", 0, n);
    memcpy(ch + c, td, n);
    c += n;
    unsigned char ui[0x180];
    int u = putTag(ui, 0, "TYPE", "SUBTITLE\0", 9);
    u = putTag(ui, u, "CHDAT", 0, c);
    memcpy(ui + u, ch, c);
    u += c;
    int k = putTag(t, 0, "CRITAGS", 0, u + 16);
    k = putTag(t, k, "USRINFS", 0, u);
    memcpy(t + k, ui, u);
    k += u;
    k = putTag(t, k, "CRITAGE", "", 0);
    // MPEG-1 pack (12 bytes), then the PES packet of stream 0xBF
    const unsigned char pack[12] = {0, 0, 1, 0xBA, 0x21, 0, 1, 0, 1, 0x80, 0, 1};
    memcpy(head, pack, 12);
    head[12] = 0;
    head[13] = 0;
    head[14] = 1;
    head[15] = 0xBF;
    head[16] = (unsigned char) (k >> 8);
    head[17] = (unsigned char) k;
    memcpy(head + 18, t, k);
    bool ok = re4_movie_subtitles(head, sizeof head, 3) == 1 && re4_movie_subtitles(head, sizeof head, 2) == 0;
    head[15] = 0xBE;  // the same bytes as padding: no table
    ok = ok && re4_movie_subtitles(head, sizeof head, 3) == 0;
    report("moviesubtitles", ok);
}

// Berserker (patch 0255, game_probe.cpp): the hits until death on Professional and Berserker through the game's own
// LifeDownSet2
static void testBerserker()
{
    char line[512] = "";
    const int bad = re4probe_berserker(line, sizeof line);
    re4_log("runtime-test berserker hits: %s (failed bits 0x%x)", line, bad);
    report("berserker", bad == 0);
}

extern "C" void re4_melee_kick_test(int frames, float* contact, int* free, int* all);
// (26.12.2026, patch 1048) the packs' kicks: about a second in all, the blow on the clip's contact
static void testKickPace()
{
    bool ok = true;
    for (int frames = 41; frames <= 51; frames += 5) {
        float contact = 0.0f;
        int free = 0, all = 0;
        re4_melee_kick_test(frames, &contact, &free, &all);
        re4_log("runtime-test kick pace: %d frames of clip in %d, the blow on clip frame %.1f, another key from %d", frames, all, (double) contact, free);
        ok = ok && all <= 34 && contact >= 15.0f && contact <= 18.0f && free > 14 && free <= 25;
    }
    report("kick pace", ok);
}

// (26.12.2026) In the bullet time only the others are slow: Leon keeps his full pace (no device connected here)
static void testBulletTime()
{
    int every = 0, usual = 0;
    float leon = 0.0f, slow = 0.0f;
    const int together = re4_bullet_test(&every, &leon);
    re4_bullet_time(&usual, &slow);  // outside it the game's own slow mode, as the disc has it
    re4_log("runtime-test bullet time: the others every %d. frame, Leon at %.0f %%, connected %d; outside it %d / %.1f", every,
            (double) (leon * 100.0f), together, usual, (double) slow);
    report("dodge key twice", re4_dodge_twice_probe() == 0);
    report("bullet time", together == 0 && every >= 2 && leon == 1.0f && usual == 3 && slow == 0.6f && re4_bullet_share() == 1.0f);
}

extern "C" int re4_title_scene_units_test(void);
extern "C" int re4_hud_ring_test(const char* folder);
extern "C" void re4_hud_ring_try(const char* file);
extern "C" int re4_title_menu_test(void);
extern "C" int re4_options_test(void);
extern "C" int re4_card_list_test(int draw);
extern "C" int re4_title_scene_test(int which);
extern "C" int re4probe_title_scene(void* fifo, void* xfb, int which, int* quads, unsigned* unknown);
// The title menu's night scene (patch 1047): its file, and its pictures as the graphics chip reads them.
// RE4_TITLE_SCENE_DUMP=DIR: also as chunks for port/android-decomp/tools/gx_chunk_render.cpp
static void testTitleScene()
{
    bool ok = true;
    for (int i = 0; i < 4; i++) {
        int quads = 0;
        unsigned unknown = 0;
        const int bad = re4probe_title_scene((void*) (unsigned long) 0x82800000u, (void*) (unsigned long) 0x82820000u, i, &quads, &unknown);
        re4_log("runtime-test titlescene: picture %d of %d quads, %u unknown commands, failed bits 0x%x", i, quads, unknown, bad);
        ok = ok && bad == 0;
    }
    const int ring = re4_hud_ring_test("/tmp");
    int ringQuads = 0;
    unsigned ringUnknown = 0;
    re4_title_scene_test(-1);
    re4_hud_ring_try("/tmp/hud-ring-try.dat");
    const int drawn = re4probe_title_scene((void*) (unsigned long) 0x82800000u, (void*) (unsigned long) 0x82820000u, 24, &ringQuads, &ringUnknown);
    re4_title_scene_test(-1);
    re4_hud_ring_try(0);
    re4_log("runtime-test life ring: failed bits 0x%x; its picture of %d quads, %u unknown commands, failed bits 0x%x", ring, ringQuads, ringUnknown, drawn);
    report("life ring", ring == 0 && (drawn & ~1) == 0 && ringUnknown == 0 && ringQuads > 500);
    const int units = re4_title_scene_units_test();
    re4_log("runtime-test titlescene: the title's units, failed bits 0x%x", units);
    report("titlescene", ok && units == 0);
    const int menu = re4_title_menu_test();
    re4_log("runtime-test titlemenu: failed bits 0x%x", menu);
    report("titlemenu", menu == 0);
    for (int i = 10; i < 24; i++) {  // the options' five screens, the question over the game, the card screen's glass and its list
        int quads = 0;
        unsigned unknown = 0;
        if (i == 16 || i == 20 || i == 23) {
            re4_title_scene_test(-1);  // (the saved games' pictures)
        }
        const int bad = re4probe_title_scene((void*) (unsigned long) 0x82800000u, (void*) (unsigned long) 0x82820000u, i, &quads, &unknown);
        re4_log("runtime-test options: picture %d of %d quads, %u unknown commands, failed bits 0x%x", i, quads, unknown, bad);
        ok = ok && (bad & ~1) == 0 && quads > 15;
    }
    re4_title_scene_test(-1);
    const int options = re4_options_test();
    re4_log("runtime-test options: failed bits 0x%x", options);
    report("options", ok && options == 0);
    const int saved = re4_card_list_test(0);
    re4_log("runtime-test saved games: failed bits 0x%x", saved);
    report("saved games", saved == 0);
}

extern "C" const char* re4_core_net_codes(const char* peer);
// The title's row for two players (patch 1046) and what the app asks for (core_api.cpp "coop:...")
static void testCoopRow()
{
    const char* a = re4_core_net_codes("coop:on");
    int bad = strcmp(a, "+1") == 0 ? 0 : 0x1000;
    bad |= re4probe_coop_row();
    if (strcmp(re4_core_net_codes("coop:asked"), "+1") != 0) bad |= 0x2000;
    if (strcmp(re4_core_net_codes("coop:asked"), "+0") != 0) bad |= 0x4000;
    if (bad) re4_log("runtime-test cooprow: failed bits 0x%x", bad);
    report("cooprow", bad == 0);
}

// Ashley's damage handler on the bulldozer gets Ashley (patch 0098, game_probe.cpp)
static void testPartnerDamage()
{
    report("partnerdmg", re4probe_partner_damage() == 0);
}

// Quick weapon switch (1.2.1; game_probe.cpp re4probe_quick_weapon_parts): the weapon it arms keeps its stock or scope
static void testQuickWeaponParts()
{
    const int bad = re4probe_quick_weapon_parts();
    if (bad) {
        re4_log("  quickparts: failed checks 0x%x", bad);
    }
    report("quickparts", bad == 0);
}

// Items without a place in the case get the first free one (patch 0100, game_probe.cpp): the moves
// in the log, the places in the items
static void testCaseFreePlace()
{
    bool ok = true;
    int bad = re4probe_case_free_place();
    if (bad) {
        re4_log("  casefree: failed checks 0x%x", bad);
        ok = false;
    }
    static char tail[24 * 160];
    re4_log_tail(tail, sizeof tail);
    const char* want[] = {
        "case: item 0x2a had no place at (2 1) turn 0 in the case; moved to (11 1) turn 0 in the case",
        "case: item 0x04 had no place at (40 2) turn 0 in the case; moved to (17 0) turn 0 in the case",
    };
    for (const char* w : want) {
        if (!strstr(tail, w)) {
            ok = false;
            re4_log("  casefree: missing \"%s\"", w);
        }
    }
    report("casefree", ok);
}

// The cheat "Stack items" in the case (1.1.3, patch 0257; game_probe.cpp re4probe_stack_combine): herbs mixed from
// stacks (the mix into a free place, a full case: not mixed), a single herb as the game, stacks above the limit;
// 1.1.5 (patch 0260): two slots of one mix stack, green + green still mixes, the Combine offer
static void testStackCombine()
{
    int bad = re4probe_stack_combine();
    if (bad) {
        re4_log("  stack combine: failed checks 0x%x", bad);
    }
    report("stack-combine", bad == 0);
}

// Taps in the attache case (runtime/menu_touch.cpp, patch 0106; game_probe.cpp
// re4probe_menu_touch): cursor, A on the piece under it, the command menu, its question
static void testMenuTouch()
{
    bool ok = true;
    int bad = re4probe_menu_touch();
    if (bad) {
        re4_log("  menutouch: failed checks 0x%x", bad);
        ok = false;
    }
    // (the drag tests at its end log too: their own checks; the lines of the taps are the ones before them)
    const char* tail = re4probe_menu_touch_tail();
    const char* want[] = {
        "touch: case: cursor to (", ") in the case, item 0x05",
        "touch: case: A on item 0x05 at (",
        "touch: case: cursor to (0 5) in the case, item 0x00",
        "touch: command 1 of 3: A",
        "touch: command menu closed (a tap beside it)",
        "touch: question option 0: A",
        "touch: tab 2 (swipe to the next)",
        "touch: tab 1 (swipe to the one before)",
        "touch: tab 3 (swipe to the next)",
        "touch: tab 0 (swipe to the one before)",
        "touch: swipe to the one before: no tab there",
        "touch: swipe kept until the screen shows",
    };
    for (const char* w : want) {
        if (!strstr(tail, w)) {
            ok = false;
            re4_log("  menutouch: missing \"%s\"", w);
        }
    }
    report("menutouch", ok);
}

// The picture format "4:3 without bars" (patch 0105): when the letterbox stays away; and the menu
// screens without in-between pictures (runtime/picture.cpp re4_picture_still)
static void testLetterbox()
{
    const int bad = re4probe_letterbox() | re4probe_picture_still() << 8;
    if (bad) {
        re4_log("  letterbox: failed checks 0x%x", bad);
    }
    // the changes in the error log (runtime/picture.cpp)
    static char tail[24 * 160];
    re4_log_tail(tail, sizeof tail);
    const bool logged = strstr(tail, "picture: the game draws without its letterbox (r") &&
                        strstr(tail, "picture: the game draws with its letterbox (r");
    if (!logged) {
        re4_log("  letterbox: the changes are not in the log");
    }
    report("letterbox", bad == 0 && logged);
}

// The sound driver's request bank (patch 0107; game_probe.cpp re4probe_snd_bank): 256 slots, the
// count before an audio frame (state_trace.cpp)
static void testSndBank()
{
    const int bad = re4probe_snd_bank();
    if (bad) {
        re4_log("  sndbank: failed checks 0x%x", bad);
    }
    report("sndbank", bad == 0);
}

// The sections of a frame (patch 0108; state_trace.cpp, game_probe.cpp re4probe_frame_sections):
// one line after 600 frames in a room, with the averages
static void testFrameSections()
{
    re4probe_frame_sections();
    static char tail[16 * 160];
    re4_log_tail(tail, sizeof tail);
    // (the tail keeps 120 characters of a line)
    // (since 0.99.8 with the render time in the drawing, and play's own marks: r106)
    const bool ok = strstr(tail, "frame: 600 frames in r105: logic 2.0 ms, drawing 6.0 ms (render 1.0, models 5.0), "
                                 "rest 3.0 ms, frame end 1.0 ms") != 0 &&
                    strstr(tail, "frame: 600 frames in r106: logic 2.0 ms, drawing 6.0 ms (render 1.0, models 5.0), "
                                 "rest 3.0 ms, frame end 1.0 ms") != 0;
    if (!ok) {
        re4_log("  sections: the line is not in the log");
    }
    report("sections", ok);
}

// The jet ski's rail of r333 (PTH, formats_eff.cpp convertPathEntry; game_probe.cpp
// re4probe_path_entry): converted, the game's path functions read its length and points right
static void testPathEntry()
{
    const int bad = re4probe_path_entry();
    if (bad) {
        re4_log("  path entry: faults 0x%x", bad);
    }
    report("pathentry", bad == 0);
}

// The knife by a swipe (runtime/knife_swipe.cpp; game_probe.cpp re4probe_knife_swipe): L until the
// knife is out, L and A until it slashes, the swipe's tilt on the aim, a second swipe, the stops
static void testKnifeSwipe()
{
    bool ok = true;
    const int bad = re4probe_knife_swipe();
    if (bad) {
        re4_log("  knifeswipe: failed checks 0x%x", bad);
        ok = false;
    }
    static char tail[48 * 160];
    re4_log_tail(tail, sizeof tail);
    const char* want[] = {
        "knife: swipe ignored (a sub screen is open)",
        "knife: slash 1 by a swipe (tilt -1.00)",
        "knife: slash 2 by a swipe (tilt +0.20)",
        "knife: swipe slash stopped (the player left the knife)",
        "knife: swipe ignored (the player is busy)",
        "knife: swipe ignored (this character has no knife on L)",
        "knife: swipe slash stopped (the knife did not come out)",
    };
    for (const char* w : want) {
        if (!strstr(tail, w)) {
            ok = false;
            re4_log("  knifeswipe: missing \"%s\"", w);
        }
    }
    report("knifeswipe", ok);
}

extern "C" int re4_lie_cam_probe(void);  // runtime/lying.cpp
extern "C" int re4_scene_motion_probe(void);  // runtime/scene_motion.cpp

// "Free movement" and "Move while aiming" (runtime/free_move.cpp, patch 0900; game_probe.cpp re4probe_free_move):
// the stick seen from the camera, the camera by the C stick, the move while aiming, both off as the game
static void testFreeMove()
{
    const int bad = re4probe_free_move() | (re4_lie_cam_probe() ? 1 << 30 : 0) |
                    (re4_scene_motion_probe() ? 1 << 29 : 0);  // (and the camera while he lies, a room pack's moving scenery)
    if (bad) {
        re4_log("  freemove: failed checks 0x%x", bad);
    }
    report("freemove", bad == 0);
}

// "D-pad quick slots" (runtime/quick_slots.cpp; game_probe.cpp re4probe_quick_slots): the weapon a press picks,
// the D-pad's bits out of the keys in the field
static void testQuickSlots()
{
    const int bad = re4probe_quick_slots();
    if (bad) {
        re4_log("  quickslots: failed checks 0x%x", bad);
    }
    report("quickslots", bad == 0);
}

// A mod's sound for the D-pad quick slots (runtime/mod_sound.cpp): a 16 kHz mono WAV resampled to 32 kHz stereo,
// scaled by the effects volume, added to the AI's frames and done after its length; other WAVs left out.
static void wavFile(const std::string& path, unsigned format, unsigned channels, unsigned rate, unsigned bits,
                    const std::vector<short>& samples)
{
    std::vector<unsigned char> w(44 + samples.size() * 2);
    auto put32 = [&](size_t at, unsigned v) { for (int i = 0; i < 4; i++) w[at + i] = (unsigned char) (v >> (8 * i)); };
    auto put16 = [&](size_t at, unsigned v) { w[at] = (unsigned char) v; w[at + 1] = (unsigned char) (v >> 8); };
    memcpy(&w[0], "RIFF", 4);
    put32(4, (unsigned) w.size() - 8);
    memcpy(&w[8], "WAVEfmt ", 8);
    put32(16, 16);
    put16(20, format);
    put16(22, channels);
    put32(24, rate);
    put32(28, rate * channels * bits / 8);
    put16(32, channels * bits / 8);
    put16(34, bits);
    memcpy(&w[36], "data", 4);
    put32(40, (unsigned) samples.size() * 2);
    memcpy(&w[44], samples.data(), samples.size() * 2);
    writeFile(path, w.data(), w.size());
}

static void testModSound()
{
    bool ok = true;
    char tmpl[] = "/tmp/re4-sound-test-XXXXXX";
    const char* root = mkdtemp(tmpl);
    CHECK(root != 0);
    if (!root) {
        report("mod sound", false);
        return;
    }
    const std::string base = root;
    std::vector<short> mono(1600, 8000);  // 0.1 s at 16 kHz
    wavFile(base + "/a.wav", 1, 1, 16000, 16, mono);
    wavFile(base + "/float.wav", 3, 1, 16000, 16, mono);
    short lr[160 * 2];

    re4_mod_sound_path_set("");
    CHECK(re4_mod_sound_play(100) == 0);  // no pack's sound: nothing
    re4_mod_sound_path_set((base + "/float.wav").c_str());
    CHECK(re4_mod_sound_play(100) == 0);  // not 16-bit PCM
    re4_mod_sound_path_set((base + "/a.wav").c_str());
    CHECK(re4_mod_sound_play(0) == 0);    // effects at 0 %
    CHECK(re4_mod_sound_play(50) == 1);
    unsigned heard = 0;
    for (int block = 0; block < 40; block++) {
        for (int i = 0; i < 320; i++) {
            lr[i] = 100;
        }
        re4_mod_sound_mix(lr, 160);
        for (int i = 0; i < 160; i++) {
            if (lr[i * 2] != 100) {
                heard++;
                CHECK(lr[i * 2] == 100 + 4000 && lr[i * 2 + 1] == 100 + 4000);  // half of 8000 on both sides
            }
        }
    }
    CHECK(heard == 3200);  // 0.1 s at 32 kHz, then silent
    CHECK(re4_mod_sound_play(100) == 1);  // again from the start
    lr[0] = 32000;
    re4_mod_sound_mix(lr, 1);
    CHECK(lr[0] == 32767);  // clamped
    re4_mod_sound_path_set("");
    remove((base + "/a.wav").c_str());
    remove((base + "/float.wav").c_str());
    rmdir(root);
    report("mod sound", ok);
}

// A mod's weapon sounds (runtime/weapon_sound.cpp, patch 1010): the pack's table, the mixer, a stop, a weapon change,
// the TMP's fire, a damaged file; RE4_TEST_WEAPON_SOUNDS=<weapons.dat> reads a real pack's as well
static void put32(std::string& s, unsigned v)
{
    for (int i = 0; i < 4; i++) {
        s += (char) (v >> (8 * i));
    }
}

static void testWeaponSound()
{
    bool ok = true;
    char tmpl[] = "/tmp/re4-wsound-test-XXXXXX";
    const char* root = mkdtemp(tmpl);
    CHECK(root != 0);
    if (!root) {
        report("weapon sounds", false);
        return;
    }
    const std::string p = std::string(root) + "/weapons.dat";
    // two waves (0: mono 1000, 6400 frames; 1: stereo 2000 / -2000, 3200 frames), three sounds
    std::string f = "WSD1";
    put32(f, 2);
    put32(f, 3);
    const unsigned char keys[24] = {7, 0, 0, 0, 0, 1, 1, 0, 7, 0x20, 1, 0, 128, 0, 0, 0, 0, 0x14, 0, 0, 0, 1, 1, 0};
    f.append((const char*) keys, 24);
    const unsigned at = 12 + 24 + 24;
    put32(f, at);
    put32(f, 6400);
    put32(f, 1);
    put32(f, at + 12800);
    put32(f, 3200);
    put32(f, 2);
    std::vector<short> pcm(6400, 1000);
    for (int i = 0; i < 3200; i++) {
        pcm.push_back(2000);
        pcm.push_back(-2000);
    }
    f.append((const char*) pcm.data(), pcm.size() * 2);
    writeFile(p, f.data(), f.size());
    static short lr[160 * 2];
    auto mix = [&]() {
        memset(lr, 0, sizeof(lr));
        re4_weapon_sound_mix(lr, 160);
    };

    re4_weapon_sound_path_set("");
    CHECK(re4_weapon_sound_play(7, 0, 4096) == 0);  // no pack
    re4_weapon_sound_path_set(p.c_str());
    CHECK(re4_weapon_sound_play(7, 1, 4096) == 0);  // not in the pack: the game's own
    CHECK(re4_weapon_sound_play(2, 0, 4096) == 0);
    const unsigned shot = re4_weapon_sound_play(7, 0, 4096);
    const unsigned load = re4_weapon_sound_play(7, 0x20, 4096);  // its own gain a half
    CHECK(shot != 0 && load != 0 && shot != load);
    mix();
    CHECK(lr[0] == 2000 && lr[1] == 0);
    re4_weapon_sound_block_stop();  // a weapon change: the reload fades, the shot goes on
    for (int i = 0; i < 5; i++) {
        mix();
    }
    CHECK(lr[0] == 1000 && lr[1] == 1000);
    CHECK(re4_weapon_sound_stop(shot) == 1 && re4_weapon_sound_stop(5) == 0);  // 5: one of the driver's ids
    for (int i = 0; i < 5; i++) {
        mix();
    }
    CHECK(lr[0] == 0 && lr[1] == 0);
    re4_weapon_sound_play(0, 0x14, 2048);
    mix();
    CHECK(lr[0] == 500);
    for (int i = 0; i < 40; i++) {
        mix();
    }
    CHECK(lr[0] == 0);  // over by itself
    for (int i = 0; i < 40; i++) {
        re4_weapon_sound_play(7, 0, 4096);
        mix();
    }
    CHECK(lr[0] >= 5000 && lr[0] <= 8000);  // five at once, the others fading out
    // the whole pack is kept from the start (mod_preload.cpp): the file may be gone
    CHECK(re4_mod_preload_all("the test") == 0 && re4_weapon_sound_preload() == 1);
    remove(p.c_str());
    CHECK(re4_weapon_sound_play(7, 0, 4096) != 0 && re4_weapon_sound_play(0, 0x14, 4096) != 0);
    // one wave that cannot be read does not silence the others, and is there once it can be
    const std::string r = std::string(root) + "/late.dat";
    writeFile(r, f.data(), f.size());
    re4_weapon_sound_path_set(r.c_str());
    CHECK(re4_weapon_sound_play(7, 1, 4096) == 0);  // the tables alone
    writeFile(r, f.data(), at + 12800);
    CHECK(re4_weapon_sound_play(7, 0x20, 4096) == 0 && re4_weapon_sound_preload() == -1);
    CHECK(re4_weapon_sound_play(7, 0, 4096) != 0);
    writeFile(r, f.data(), f.size());
    CHECK(re4_weapon_sound_play(7, 0x20, 4096) != 0 && re4_weapon_sound_preload() == 1);
    remove(r.c_str());
    f[12 + 2] = 9;  // a sound of a wave that is not there
    const std::string q = std::string(root) + "/bad.dat";
    writeFile(q, f.data(), f.size());
    re4_weapon_sound_path_set(q.c_str());
    CHECK(re4_weapon_sound_play(7, 0, 4096) == 0);
    if (const char* real = getenv("RE4_TEST_WEAPON_SOUNDS")) {
        re4_weapon_sound_path_set(real);
        int found = 0;
        for (int b = 0; b < 64; b++) {
            for (int n = 0; n < 64; n++) {
                if (re4_weapon_sound_play(b, n, 4096)) {
                    found++;
                    int peak = 0;
                    for (int i = 0; i < 40; i++) {
                        mix();
                        for (int k = 0; k < 320; k++) {
                            peak = abs(lr[k]) > peak ? abs(lr[k]) : peak;
                        }
                    }
                    CHECK(peak > 300);
                }
            }
        }
        printf("weapon sounds: %s: %d sounds play\n", real, found);
        CHECK(found > 0);
    }
    re4_weapon_sound_path_set("");
    CHECK(re4_weapon_sound_play(7, 0, 4096) == 0);
    remove(p.c_str());
    remove(q.c_str());
    rmdir(root);
    report("weapon sounds", ok);
}

// A music mod (runtime/mod_music.cpp): its tracks by name, the crossfade in and out, the loop, the level the game's
// music gives way by. RE4_TEST_MUSIC_OGG / RE4_TEST_MUSIC_MP3: a file of that type decodes to sound as well.
// `from` enciphered to `to` as the app does it (ShopFile.java), under the key of zeros
static void shutFile(const std::string& from, const std::string& to)
{
    std::vector<unsigned char> b(32, 0);
    memcpy(&b[0], "CE4SHOP1", 8);
    b[8] = 7;
    if (FILE* f = fopen(from.c_str(), "rb")) {
        unsigned char part[4096];
        for (size_t n; (n = fread(part, 1, sizeof part, f)) > 0;) b.insert(b.end(), part, part + n);
        fclose(f);
    }
    const unsigned char key[32] = {0};
    re4_shop_cipher(key, &b[8], 0, &b[32], b.size() - 32);
    if (FILE* f = fopen(to.c_str(), "wb")) {
        fwrite(&b[0], 1, b.size(), f);
        fclose(f);
    }
}

// The songs of the app's shop are enciphered: they sound like the plain ones. RE4_TEST_SONGS=DIR: with DIR/song.ogg and
// DIR/song.mp3 too.
static void testShutMusic()
{
    char tmpl[] = "/tmp/re4-shut-test-XXXXXX";
    const std::string base = mkdtemp(tmpl) ? tmpl : "/tmp";
    std::vector<short> tone(16000);
    for (size_t i = 0; i < tone.size(); i++) tone[i] = (short) ((i * 37 % 200) * 60 - 6000);
    wavFile(base + "/song.wav", 1, 1, 16000, 16, tone);
    const char* songs = getenv("RE4_TEST_SONGS");
    const std::string from[3] = {base + "/song.wav", songs ? std::string(songs) + "/song.ogg" : "", songs ? std::string(songs) + "/song.mp3" : ""};
    setenv("RE4_SHOP_KEY", std::string(64, '0').c_str(), 1);
    bool ok = true;
    for (int i = 0; i < 3; i++) {
        if (from[i].empty()) continue;
        const std::string shut = base + "/shut" + std::to_string(i);
        shutFile(from[i], shut);
        ok = ok && re4_mod_shut(shut.c_str()) && !re4_mod_shut(from[i].c_str());
        const std::string names[2] = {"plain" + std::to_string(i) + ".x", "shut" + std::to_string(i) + ".x"};
        re4_mod_music_add(names[0].c_str(), from[i].c_str());
        re4_mod_music_add(names[1].c_str(), shut.c_str());
        std::vector<short> heard[2];
        for (int k = 0; k < 2; k++) {
            re4_mod_music_cut(1);
            re4_mod_music_want(-1, 256);
            short lr[320] = {0};
            re4_mod_music_mix(lr, 160);
            re4_mod_music_cut(0);
            re4_mod_music_want(re4_mod_music_find(names[k].substr(0, names[k].size() - 2).c_str()), 256);
            for (int b = 0; b < 1500; b++) {  // (7.5 s: past the end of it, from its start again)
                memset(lr, 0, sizeof lr);
                re4_mod_music_mix(lr, 160);
                heard[k].insert(heard[k].end(), lr, lr + 320);
            }
        }
        int loud = 0;
        for (short v : heard[0]) loud = std::max(loud, abs(v));
        const bool same = heard[0] == heard[1] && loud > 1000;
        if (!same || songs) re4_log("runtime-test shut music: %s: %s, loudest %d", from[i].c_str(), same ? "the same" : "DIFFERENT", loud);
        ok = ok && same;
        remove(shut.c_str());
    }
    re4_mod_music_want(-1, 256);
    unsetenv("RE4_SHOP_KEY");
    remove((base + "/song.wav").c_str());
    rmdir(base.c_str());
    report("shut music", ok);
}

// A track left for another goes on where it was (mod_music.cpp Track::resume); the title's begins anew. RE4_TEST_SONGS: the
// OGG and the MP3 too
static void testMusicResume()
{
    char tmpl[] = "/tmp/re4-resume-test-XXXXXX";
    const std::string base = mkdtemp(tmpl) ? tmpl : "/tmp";
    std::vector<short> ramp(16000 * 30);  // 30 s, rising: a sample tells its place
    for (size_t i = 0; i < ramp.size(); i++) ramp[i] = (short) (i / 20);
    std::vector<short> flat(16000, 0);
    wavFile(base + "/ramp.wav", 1, 1, 16000, 16, ramp);
    wavFile(base + "/flat.wav", 1, 1, 16000, 16, flat);
    re4_mod_music_add("resume_a.wav", (base + "/ramp.wav").c_str());
    re4_mod_music_add("resume_b.wav", (base + "/flat.wav").c_str());
    re4_mod_music_add("resume_c.wav", (base + "/flat.wav").c_str());
    const int a = re4_mod_music_find("resume_a"), b = re4_mod_music_find("resume_b"), c = re4_mod_music_find("resume_c");
    short lr[320];
    auto play = [&](int track, int blocks) {
        re4_mod_music_want(track, 256);
        for (int i = 0; i < blocks; i++) {
            memset(lr, 0, sizeof lr);
            re4_mod_music_mix(lr, 160);
        }
    };
    play(a, 2000);                  // 10 s
    const int before = lr[318];
    play(b, 600);                   // 3 s of another, its deck closed
    play(c, 600);
    play(a, 600);                   // 3 s: at 10 + 1.6 (its fade out) + 3 s
    const int after = lr[318];
    const int want = (int) ((10.0 + 1.6 + 3.0) * 16000 / 20);
    bool ok = abs(before - 8000) < 40 && abs(after - want) < 60;
    // RE4_TEST_RAMP=FILES, parted by commas: a tone of 30 s whose loudness rises evenly, as MP3, OGG ...
    std::string files = getenv("RE4_TEST_RAMP") ? getenv("RE4_TEST_RAMP") : "";
    for (int n = 0; !files.empty(); n++) {
        const size_t cut = files.find(',');
        const std::string file = files.substr(0, cut), name = "resume_x" + std::to_string(n);
        files = cut == std::string::npos ? "" : files.substr(cut + 1);
        re4_mod_music_add((name + ".x").c_str(), file.c_str());
        const int x = re4_mod_music_find(name.c_str());
        int at[2];
        for (int turn = 0; turn < 2; turn++) {
            play(x, turn ? 600 : 2000);
            at[turn] = 0;
            for (int i = 0; i < 20; i++) {
                play(x, 1);
                for (int k = 0; k < 320; k++) at[turn] = std::max(at[turn], abs((int) lr[k]));
            }
            play(b, 600);
            play(c, 600);
        }
        re4_log("runtime-test music resume: %s: loudness %d at 10 s, %d back again (x 1.47)", file.c_str(), at[0], at[1]);
        ok = ok && at[0] > 1000 && at[1] > at[0] * 14 / 10 && at[1] < at[0] * 154 / 100;
    }
    re4_log("runtime-test music resume: %d at 10 s, %d back again (%d)", before, after, want);
    play(-1, 400);
    remove((base + "/ramp.wav").c_str());
    remove((base + "/flat.wav").c_str());
    rmdir(base.c_str());
    report("music resume", ok);
}

extern "C" void re4probe_title_music(int menu, int n);  // runtime/music.cpp
static void testModMusic()
{
    bool ok = true;
    char tmpl[] = "/tmp/re4-music-test-XXXXXX";
    const char* root = mkdtemp(tmpl);
    CHECK(root != 0);
    if (!root) {
        report("mod music", false);
        return;
    }
    const std::string base = root;
    std::vector<short> mono(4000, 8000);  // 0.25 s at 16 kHz, a constant: it stays 8000 resampled
    wavFile(base + "/Village_Explore.wav", 1, 1, 16000, 16, mono);
    std::vector<short> stereo(2 * 11025, -6000);  // 0.25 s at 44.1 kHz
    wavFile(base + "/battle.wav", 1, 2, 44100, 16, stereo);
    wavFile(base + "/broken.wav", 3, 1, 16000, 16, mono);
    re4_mod_music_add("Village_Explore.wav", (base + "/Village_Explore.wav").c_str());
    re4_mod_music_add("battle.wav", (base + "/battle.wav").c_str());
    re4_mod_music_add("broken.wav", (base + "/broken.wav").c_str());
    {
        // a pack's picked places (.music-places beside its music folder): its files by the list, not by their names
        const std::string pack = base + "/MusicMod";
        CHECK(mkdir(pack.c_str(), 0755) == 0 && mkdir((pack + "/music").c_str(), 0755) == 0);
        const std::string song = pack + "/music/battle.wav";
        CHECK(re4_mod_music_pack_file(song.c_str()) == -1);  // no list
        FILE* f = fopen((pack + "/.music-places").c_str(), "w");
        CHECK(f != 0);
        if (f) {
            fputs("r101_battle\tbattle.wav\nsalvador\tbattle.wav\nmerchant\tother one.bak\n", f);
            fclose(f);
        }
        const int before = re4_mod_music_count();
        CHECK(re4_mod_music_pack_file(song.c_str()) == 2 && re4_mod_music_count() == before + 2);
        CHECK(re4_mod_music_pack_file((pack + "/music/other one.bak").c_str()) == 1);
        CHECK(re4_mod_music_pack_file((pack + "/music/none.mp3").c_str()) == 0);
        CHECK(re4_mod_music_find("r101_battle") >= 0 && re4_mod_music_find("salvador") >= 0 && re4_mod_music_find("merchant") >= 0);
        remove((pack + "/.music-places").c_str());
        rmdir((pack + "/music").c_str());
        rmdir(pack.c_str());
    }
    const int explore = re4_mod_music_find("village_explore"), battle = re4_mod_music_find("battle");
    CHECK(explore >= 0 && battle >= 0 && explore != battle && re4_mod_music_find("castle_explore") < 0);
    short lr[160 * 2];
    auto run = [&](int blocks) {
        for (int b = 0; b < blocks; b++) {
            memset(lr, 0, sizeof(lr));
            re4_mod_music_mix(lr, 160);
        }
    };
    re4_mod_music_want(explore, 256);
    run(10);
    CHECK(re4_mod_music_level() > 0 && re4_mod_music_level() < 16);  // fading in
    run(400);                                                         // 2 s: past the fade, looped 8 times
    CHECK(re4_mod_music_level() == 256 && abs(lr[0] - 8000) <= 2 && abs(lr[1] - 8000) <= 2);
    re4_mod_music_want(explore, 128);  // half the volume: the same crossfade share
    run(1);
    CHECK(re4_mod_music_level() == 256 && abs(lr[0] - 4000) <= 2);
    re4_mod_music_want(battle, 256);   // crossfade to the other
    run(160);                          // 0.8 s: both
    CHECK(lr[0] > -6000 && lr[0] < 8000);
    run(240);
    CHECK(re4_mod_music_level() == 256 && abs(lr[0] + 6000) <= 2 && abs(lr[1] + 6000) <= 2);
    re4_mod_music_cut(1);              // a radio call: silent within the block, no crossfade
    re4_mod_music_want(-1, 256);
    run(1);
    CHECK(re4_mod_music_level() == 0 && lr[0] == 0 && lr[1] == 0);
    re4_mod_music_cut(0);              // after the call: the same track fades back in
    re4_mod_music_want(battle, 256);
    run(10);
    CHECK(re4_mod_music_level() > 0 && re4_mod_music_level() < 16);
    run(400);
    CHECK(re4_mod_music_level() == 256);
    re4_mod_music_want(-1, 256);       // none: the game's music back
    run(400);
    CHECK(re4_mod_music_level() == 0 && lr[0] == 0 && lr[1] == 0);
    re4_mod_music_want(re4_mod_music_find("broken"), 256);  // not 16-bit PCM: nothing plays
    run(50);
    CHECK(re4_mod_music_level() == 0 && lr[0] == 0);
    // (27.12.2026) the title's song: heard while the title's menu is shown, gone after it
    re4_mod_music_add("title.wav", (base + "/battle.wav").c_str());
    auto title = [&](int menu, int frames) {
        for (int i = 0; i < frames; i++) {
            re4probe_title_music(menu, 1);
            run(7);  // (1/30 s)
        }
    };
    title(1, 70);
    CHECK(re4_mod_music_level() == 256 && lr[0] < -2000);
    title(0, 70);
    CHECK(re4_mod_music_level() == 0 && lr[0] == 0);
    for (const char* env : {"RE4_TEST_MUSIC_OGG", "RE4_TEST_MUSIC_MP3"}) {
        const char* file = getenv(env);
        if (!file || !*file) {
            continue;
        }
        re4_mod_music_add(env, file);  // its name is the variable's (lower case)
        std::string key = env;
        for (char& c : key) {
            c = (char) tolower(c);
        }
        re4_mod_music_want(re4_mod_music_find(key.c_str()), 256);
        unsigned loud = 0;
        for (int b = 0; b < 600; b++) {
            memset(lr, 0, sizeof(lr));
            re4_mod_music_mix(lr, 160);
            for (int i = 0; i < 320; i++) {
                loud += abs(lr[i]) > 1000;
            }
        }
        CHECK(re4_mod_music_level() == 256 && loud > 1000);
        re4_log("runtime-test: music %s decoded (%u loud samples in 3 s)", file, loud);
        re4_mod_music_want(-1, 256);
        run(400);
    }
    remove((base + "/Village_Explore.wav").c_str());
    remove((base + "/battle.wav").c_str());
    remove((base + "/broken.wav").c_str());
    rmdir(root);
    report("mod music", ok);
}

// What watches enemies every frame stands still while a room is torn down (patch 1058)
static void testRoomGone()
{
    int (*probe)(void) = (int (*)(void)) dlsym(RTLD_DEFAULT, "re4probe_room_gone");
    const int bad = probe ? probe() : -1;
    report("roomgone", bad == 0);
}

// What the touch controls are for (runtime/touch_scene.cpp)
static void testTouchScene()
{
    int (*probe)(void) = (int (*)(void)) dlsym(RTLD_DEFAULT, "re4probe_touch_scene");
    const int bad = probe ? probe() : -1;
    if (bad) {
        printf("  touchscene: 0x%x\n", bad);
    }
    report("touchscene", bad == 0);
}

// The key items' row (runtime/key_bar.cpp, patch 1073)
static void testKeyBar()
{
    int (*probe)(void) = (int (*)(void)) dlsym(RTLD_DEFAULT, "re4probe_key_bar");
    const int bad = probe ? probe() : -1;
    if (bad) {
        printf("  keybar: 0x%x\n", bad);
    }
    report("keybar", bad == 0);
}

// The far enemies' poses (runtime/far_pose.cpp, patch 1059)
static void testFarPose()
{
    int (*probe)(void) = (int (*)(void)) dlsym(RTLD_DEFAULT, "re4probe_far_pose");
    const int bad = probe ? probe() : -1;
    if (bad) {
        printf("  farpose: 0x%x\n", bad);
    }
    report("farpose", bad == 0);
    int (*fog)(void) = (int (*)(void)) dlsym(RTLD_DEFAULT, "re4probe_fog_ease");
    const int wrong = fog ? fog() : -1;
    if (wrong) {
        printf("  fogease: 0x%x\n", wrong);
    }
    report("fogease", wrong == 0);
    int (*quick)(void) = (int (*)(void)) dlsym(RTLD_DEFAULT, "re4probe_quick_shot");
    const int off = quick ? quick() : -1;
    if (off) {
        printf("  quickshot: 0x%x\n", off);
    }
    report("quickshot", off == 0);
    int (*walls)(void) = (int (*)(void)) dlsym(RTLD_DEFAULT, "re4probe_sat_swapped");
    const int read = walls ? walls() : -1;
    if (read) {
        printf("  satswapped: 0x%x\n", read);
    }
    report("satswapped", read == 0);
}

// The auto aim's steering in a closed loop (runtime/lock_aim.h, patch 1057): the gun hand 55 cm before him and 12 cm to
// the side, the pose three frames behind the aim, the laser 2 and 3 degrees off, the bob of his steps.
static void testLockAim()
{
    using namespace lockaim;
    int bad = 0;
    const float dist[4] = {900.0f, 1500.0f, 3000.0f, 8000.0f};
    for (int n = 0; n < 4; n++) {
        Line line = {};
        for (int round = 0; round < 3; round++) {  // 0: the laser not known yet; 1: known; 2: the target walks aside
            const float a0 = (round == 2 ? 0.0f : 40.0f) * kDeg;
            float tx = dist[n] * sinf(a0);
            const float tz = dist[n] * cosf(a0);
            float yaw = 0.0f, pitch = 0.0f, late[4] = {0, 0, 0, 0}, past = 0.0f, worst = 0.0f;
            int on = -1;
            Steer s = {};
            s.start(true, 1300.0f);
            for (int f = 0; f < 120; f++) {
                late[3] = late[2];
                late[2] = late[1];
                late[1] = late[0];
                late[0] = pitch;
                tx += round == 2 ? dist[n] * 0.01f : 0.0f;
                const float bob = 0.3f * kDeg * sinf((float) f * 0.5f);
                const float a = yaw + 2.0f * kDeg + bob, e = late[3] - 3.0f * kDeg + bob;
                const float hx = 550.0f * sinf(yaw) - 120.0f * cosf(yaw), hz = 550.0f * cosf(yaw) + 120.0f * sinf(yaw);
                const float hy = 1350.0f + 550.0f * tanf(e);
                const In in = {0, 0, 0, yaw, pitch, 1300.0f, f > 4, hx, hy, hz, sinf(a), tanf(e), cosf(a),
                               true, tx, 1100.0f, tz, 500.0f, 450.0f, false, 0, 0, 0, false, true};
                const float side = wrap(atan2f(tx - hx, tz - hz) - a) / kDeg;
                const float up = (atan2f(1100.0f - hy, hypotf(tx - hx, tz - hz)) - e) / kDeg;
                past = side < past ? side : past;
                on = fabsf(side) < 3.0f ? on < 0 ? f : on : -1;
                if (f > 60) {
                    worst = fmaxf(worst, fmaxf(fabsf(side), fabsf(up)));
                }
                const Out o = s.step(line, in);
                yaw += o.yaw;
                pitch += o.pitch;
            }
            if ((round == 1 && (past < -0.8f || on < 0 || on > 7)) || worst > (round == 2 ? 2.0f : 1.5f)) {
                bad |= 1 << (n * 3 + round);
                re4_log("  lockaim: %.0f mm, round %d: past %.1f, on it from frame %d, then %.1f deg off at most",
                        (double) dist[n], round, (double) past, on, (double) worst);
            }
        }
    }
    // the player's own aim: slower on a body, untouched away from it; a head aimed at stays aimed at
    Line line = {};
    Steer s = {};
    s.start(false, 1300.0f);
    In in = {};
    in.chest = 1300.0f;
    in.target = in.gun = true;
    in.ty = 1100.0f;
    in.tz = 3000.0f;
    in.below = 500.0f;
    in.above = 450.0f;
    in.pitch = atan2f(1450.0f - 1300.0f, 3000.0f);
    bad |= s.drag(line, in) != 0.5f ? 0x1000 : 0;
    for (int f = 0; f < 10; f++) {
        const Out o = s.step(line, in);
        bad |= o.yaw != 0.0f || o.pitch != 0.0f ? 0x2000 : 0;
    }
    in.yaw = 20.0f * kDeg;
    bad |= s.drag(line, in) != 1.0f ? 0x4000 : 0;
    for (int f = 0; f < 10; f++) {
        bad |= s.step(line, in).yaw != 0.0f ? 0x8000 : 0;
    }
    // the head: from the chest a push up of a bit more than 40 % of the way, let go: onto the head, and with it while he
    // comes nearer; a push down: the legs stay aimed at
    for (int legs = 0; legs < 2; legs++) {
        s.start(false, 1300.0f);
        In h = in;
        h.yaw = 0.0f;
        h.head = true;
        h.hy = 1500.0f;
        h.hz = h.tz;
        h.above = 550.0f;
        h.pitch = atan2f((legs ? 800.0f : 1290.0f) - 1300.0f, 3000.0f);
        bad |= s.dragUp(line, h) < 0.85f ? 0x20000 : 0;
        h.moved = true;
        s.step(line, h);
        h.moved = false;
        for (int f = 0; f < 60; f++) {
            h.tz = h.hz = 3000.0f - 25.0f * (float) f;
            const Out o = s.step(line, h);
            h.yaw += o.yaw;
            h.pitch += o.pitch;
        }
        const float at = 1300.0f + tanf(h.pitch) * h.tz;
        if (fabsf(at - (legs ? 800.0f : 1500.0f)) > 60.0f) {
            bad |= 0x40000 << legs;
            re4_log("  lockaim: %s: the aim at %.0f mm", legs ? "legs" : "head", (double) at);
        }
    }
    in.yaw = 7.0f * kDeg;  // a little beside the body: onto it
    bad |= s.step(line, in).yaw >= 0.0f ? 0x10000 : 0;
    if (bad) {
        re4_log("  lockaim: failed checks 0x%x", bad);
    }
    report("lockaim", bad == 0);
}

// The app's "Auto aim" target (runtime/lock_on.cpp, patch 0918; game_probe.cpp re4probe_lock_on)
static void testLockOn()
{
    const int bad = re4probe_lock_on();
    if (bad) {
        re4_log("  lockon: failed checks 0x%x", bad);
    }
    report("lockon", bad == 0);
}

// "Knife parry" (runtime/parry.cpp; game_probe.cpp re4probe_parry): the window, the guard, the slash
static void testParry()
{
    const int bad = re4probe_parry();
    if (bad) {
        re4_log("  parry: failed checks 0x%x", bad);
    }
    report("parry", bad == 0);
}

// Leon's outfit and the weapon on his back (runtime/wardrobe.cpp, patch 0902; game_probe.cpp re4probe_wardrobe)
static void testWardrobe()
{
    const int bad = re4probe_wardrobe();
    if (bad) {
        re4_log("  wardrobe: failed checks 0x%x", bad);
    }
    report("wardrobe", bad == 0);
}

// Leon's melee moves (runtime/melee.cpp, patch 0904; game_probe.cpp re4probe_melee)
static void testMelee()
{
    char file[64];
    snprintf(file, sizeof(file), "/tmp/re4-melee-test-%d.dat", (int) getpid());
    const int bad = re4probe_melee(file);
    if (bad) {
        re4_log("  melee: failed checks 0x%x", bad);
    }
    report("melee", bad == 0);
}

// The combat's tuning file (runtime/combat_cfg.h, melee/combat.cfg of CubeEvil4 Studio): read, defaults, the pair's
// and the camera's arithmetic
static void testCombatCfg()
{
    int bad = 0;
    const char text[] = "# CubeEvil4 combat tuning\n[pair escape-front]\napart = 100\nside = -50  # mm\nturn = 90\n"
                        "bogus line\n[camera standing-c2]\ndistance = 150\nfov = -5\n[shot parry]\nhit = 30\n"
                        "shake_frames = 99\n[shot nonsense]\nfar = 1\n[pair this-name-is-too-long]\napart = 9\n";
    re4combat::Tuning t;
    bad |= re4combat::parse(text, sizeof(text) - 1, &t) ? 0 : 1;
    const re4combat::Pair* p = re4combat::pairOf(&t, "escape-front");
    bad |= !p || p->apart != 100.0f || p->side != -50.0f || fabsf(p->turn - 1.5707964f) > 1e-5f ? 2 : 0;
    bad |= t.pairCount != 1 ? 4 : 0;
    const re4combat::CamAdj* c = re4combat::camOf(&t, "standing-c2");
    bad |= !c || c->distance != 1.5f || c->fov != -5.0f || c->height != 0.0f ? 8 : 0;
    bad |= fabsf(t.shots[re4combat::kShotParry].hit - 0.3f) > 1e-6f || t.shots[re4combat::kShotParry].shakeFrames != 30
               ? 0x10 : 0;
    bad |= t.shots[re4combat::kShotKick].far_ != 2400.0f || fabsf(t.shots[re4combat::kShotEscape].hit - 0.25f) > 1e-6f
               ? 0x20 : 0;
    // the enemy 900 mm ahead: 100 further, 50 to Leon's right (-x); Leon's turn follows, the heading turns
    float x = 0.0f, z = 900.0f, ang = 0.0f, heading = 3.1415927f;
    re4combat::tunePair(p, &x, &z, &ang, &heading);
    bad |= fabsf(x + 50.0f) > 0.01f || fabsf(z - 1000.0f) > 0.01f || fabsf(ang - atan2f(50.0f, 1000.0f)) > 1e-5f ||
                   fabsf(heading - 3.1415927f - 1.5707964f) > 1e-5f
               ? 0x40 : 0;
    // a camera 1000 mm behind the pivot looking at it: 1.5 times as far, still looking at it, 5 degrees narrower
    const float pivot[3] = {0.0f, 1490.0f, 560.0f};
    float pos[3] = {0.0f, 1490.0f, -440.0f}, look[3] = {0.0f, 0.0f, 1.0f}, fov = 40.0f;
    re4combat::tuneCam(c, pivot, pos, look, &fov);
    bad |= fabsf(pos[2] + 940.0f) > 0.01f || fabsf(look[2] - 1.0f) > 1e-5f || fabsf(fov - 35.0f) > 1e-5f ? 0x80 : 0;
    // nothing to read: the defaults
    re4combat::Tuning d;
    bad |= re4combat::parse("", 0, &d) || d.pairCount || d.shots[0].near_ != 1750.0f ? 0x100 : 0;
    if (bad) {
        re4_log("  combat tuning: failed checks 0x%x", bad);
    }
    report("combat tuning", bad == 0);
}

// The remake's follow camera (runtime/follow_cam_cfg.h, patch 0967): the file, the shape the game and CubeEvil4
// Studio share (the game's standing camera becomes the remake's at the tuning's pitch, the look up / down and the
// turn carried over), and re4_follow_cam on a fake offset (on while walking, the game's while aiming, off as the game)
extern "C" int re4probe_follow_cam(void);
static void testFollowCam()
{
    int bad = 0;
    const char text[] = "[follow]\ndistance = 2000\nside = -300\nfov = 0\nease = 50\n[other]\nheight = 10\n";
    re4cam::Tuning t;
    bad |= re4cam::parse(text, sizeof(text) - 1, &t) ? 0 : 1;
    bad |= t.distance != 2000.0f || t.side != -300.0f || t.fov != 0.0f || t.ease != 0.5f || t.height != 1450.0f ? 2 : 0;
    // the dodges' keys (03.12.2026): a frame's share of the way while he dodges, the perfect dodge's blur (clamped)
    const char dodge[] = "[follow]\ndodge_follow = 80\ndodge_blur = 99\n";
    bad |= !re4cam::parse(dodge, sizeof(dodge) - 1, &t) || t.dodgeFollow != 0.8f || t.dodgeBlur != 30.0f ? 2 : 0;
    re4cam::defaults(&t);
    bad |= t.dodgeFollow != 1.0f || t.dodgeBlur != 12.0f ? 2 : 0;
    re4cam::defaults(&t);
    re4cam::Ofs gc, rm;
    re4cam::gameStanding(0.0f, &gc);
    re4cam::shape(t, gc, 0.0f, &rm);
    float yaw, pitch;
    re4cam::lookOf(rm.cam, rm.target, &yaw, &pitch);
    const float dist = sqrtf((rm.cam[0] + 400.0f) * (rm.cam[0] + 400.0f) + (rm.cam[1] - 1450.0f) * (rm.cam[1] - 1450.0f) +
                             rm.cam[2] * rm.cam[2]);
    bad |= fabsf(yaw) > 1e-4f || fabsf(pitch + 6.0f * 0.0174533f) > 1e-3f || fabsf(dist - 1700.0f) > 0.5f ||
                   fabsf(rm.cam[0] + 400.0f) > 0.01f || rm.fov != 50.0f
               ? 4 : 0;
    // the stick looking 20 degrees up: the remake's looks 20 degrees further up too; running: further back, wider
    re4cam::gameStanding(20.0f, &gc);
    re4cam::shape(t, gc, 1.0f, &rm);
    re4cam::lookOf(rm.cam, rm.target, &yaw, &pitch);
    bad |= fabsf(pitch - 14.0f * 0.0174533f) > 2e-3f || rm.fov != 53.0f || rm.cam[2] > -1950.0f ? 8 : 0;
    // the game's hook (tests/game_probe.cpp, game code: QFPS_OFFSET and pG)
    bad |= re4probe_follow_cam() << 4;
    if (bad) {
        re4_log("  follow camera: failed checks 0x%x", bad);
    }
    report("follow camera", bad == 0);
}

// Leon's fists' tuning file (runtime/fists_cfg.h, melee/fists.cfg of CubeEvil4 Studio): read, defaults, frames,
// kind and the hit's shape the game and the Studio share
static void testFistsCfg()
{
    int bad = 0;
    const char text[] = "[fists]\nmagnet = 900\n[strike 2]\nclip = stomp\nhit = 12\ncancel = 5\nkind = kick\n"
                        "reach = 600\nstep = 50\nspeed = 300\nstart = 4\n[strike 9]\nclip = x\n[strike 4]\nclip = none\n";
    re4fists::Tuning t;
    bad |= re4fists::parse(text, sizeof(text) - 1, &t) ? 0 : 1;
    const re4fists::Strike& s = t.strikes[1];
    bad |= t.magnet != 900.0f || !s.set || strcmp(s.clip, "stomp") || s.hit != 12 || s.kind != re4fists::kKick ||
                   s.reach != 600.0f || s.step != 0.5f || s.speed != 2.5f || s.start != 4
               ? 2 : 0;
    bad |= t.strikes[0].set || t.strikes[0].hit != -1 || t.strikes[0].step != 0.6f || strcmp(t.strikes[3].clip, "none")
               ? 4 : 0;
    // the cancel never before the hit, both within the motion
    bad |= re4fists::hitFrame(s, 30, 40) != 12 || re4fists::cancelFrame(s, 30, 35, 40) != 12 ||
                   re4fists::hitFrame(t.strikes[0], 50, 40) != 40 || re4fists::cancelFrame(t.strikes[0], 10, 16, 40) != 16
               ? 8 : 0;
    // the start: the file's (never after the hit), else kLead before the hit; the default pace 150 %
    bad |= re4fists::startFrame(s, 30, 40) != 4 || re4fists::startFrame(t.strikes[0], 38, 146) != 24 ||
                   re4fists::startFrame(t.strikes[0], 5, 146) != 0 || t.strikes[0].speed != 1.2f ||
                   t.cameras != 0
               ? 0x80 : 0;
    // auto: hands punch (450 mm past the fist), feet kick (700 mm round the foot)
    const float chest[3] = {0, 1300, 0}, fist[3] = {0, 1300, 300}, foot[3] = {100, 400, 500};
    const re4fists::Shape p = re4fists::shapeOf(t.strikes[0], 10, chest, fist);
    bad |= p.kick || p.a[2] != 0.0f || fabsf(p.b[2] - 750.0f) > 0.01f || p.b[1] != 1300.0f ? 0x10 : 0;
    const re4fists::Shape k = re4fists::shapeOf(t.strikes[0], 20, chest, foot);
    bad |= !k.kick || k.radius != 700.0f || k.a[0] != 100.0f || k.b[2] != 500.0f ? 0x20 : 0;
    const re4fists::Shape k2 = re4fists::shapeOf(s, 10, chest, fist);  // kind kick on a hand
    bad |= !k2.kick || k2.radius != 600.0f ? 0x40 : 0;
    if (bad) {
        re4_log("  fists tuning: failed checks 0x%x", bad);
    }
    report("fists tuning", bad == 0);
}

// The Ganados' tuning file (runtime/ganado_cfg.h, melee/ganado.cfg of CubeEvil4 Studio): read, defaults, the sequence
// at another pace with the game's events at the same shares
static void testGanadoCfg()
{
    int bad = 0;
    const char text[] = "[react head_front]\nchance = 40\nspeed = 300\nclips = a_clip,  b_clip ,c\n[react nowhere]\n"
                        "on = 0\n[react leg_left]\non = 0\nmirror = 0\n";
    re4ganado::Tuning t;
    bad |= re4ganado::parse(text, sizeof(text) - 1, &t) ? 0 : 1;
    const re4ganado::Zone& h = t.zones[12];
    bad |= !h.set || !h.on || fabsf(h.chance - 0.4f) > 1e-6f || h.speed != 2.0f || h.clipCount != 3 ||
                   strcmp(h.clips[1], "b_clip") || strcmp(h.clips[2], "c")
               ? 2 : 0;
    bad |= t.zones[7].on || t.zones[7].mirror || !t.zones[0].on || t.zones[0].set || t.zones[0].speed != 1.0f ? 4 : 0;
    bad |= re4ganado::zoneOf("head_back") != 13 || re4ganado::zoneOf("x") != -1 ? 8 : 0;
    // a game sequence of 5 keys (an event on its 3rd and last) on a motion of 40 frames at 1.5 times: 28 keys
    static unsigned short game[2 + 2 * 5], seq[2 + 2 * re4ganado::kSeqMax];
    memset(game, 0, sizeof(game));
    game[0] = 5;
    re4ganado::Key* g = (re4ganado::Key*) (game + 2);
    for (int i = 0; i < 5; i++) {
        g[i].frame = (unsigned short) (i * 64);
    }
    g[2].free_ = 2;
    g[4].free_ = 4;
    g[4].se = 7;
    const int keys = re4ganado::makeSequence(game, 40, 1.5f, seq);
    const re4ganado::Key* k = (const re4ganado::Key*) (seq + 2);
    bad |= keys != 28 || seq[0] != 28 || k[0].frame != 0 || k[1].frame != 96 || k[27].frame != 40 * 64 ? 0x10 : 0;
    bad |= k[14].free_ != 2 || k[27].free_ != 4 || k[27].se != 7 || k[13].free_ ? 0x20 : 0;
    // slower than half: the keys at most kSeqMax, still ending on the last frame
    const int many = re4ganado::makeSequence(0, 300, 0.5f, seq);
    bad |= many != re4ganado::kSeqMax || k[many - 1].frame != 300 * 64 ? 0x40 : 0;
    // an attack (makeAttackSequence): the game's 5 keys with the blow (Free 1) on 2..3 and a sound on 4; the clip 40
    // frames with its hit on 30 at pace 1: the blow on keys 30..31, the sound on the last
    g[2].free_ = 1;
    g[3].free_ = 1;
    int gh = -1, ch = -1;
    const int akeys = re4ganado::makeAttackSequence(game, 40, 1.0f, 30, seq, &gh, &ch);
    bad |= akeys != 41 || gh != 2 || ch != 30 || !(k[30].free_ & 1) || !(k[31].free_ & 1) || (k[29].free_ & 1) ||
                   (k[32].free_ & 1) || k[40].se != 7
               ? 0x80 : 0;
    bad |= re4ganado::zoneOf("attack_chainsaw") != 15 ? 0x100 : 0;
    // a tool's strike: up, held, the blow always on the same key, its frames only going on, the hit check on kHitKeys keys
    g[1].free_ = 0x22;
    const re4ganado::Strike st = {"", 78, 103, 107};
    int sh = 0, checks = 0, others = 0;
    const int least = re4ganado::kRaiseKeys + re4ganado::kHoldLeast + re4ganado::kBlowKeys - 1;
    re4ganado::makeStrikeSequence(game, 147, st, seq, &sh, re4ganado::kHoldLeast);
    bad |= sh != least || k[sh + 1].frame != 107 * 64 ? 0x800 : 0;
    const int skeys = re4ganado::makeStrikeSequence(game, 147, st, seq, &sh);
    for (int i = 0; i < skeys; i++) {
        checks += k[i].free_ & 1;
        others += k[i].free_ & 2;
        bad |= i > 0 && k[i].frame < k[i - 1].frame ? 0x200 : 0;
    }
    bad |= sh != least + re4ganado::kHoldMost - re4ganado::kHoldLeast || k[sh + 1].frame != 107 * 64 || !(k[sh].free_ & 1) || (k[sh - 1].free_ & 1) ||
                   checks != re4ganado::kHitKeys || others || k[0].frame != 78 * 64 || skeys > re4ganado::kSeqMax
               ? 0x400 : 0;
    if (bad) {
        re4_log("  ganado tuning: failed checks 0x%x", bad);
    }
    report("ganado tuning", bad == 0);
}

// The finishers' cameras (runtime/finisher_cam.cpp, patch 0963; game_probe.cpp re4probe_finish_cam)
static void testFinishCam()
{
    char tmpl[] = "/tmp/re4-fincam-test-XXXXXX";
    const char* dir = mkdtemp(tmpl);
    const int bad = dir ? re4probe_finish_cam(dir) : 0x10000;
    if (bad) {
        re4_log("  finisher camera: failed checks 0x%x", bad);
    }
    if (dir) {
        rmdir(dir);
    }
    report("finisher camera", bad == 0);
}

extern "C" int re4_finish_cards_test(void);
// Leon's finishers (runtime/finisher.cpp, patch 0921; game_probe.cpp re4probe_finish)
static void testFinish()
{
    char file[64];
    snprintf(file, sizeof(file), "/tmp/re4-finish-test-%d.dat", (int) getpid());
    int bad = re4probe_finish(file);
    if (const int cards = re4_finish_cards_test()) {
        re4_log("  finishers: drawn as cards: failed checks 0x%x", cards);
        bad |= 0x100000;
    }
    if (const int root = re4_finish_root_test()) {
        re4_log("  finishers: a Ganado's root after one: failed checks 0x%x", root);
        bad |= 0x80000;
    }
    if (bad) {
        re4_log("  finishers: failed checks 0x%x", bad);
    }
    // a real archive of port/tools/re9_finisher_pack.py (RE4_TEST_FINISH_DAT=path): read, converted, every finisher kept
    if (const char* real = getenv("RE4_TEST_FINISH_DAT")) {
        re4_mod_finish_path_set(real);
        const int n = re4_finish_probe(-1);
        const int want = getenv("RE4_TEST_FINISH_COUNT") ? atoi(getenv("RE4_TEST_FINISH_COUNT")) : 1;
        re4_log("  finishers: %s holds %d (expected %d)", real, n, want);
        bad |= n != want ? 0x10000 : 0;
        int floor[16] = {};
        for (int i = 0; i < n; i++) {
            floor[(re4_finish_probe(i) >> 8) & 15]++;
        }
        re4_log("  finishers: %d standing, %d kneeling, %d on the floor face down, %d face up, %d stealth kills",
                floor[0], floor[1], floor[2], floor[3], floor[4]);
        re4_log("  finishers: %d with the Ganado's own tool, %d out of the run", floor[14], floor[15]);
        re4_mod_finish_path_set("");
        re4_finish_reset();
    }
    // the RE9 kicks and the hatchet combo (re9_finisher_pack.py --kicks; RE4_TEST_MELEE_DAT=path): the combo's slashes
    if (const char* real = getenv("RE4_TEST_MELEE_DAT")) {
        re4_mod_melee_path_set(real);
        const int n = re4_knife_combo_count();
        re4_log("  finishers: %s holds %d slashes of the hatchet combo and %d parries (expected 3, 3)", real, n & 0xFF,
                n >> 8);
        bad |= n != (3 | 3 << 8) ? 0x20000 : 0;
        const bool csaw = re4_csaw_motion(0) && re4_csaw_motion(1);
        re4_log("  finishers: %s chainsaw clash motions %s", real, csaw ? "both" : "missing");
        bad |= !csaw ? 0x20000 : 0;
        const int box = re4_box_strike_motion();
        re4_log("  finishers: %s box strike frames 0x%x", real, box);
        bad |= box < 0 ? 0x20000 : 0;
        const int kick = re4_box_kick_motion();
        re4_log("  finishers: %s the boxes' kick frames 0x%x (-1: none in this archive)", real, kick);
        re4_mod_melee_path_set("");
        re4_knife_combo_count();
    }
    // the magazine in Leon's hand (runtime/mag_hand.cpp): seated = the seat in the gun's space, moved along, not seen = tiny
    {
        const float gun[3][4] = {{0, -1, 0, 100}, {1, 0, 0, 200}, {0, 0, 1, 300}}, seat[3] = {-88, -24, -4};
        unsigned char row[48];
        float out[3][4];
        const float ident[12] = {1, 0, 0, 10, 0, 1, 0, 0, 0, 0, 1, -50};
        for (int i = 0; i < 12; i++) {
            unsigned v;
            memcpy(&v, &ident[i], 4);
            row[i * 4] = (unsigned char) (v >> 24);
            row[i * 4 + 1] = (unsigned char) (v >> 16);
            row[i * 4 + 2] = (unsigned char) (v >> 8);
            row[i * 4 + 3] = (unsigned char) v;
        }
        re4_mag_place(gun, seat, row, out);
        bool good = out[0][3] == 124.0f && out[1][3] == 122.0f && out[2][3] == 246.0f && out[1][0] == 1.0f;
        memset(row, 0, sizeof(row));
        re4_mag_place(gun, seat, row, out);
        good = good && out[0][3] == 124.0f && out[1][3] == 112.0f && out[2][3] == 296.0f && out[1][0] > 0.0f && out[1][0] < 0.05f;
        re4_log("  finishers: the magazine's place in the gun %s", good ? "as expected" : "WRONG");
        bad |= good ? 0 : 0x40000;
    }
    // Leon's remake movements (re9_finisher_pack.py --move; RE4_TEST_MOVE_DAT=path): stand, walk, run, back step
    if (const char* real = getenv("RE4_TEST_MOVE_DAT")) {
        // (30.12.2026) the place full of others: the movements have their own; a file not there yet: read once it is
        void* hog[64];
        int hogs = 0;
        for (unsigned long size = 0x4000000; size >= 0x80000 && hogs < 28; size /= 2) {
            void* p = re4_mod_place_alloc(size, "a test");
            if (p) hog[hogs++] = p;
        }
        char late[] = "/tmp/re4-late-move.dat";
        unlink(late);
        re4_mod_move_path_set(late);
        const int none = re4_move_count();
        const bool there = symlink(real, late) == 0;
        re4_mod_try_again();
        const int then = re4_move_count();
        unlink(late);
        re4_mod_move_path_set(real);
        const int full = re4_move_count();
        while (hogs) re4_mod_em_release(hog[--hogs]);
        re4_log("  finishers: the movements without a file %d, with one %d, the place full %d", none, then, full);
        bad |= none != 0 || !there || then != 4 || full != 4 ? 0x40000 : 0;
        const int n = re4_move_count();
        const int clips = re4_move_clips();
        re4_log("  finishers: %s holds %d movements (expected 4) and %d transitions (expected 12, 16 with the side "
                "steps, or none)", real, n, clips);
        bad |= n != 4 || (clips != 12 && clips != 16 && clips != 0) ? 0x40000 : 0;
        // the walk start's even way (locomotion.cpp evenStart, 21.12.2026)
        const int start = re4_move_start_test();
        re4_log("  finishers: %s: the walk start's sequence %s", real, start > 0 ? "right" : start < 0 ? "none" : "WRONG");
        bad |= start == 0 ? 0x40000 : 0;
        // the long guns' own set (port/tools/re6_long_gun_moves.py) and the shotgun's handling for every skin
        const int sets = re4_move_set_test();
        re4_log("  finishers: %s: the long guns' movements %s (0x%x)", real, sets < 0 ? "none" : sets ? "WRONG" : "right",
                (unsigned) sets);
        bad |= sets > 0 ? 0x40000 : 0;
        // the dodges (port/tools/dodge_moves.py; runtime/dodge.cpp): 0 or all 8, each cut short before its end
        int dodges = 0, marks = 0;
        for (int k = 0; k < 8; k++) {
            unsigned last = 0, cancel = 0, safe = 0;
            if (re4_move_dodge(k, &last, &cancel, &safe)) {
                dodges++;
                marks += cancel <= last && safe < last && safe >= 6 ? 1 : 0;
            }
        }
        re4_log("  finishers: %s holds %d dodges (%d with sane frames; expected 0 or 8)", real, dodges, marks);
        bad |= (dodges != 0 && dodges != 8) || marks != dodges ? 0x80000 : 0;
        // the light steps (dodge_moves.py STEPS, 03.12.2026): 0 or all 4, short (at most 60 frames), safe early
        int stepN = 0, stepOk = 0;
        for (int k = 8; k < 12; k++) {
            unsigned last = 0, cancel = 0, safe = 0;
            if (re4_move_dodge(k, &last, &cancel, &safe)) {
                stepN++;
                stepOk += cancel <= last && last <= 60 && safe <= 12 && safe >= 6 ? 1 : 0;
            }
        }
        re4_log("  finishers: %s holds %d light steps (%d with sane frames; expected 0 or 4)", real, stepN, stepOk);
        bad |= (stepN != 0 && stepN != 4) || stepOk != stepN ? 0x80000 : 0;
        // the dive roll (dodge_moves.py --dive, 11.12.2026): none, or one cut short where he is up, unhurt early on
        {
            unsigned last = 0, cancel = 0, safe = 0;
            const bool dive = re4_move_dodge(12, &last, &cancel, &safe) != 0;
            const bool sane = !dive || (cancel < last && safe >= 6 && safe < cancel);
            re4_log("  finishers: %s %s the dive roll (%u frames, cut short from %u, unhurt to %u)", real,
                    dive ? "holds" : "has not", last, cancel, safe);
            bad |= sane ? 0 : 0x80000;
        }
        // the TMP's aim before the chest (tmp_aim_rows.py, patch 0983, 13.12.2026): all three poses or none, for the
        // TMP alone
        {
            static unsigned char game[4] = {0, 21, 1, 0};
            int held = 0;
            re4_move_set(1);  // the options' tests before leave the movements off
            for (int k = 0; k < 3; k++) {
                held += re4_move_tmp_aim(0xB, k, game) != game ? 1 : 0;
            }
            const bool other = re4_move_tmp_aim(0xC, 1, game) == game && re4_move_tmp_aim(2, 1, game) == game;
            // (14.12.2026) the draw into it, 0xDF, when the pack has it
            const bool drawn = re4_move_tmp_aim(0xB, 3, game) != game;
            const bool lowered = re4_move_tmp_aim(0xB, 4, game) != game;  // 0xDB, the lowering
            const int shotgun = re4_move_shotgun_clips(0), shortOnes = re4_move_shotgun_clips(1);
            re4_log("  finishers: %s holds %d of the shotgun's motions (expected 0, 3 or 8), too short: 0x%x", real, shotgun,
                    shortOnes);
            bad |= (shotgun != 0 && shotgun != 3 && shotgun != 8) || shortOnes ? 0x40000 : 0;
            const bool shouldered = re4_move_tmp_shouldered() != 0;         // patch 0985, the shotgun's camera
            re4_move_set(0);
            const bool off = re4_move_tmp_aim(0xB, 1, game) == game;
            re4_log("  finishers: %s %s the TMP's aim before the chest (%d of 3, drawn into it: %s, lowered from "
                    "it: %s, the shotgun's camera: %s), other guns and the movements off the game's: %s", real,
                    held ? "holds" : "has not", held, drawn ? "yes" : "no", lowered ? "yes" : "no",
                    shouldered ? "yes" : "no",
                    other && off ? "yes" : "no");
            bad |= (held == 0 || held == 3) && (held == 3 || (!drawn && !lowered)) && shouldered == (held == 3) && other && off ? 0 : 0x100000;
        }
        // camera.cfg [move] (the Studio's movement): its defaults without a file, and a file's parsed and clamped
        {
            re4cam::Tuning t;
            re4cam::defaults(&t);
            const char cfg[] = "[follow]\ndistance = 2000\n[move]\nwalk = 80\njog = 300\nturn = 120\n"
                               "dodge_style = 1\nroll_running = 0\nbullet_time = 500\nbullet_slow = 33\n";
            const bool ok = re4cam::parse(cfg, sizeof(cfg) - 1, &t);
            const bool good = ok && fabsf(t.walk - 0.8f) < 1e-4f && fabsf(t.jog - 2.0f) < 1e-4f &&
                              fabsf(t.turn - 1.2f) < 1e-4f && t.sprint == 1.0f && t.dodgeStyle == 1 &&
                              t.rollRunning == 0 && t.bullet == 300.0f && fabsf(t.bulletSlow - 0.33f) < 1e-4f;
            re4cam::Tuning d;
            re4cam::defaults(&d);
            int every = 0;
            float plSpeed = 0.0f;
            re4_bullet_time(&every, &plSpeed);  // no bullet time: the game's own slow mode
            const int moved = re4_weapon_step_test(2), moved3 = re4_weapon_step_test(3);  // patch 1018: each frame
            re4_log("  bullet time: Leon's weapon moves in %d and %d of 12 frames", moved, moved3);
            bad |= moved == 12 && moved3 == 12 ? 0 : 0x80000;
            const bool calm = d.bullet == 75.0f && d.bulletSlow == 0.5f && every == 3 && plSpeed == 0.6f &&
                              re4_bullet_share() == 1.0f;
            re4_log("  bullet time: %.0f frames (500 clamped), enemies %.0f %%; defaults %.0f frames %.0f %%, outside "
                    "it the game's slow %d / %.1f: %s", (double) t.bullet, (double) (t.bulletSlow * 100.0f),
                    (double) d.bullet, (double) (d.bulletSlow * 100.0f), every, (double) plSpeed, calm ? "ok" : "WRONG");
            bad |= calm ? 0 : 0x80000;
            re4_log("  move tuning: walk %.0f %%, jog %.0f %% (300 clamped), turn %.0f %%, style %d, roll running %d: "
                    "%s", (double) (t.walk * 100.0f), (double) (t.jog * 100.0f), (double) (t.turn * 100.0f),
                    t.dodgeStyle, t.rollRunning, good ? "ok" : "WRONG");
            bad |= good ? 0 : 0x80000;
        }
        // the crouching (port/tools/crouch_moves.py, 03.12.2026): none or the stand, the walk and both switches
        const int crouch = re4_move_crouch_clips();
        re4_log("  finishers: %s holds %d crouching motions (expected 0 or 4)", real, crouch);
        bad |= crouch != 0 && crouch != 4 ? 0x40000 : 0;
        // the hand grenade (port/tools/grenade_moves.py, 04.12.2026): none or the draw, three aims and the throw
        const int gren = re4_move_grenade_clips();
        re4_log("  finishers: %s holds %d grenade motions (expected 0, 5 or 6)", real, gren);
        bad |= gren != 0 && gren != 5 && gren != 6 ? 0x40000 : 0;
        // the handguns' magazine (port/tools/re9_pistol_reloads.py, 26.12.2026): none or 2 sets x 2 kinds x 3 levels
        const int mags = re4_move_reload_mags();
        re4_log("  finishers: %s holds %d magazine ways (expected 0, 6 or 12)", real, mags);
        bad |= mags != 0 && mags != 6 && mags != 12 ? 0x40000 : 0;
        re4_mod_move_path_set("");
        unsigned l0 = 0, c0 = 0, s0 = 0;
        bad |= re4_move_dodge(0, &l0, &c0, &s0) ? 0x80000 : 0;
        bad |= re4_move_count() != 0 ? 0x40000 : 0;
    }
    // Leon's fists and feet (fists_pack.py; RE4_TEST_FISTS_DAT=path): the library, the combo's defaults, fists.cfg
    // Dr. Salvador's skin for every room (salvador_skin.py; RE4_TEST_SALVADOR_DAT=path)
    if (const char* real = getenv("RE4_TEST_SALVADOR_DAT")) {
        re4_mod_salvador_path_set(real);
        const int points = re4_salvador_probe();
        re4_log("  finishers: %s: Dr. Salvador's skin of %d points", real, points);
        bad |= points < 100 || points > 40000 ? 0x200000 : 0;
        bad |= re4_salvador_damage_probe() != 1 || re4_salvador_probe() != points ? 0x200000 : 0;
        re4_mod_salvador_path_set("");
    }
    // all of a campaign's packs at once, as the start reads them (mod_preload.cpp; RE4_TEST_KEPT=folder with their files)
    if (const char* kept = getenv("RE4_TEST_KEPT")) {
        const std::string k = std::string(kept) + "/";
        re4_mod_move_path_set((k + "move.dat").c_str());
        re4_mod_fists_path_set((k + "fists.dat").c_str());
        re4_mod_react_path_set((k + "react.dat").c_str());
        re4_mod_finish_path_set((k + "finish.dat").c_str());
        re4_mod_melee_path_set((k + "melee.dat").c_str());
        re4_mod_salvador_path_set((k + "salvador.dat").c_str());
        re4_weapon_sound_path_set((k + "weapons.dat").c_str());
        bad |= re4_mod_preload_all("the packs") != 0 ? 0x200000 : 0;
        bad |= re4_mod_preload_all("a room") != 0 ? 0x200000 : 0;
        re4_mod_move_path_set("");
        re4_mod_fists_path_set("");
        re4_mod_react_path_set("");
        re4_mod_finish_path_set("");
        re4_mod_melee_path_set("");
        re4_mod_salvador_path_set("");
        re4_weapon_sound_path_set("");
        re4_mod_preload_all("without packs");
    }
    // item models of a pack (mod_items.py; RE4_TEST_ITEMS_DAT=path[:path..]): every row a model with points, then the game's
    // own reader is fed a file that is none (it must be left alone)
    if (const char* real = getenv("RE4_TEST_ITEMS_DAT")) {
        char list[4096];
        snprintf(list, sizeof(list), "%s", real);
        for (char* f = strtok(list, ":"); f; f = strtok(0, ":")) {
            re4_mod_items_path_set(f);
        }
        const int rows = re4_mod_items_probe(-1, 0, 0);
        int good = 0, worn = 0;
        for (int i = 0; i < rows; i++) {
            int item = 0, kind = 0;
            const int points = re4_mod_items_probe(i, &item, &kind);
            re4_log("  finishers: item 0x%02x kind %d: %d points", item, kind, points);
            good += points > 20 && points < 40000;
            worn += kind == 3;
        }
        bad |= rows < 1 || good != rows ? 0x200000 : 0;
        // its name and text only with a pack that has it, only in the items' tables
        const unsigned short* name = re4_backpack_text(0x11, 3, 256, 5);
        bad |= (worn != 0) != (name != 0) || (name && name[0] != 0x80 + 39 + 12) || re4_backpack_text(0x11, 3, 40, 5) ||
               re4_backpack_text(0x12, 3, 256, 5) ? 0x200000 : 0;
    }
    bad |= re4_hunk_test() || re4_krauser_timer_test() || re4_music_calm_test() || re4_challenge_test() || re4_challenge_foes_test() || re4_dogs_test() ? 0x200000 : 0;
    if (!getenv("RE4_TEST_FISTS_DAT")) {
        bad |= re4_plays_test() ? 0x200000 : 0;  // who plays with Leon's moves (below with the pack's own of HUNK)
    }
    if (const char* real = getenv("RE4_TEST_FISTS_DAT")) {
        re4_mod_fists_path_set(real);
        bad |= re4_plays_test() ? 0x200000 : 0;
        const int c = re4_fists_count();
        re4_log("  finishers: %s: %d strikes, %d blows in the combo (expected 4)", real, c & 0xFF, c >> 8);
        bad |= (c & 0xFF) < 4 || (c >> 8) != 4 ? 0x200000 : 0;
        // the counter kick (after a perfect dodge while aiming): kCounterClip by default
        const int counter = re4_fists_counter_row();
        re4_log("  finishers: %s: the counter kick row %d", real, counter);
        bad |= counter < 0 ? 0x200000 : 0;
        // RE6's clips played by their names (re6_moves_pack.py; dodge.cpp, fists.cpp, locomotion.cpp): none or all 24,
        // each one's frames in order
        {
            static const char* const kNames[] = {"dv_f", "dv_b", "dv_l", "dv_r", "dv_f_ar", "dv_b_ar", "dv_l_ar", "dv_r_ar",
                                                 "gu_f", "gu_l", "gu_r", "gu_bl", "gu_br", "gu_f_ar", "gu_l_ar", "gu_r_ar",
                                                 "gu_bl_ar", "gu_br_ar", "gu_up", "mv_tackle", "mv_back", "id_b", "id_c",
                                                 "id_d"};
            int have = 0, sane = 0;
            for (const char* name : kNames) {
                unsigned last = 0, safe = 0, cancel = 0;
                if (re4_fists_clip(name, &last, &safe, &cancel)) {
                    have++;
                    sane += last >= 10 && last <= 120 && safe <= cancel && cancel <= last;
                }
            }
            re4_log("  finishers: %s: %d of RE6's clips by name (%d with sane frames; expected 0 or 24)", real, have, sane);
            bad |= (have != 0 && have != 24) || sane != have ? 0x200000 : 0;
            // the weapon switch (quick_slots.cpp; weapon_switch_pack.py): none or all 4, the start before the weapon's frame
            int sw = 0;
            for (const char* name : {"sw_hg_off", "sw_hg_on", "sw_lg_off", "sw_lg_on"}) {
                unsigned last = 0, hit = 0, start = 0;
                sw += re4_fists_clip(name, &last, &hit, &start) && start < hit && hit < last && last <= 60;
                re4_log("  finishers: %s: %u from %u, the weapon on %u", name, last, start, hit);
            }
            bad |= sw != 0 && sw != 4 ? 0x200000 : 0;
        }
        // aiming from the floor (lying.cpp; re6_moves_pack.py --ground): none or all 15 clips, the pose on a skeleton
        {
            int have = 0;
            for (const char* name : {"la_aim", "la_aim_ar", "la_f", "la_b", "la_l", "la_r", "la_f_ar", "la_b_ar", "la_l_ar",
                                     "la_r_ar", "gr_l", "gr_r", "gr_l_ar", "gr_r_ar", "gr_b"}) {
                unsigned last = 0, safe = 0, cancel = 0;
                have += re4_fists_clip(name, &last, &safe, &cancel) && last >= 10 && last <= 120 && safe <= cancel && cancel <= last;
            }
            re4_log("  finishers: %s: %d clips on the floor (expected 0 or 15)", real, have);
            bad |= have != 0 && have != 15 ? 0x200000 : 0;
            const char* bones = getenv("RE4_TEST_SKELETON");
            if (have && bones) {
                const int lie = re4_lie_probe(bones);
                bad |= lie ? 0x200000 : 0;
            }
        }
        char dir[] = "/tmp/re4-fists-test-XXXXXX";
        if ((c >> 8) == 4 && mkdtemp(dir)) {
            char copy[128], cfg[128];
            snprintf(copy, sizeof(copy), "%s/fists.dat", dir);
            snprintf(cfg, sizeof(cfg), "%s/fists.cfg", dir);
            FILE* in = fopen(real, "rb");
            FILE* out = fopen(copy, "wb");
            static char buf[1 << 16];
            size_t got;
            while (in && out && (got = fread(buf, 1, sizeof(buf), in)) > 0) {
                fwrite(buf, 1, got, out);
            }
            if (in) fclose(in);
            if (out) fclose(out);
            if (FILE* f = fopen(cfg, "wb")) {
                fputs("[strike 2]\nclip = re6_AcA_107\n[strike 3]\nclip = none\n[strike 4]\nclip = nothing_such\n"
                      "[counter]\nclip = none\n", f);
                fclose(f);
            }
            const int row1 = re4_fists_slot_row(1);
            re4_mod_fists_path_set(copy);
            const int c2 = re4_fists_count();
            const int r1 = re4_fists_slot_row(1), r2 = re4_fists_slot_row(2), r3 = re4_fists_slot_row(3);
            re4_log("  finishers: with fists.cfg: %d blows (expected 2), blow 2 row %d (was %d), 3 and 4: %d %d", c2 >> 8,
                    r1, row1, r2, r3);
            bad |= (c2 >> 8) != 2 || r1 < 0 || r1 == row1 || r2 != -1 || r3 != -1 ? 0x400000 : 0;
            re4_log("  finishers: with fists.cfg [counter] clip = none: counter row %d (expected -1)",
                    re4_fists_counter_row());
            bad |= re4_fists_counter_row() != -1 ? 0x400000 : 0;
            remove(cfg);
            remove(copy);
            rmdir(dir);
        }
        re4_mod_fists_path_set("");
        bad |= re4_fists_count() != 0 ? 0x200000 : 0;
    }
    // the Ganados' remake reactions (re9_finisher_pack.py --react; RE4_TEST_REACT_DAT=path)
    if (const char* real = getenv("RE4_TEST_REACT_DAT")) {
        re4_mod_react_path_set(real);
        const int n = re4_react_count();
        // the defaults (18 flinches; since 02.12.2026 also the head stagger's 3; since 03.12.2026 the attacks' 3 swings
        // and 1 chainsaw's), the library's own not among them
        const int swings = re4_react_zone_count(14), saws = re4_react_zone_count(15);
        const int flinches = n - swings - saws;
        re4_log("  finishers: %s: %d reactions in play (expected 18 or 21), %d for the head; attacks %d swings, %d "
                "chainsaw's", real, flinches, re4_react_zone_count(12), swings, saws);
        bad |= flinches != 18 && flinches != 21 ? 0x80000 : 0;
        bad |= (swings || saws) && (swings != 3 || saws != 1) ? 0x80000 : 0;
        if (saws) {
            // the chainsaw's swing in the game's place: a stand-in Ganado (the chainsaw's has no motion check), the
            // game's sequence 60 keys with its blow (Free 1) on 30..39 and the swing set from key 20
            static unsigned long long fake[256];
            static unsigned short game[2 + 2 * 60];
            memset(game, 0, sizeof(game));
            game[0] = 60;
            re4ganado::Key* g = (re4ganado::Key*) (game + 2);
            for (int i = 0; i < 60; i++) {
                g[i].frame = (unsigned short) (i * 64);
                g[i].free_ = i >= 30 && i <= 39 ? 1 : 0;
            }
            void* mot = (void*) 0x1234;
            void* seq = game;
            int flag = 1, start = 20;
            re4_react_set(1);  // the app's "Remake reactions" (an earlier test's aim words turned it off)
            re4_ganado_attack(fake, 1, &mot, &seq, &flag, &start);
            const unsigned short* out = (const unsigned short*) seq;
            const re4ganado::Key* k = out != game ? (const re4ganado::Key*) (out + 2) : 0;
            int first = -1, count = 0;
            for (int i = 0; k && i < out[0]; i++) {
                if (k[i].free_ & 1) {
                    first = first < 0 ? i : first;
                    count++;
                }
            }
            // (06.12.2026, DevJunior: the chainsaw's own animations outside the clash) the game's swing stays
            re4_log("  finishers: the chainsaw's swing: %s (expected the game's), blow keys %d from %d, start %d",
                    mot == (void*) 0x1234 ? "the game's" : "the remake's", count, first, start);
            bad |= mot != (void*) 0x1234 || seq != game || start != 20 ? 0x400000 : 0;
        }
        // melee/ganado.cfg next to a copy (runtime/ganado_cfg.h): one zone with a clip of the library, one off
        char dir[] = "/tmp/re4-ganado-test-XXXXXX";
        if (n == 21 && mkdtemp(dir)) {
            char copy[128], cfg[128];
            snprintf(copy, sizeof(copy), "%s/react.dat", dir);
            snprintf(cfg, sizeof(cfg), "%s/ganado.cfg", dir);
            FILE* in = fopen(real, "rb");
            FILE* out = fopen(copy, "wb");
            static char buf[1 << 16];
            size_t got;
            while (in && out && (got = fread(buf, 1, sizeof(buf), in)) > 0) {
                fwrite(buf, 1, got, out);
            }
            if (in) fclose(in);
            if (out) fclose(out);
            if (FILE* f = fopen(cfg, "wb")) {
                fputs("[react body_front]\nclips = w5300_0100_body_small_F_verA, no_such_clip\nspeed = 150\n"
                      "[react leg_left]\non = 0\n", f);
                fclose(f);
            }
            re4_mod_react_path_set(copy);
            const int body = re4_react_zone_count(0), leg = re4_react_zone_count(7), all = re4_react_count();
            const int attacks = re4_react_zone_count(14) + re4_react_zone_count(15);
            re4_log("  finishers: with ganado.cfg: body_front %d (expected 1), leg_left %d (0), %d in play (18)", body,
                    leg, all - attacks);
            bad |= body != 1 || leg != 0 || all - attacks != 18 ? 0x100000 : 0;
            remove(cfg);
            remove(copy);
            rmdir(dir);
        }
        // one on the floor crawls to Leon (RE4_TEST_CRAWL_BONES: a Ganado's parts; the react.dat with test_up / test_down)
        if (const char* bones = getenv("RE4_TEST_CRAWL_BONES")) {
            re4_react_set(1);
            const char* out = getenv("RE4_TEST_CRAWL_OUT");
            const int gait = re4_gait_probe();
            re4_log("  finishers: the Ganados' remake stands, walks and runs: %s (0x%x)", gait ? "FAILED" : "ok", gait);
            bad |= gait ? 0x4000000 : 0;
            const int crawl = re4_crawl_probe(bones, out ? out : "/dev/null");
            if (crawl) {
                re4_log("  finishers: the crawl failed 0x%x", crawl);
                bad |= 0x2000000;
            }
        }
        re4_mod_react_path_set("");
        bad |= re4_react_count() != 0 ? 0x80000 : 0;
    }
    // the remake branch's Leon (studio_remod_check remake ...; RE4_TEST_REMAKE_LEON=path): read, textures placed, the
    // bind pose skinned back onto itself (his height in metres)
    if (const char* real = getenv("RE4_TEST_REMAKE_LEON")) {
        int nb = 0, nv = 0, nt = 0, ntx = 0;
        float h = 0;
        const int ok = re4_remake_leon_test(real, &nb, &nv, &nt, &ntx, &h);
        re4_log("  finishers: %s: remake Leon %s, %d bones, %d vertices, %d triangles, %d textures, %.3f m tall", real,
                ok ? "read" : "NOT read", nb, nv, nt, ntx, h);
        bad |= !ok || nb < 50 || nv < 1000 || h < 1.5f || h > 2.1f ? 0x1000000 : 0;
    }
    report("finishers", bad == 0);
}

// "Skip intro logos" (patch 0905; runtime/aim_options.cpp): the second settings word's bit 28 switches it, the other
// bits of that word leave it alone
extern "C" void re4_aim_set(int bits);
extern "C" int re4_skip_intro(void);
static void testSkipIntro()
{
    int bad = 0;
    const int second = (int) 0x80000000u;
    if (re4_skip_intro() != 0) bad |= 1;  // nothing sent: the game's logos
    re4_aim_set(second | (1 << 28));
    if (re4_skip_intro() != 1) bad |= 2;
    re4_aim_set(second | (1 << 24) | (1 << 27));
    if (re4_skip_intro() != 0) bad |= 4;
    re4_aim_set(second);
    if (bad) {
        re4_log("  skipintro: failed checks 0x%x", bad);
    }
    report("skipintro", bad == 0);
}

// The third aim word (the app's "Knife aim speed", runtime/aim_options.cpp): taken apart from the second (the weapon
// on the back, "Skip intro logos" stay as they were) and from the "Aim speed", which holds without Leon or the knife.
extern "C" float re4_aim_speed(void);
static void testKnifeSpeed()
{
    int bad = 0;
    const int second = (int) 0x80000000u;
    re4_aim_set(second | (1 << 28));
    re4_aim_set(150 << 8);
    re4_aim_set((int) 0xC0000000u | 250);
    if (re4_skip_intro() != 1) bad |= 1;           // the third word left the second's bits alone
    if (fabsf(re4_aim_speed() - 1.5f) > 1e-4f) bad |= 2;  // no knife in hand: the "Aim speed"
    re4_aim_set((int) 0xC0000000u | 0);
    re4_aim_set(100 << 8);
    re4_aim_set(second);
    if (fabsf(re4_aim_speed() - 1.0f) > 1e-4f) bad |= 4;
    if (bad) {
        re4_log("  knifespeed: failed checks 0x%x", bad);
    }
    report("knifespeed", bad == 0);
}

// Ashley's pistol (runtime/ashley_gun.cpp, patch 0911): the second aim word's bit 29 switches it (logged), the other
// bits of that word stay theirs; her magazine fills after her pistol's reload time.
extern "C" int re4_ashley_ammo_after(int left, int mag, int reload, int rest);
extern "C" int re4_ashley_gun_selftest(void);
extern "C" int re4_ashley_fight_probe(const char* path, const char* bones, const char* out);
extern "C" int re4_vest_selftest(void);  // runtime/vest.cpp (patch 1023)
extern "C" int re4_backpack_hide_test(void);  // runtime/mod_items.cpp (patch 1043)
int re4_act_own_label(int box, int lang, const unsigned short* own, unsigned short* out);  // act_btn.cpp (patch 1017)
static void testActLabels()
{
    // "Remate" / "ROMPER" by the game's own label's letters; none for Japanese
    const unsigned short small[] = {0, 0x80 + 39 + 15, 0x80 + 65, 0x80 + 65 + 19, 1}, big[] = {0, 0x80 + 39 + 10, 0x80 + 39 + 8, 1};
    unsigned short t[24];
    int bad = 0;
    if (re4_act_own_label(0, 5, small, t) != 8 || t[0] != 0 || t[1] != 0x80 + 39 + 17 || t[2] != 0x80 + 65 + 4 ||
        t[6] != 0x80 + 65 + 4 || t[7] != 1) bad |= 1;
    if (re4_act_own_label(1, 5, big, t) != 8 || t[1] != 0x80 + 39 + 17 || t[2] != 0x80 + 39 + 14 || t[6] != 0x80 + 39 + 17) bad |= 2;
    if (re4_act_own_label(0, 0, big, t) != 0) bad |= 4;
    const int vest = re4_vest_selftest();
    if (vest) {
        re4_log("  actlabels: the armour's levels failed 0x%x", vest);
        bad |= 8;
    }
    const int pack = re4_backpack_hide_test();
    if (pack) {
        re4_log("  actlabels: the backpack hidden and shown failed 0x%x", pack);
        bad |= 16;
    }
    report("actlabels", bad == 0);
}

static void testAshleyGun()
{
    testActLabels();
    int bad = 0;
    const int second = (int) 0x80000000u;
    re4_aim_set(second | (1 << 29) | (1 << 28));
    static char tail[48 * 160];
    re4_log_tail(tail, sizeof tail);
    if (!strstr(tail, "ashley: her pistol on")) bad |= 1;
    if (re4_skip_intro() != 1) bad |= 2;
    re4_aim_set(second | (1 << 28));
    re4_log_tail(tail, sizeof tail);
    if (!strstr(tail, "ashley: her pistol off")) bad |= 4;
    // as the partner: an empty magazine full after its reload, one begun two seconds later, a full one as it is
    if (re4_ashley_ammo_after(0, 8, 71, 70) != 0 || re4_ashley_ammo_after(0, 8, 71, 71) != 8 ||
        re4_ashley_ammo_after(3, 8, 71, 130) != 3 || re4_ashley_ammo_after(3, 8, 71, 131) != 8 ||
        re4_ashley_ammo_after(8, 8, 71, 5) != 8) bad |= 8;
    const int give = re4_ashley_gun_selftest();  // patch 0912: give and take in the case
    if (give) {
        re4_log("  ashleygun: give/take checks failed 0x%x", give);
        bad |= 0x10;
    }
    // her fight (port/tools/ada_partner_pack.py; RE4_TEST_PARTNER_DAT=path, RE4_TEST_PARTNER_BONES=her parts)
    if (const char* real = getenv("RE4_TEST_PARTNER_DAT")) {
        const char* bones = getenv("RE4_TEST_PARTNER_BONES");
        const int fight = bones ? re4_ashley_fight_probe(real, bones, getenv("RE4_TEST_PARTNER_OUT")) : 0;
        if (fight) {
            re4_log("  ashleygun: her fight failed 0x%x", fight);
            bad |= 0x20;
        }
    }
    re4_aim_set(second);
    if (bad) {
        re4_log("  ashleygun: failed checks 0x%x", bad);
    }
    report("ashleygun", bad == 0);
}

// "Gentler QTEs" (0.99.15; game_probe.cpp re4probe_qte_level): Professional's rank for the quick-time events at most
// Normal's start with the switch on, the game's own otherwise and in the other difficulties; the switch's log line
static void testQteLevel()
{
    const int bad = re4probe_qte_level();
    static char tail[48 * 160];
    re4_log_tail(tail, sizeof tail);
    const bool logged = strstr(tail, "qte: gentler quick-time events on (Professional's as Normal's)") != nullptr &&
                        strstr(tail, "qte: a quick-time event of Professional reads rank 10 as 5 (gentler QTEs)") != nullptr;
    if (bad || !logged) {
        re4_log("  qtelevel: failed checks 0x%x%s", bad, logged ? "" : ", no log line");
    }
    report("qtelevel", bad == 0 && logged);
}

// The menu's view distance (runtime/view_distance.cpp, patch 0223; 0.99.18): Normal leaves the game's fog and far plane
// as they are; the shorter levels scale the fog (the end not below 6 m) and end the GPU's fog dense at the far plane;
// Far leaves the fog and moves the far plane out to where it is 95 % dense, never past the fog's end nor nearer than
// the game's own; rooms without fog stay. The village's fog (type 2, -7.1 .. 175 m, far_play_ratio 0.6) and others.
static void testViewFog()
{
    int bad = 0;
    auto near = [](float a, float b) { return fabsf(a - b) <= 1.0f + fabsf(b) * 1e-5f; };
    auto run = [](float f, int dense, int type, float ratio, float s, float e, float out[3]) {
        out[0] = s;
        out[1] = e;
        out[2] = e * (1.0f - ratio) + 1.0f;
        re4_view_fog_at(f, dense, 0, 0.95f, type, ratio, &out[0], &out[1], &out[2]);
    };
    float o[3];
    // Normal: the game's values, bit for bit
    run(1.0f, 1, 2, 0.6f, -7075.0f, 175030.0f, o);
    if (o[0] != -7075.0f || o[1] != 175030.0f || o[2] != 175030.0f * (1.0f - 0.6f) + 1.0f) bad |= 1 << 0;
    // no fog: any level leaves it
    run(0.35f, 1, 0, 0.0f, 0.0f, 0.0f, o);
    if (o[0] != 0.0f || o[1] != 0.0f) bad |= 1 << 1;
    run(1.5f, 1, 0, 0.6f, 100.0f, 1000.0f, o);
    if (o[0] != 100.0f || o[1] != 1000.0f || o[2] != 1000.0f * (1.0f - 0.6f) + 1.0f) bad |= 1 << 2;
    // Short: the room's end halved, the far plane from it, the GPU's fog ends there
    run(0.5f, 1, 2, 0.6f, -7075.0f, 175030.0f, o);
    if (!near(o[2], 87515.0f * 0.4f + 1.0f) || !near(o[1], o[2]) || !near(o[0], -7075.0f * 0.5f * (o[1] / 87515.0f)))
        bad |= 1 << 3;
    // ... without the dense fog (measurements): the scaled room fog itself
    run(0.5f, 0, 2, 0.6f, -7075.0f, 175030.0f, o);
    if (!near(o[1], 87515.0f) || !near(o[2], 87515.0f * 0.4f + 1.0f)) bad |= 1 << 4;
    // Very short: an event's short fog (6 m, far plane at 2.4 m) keeps 6 m, its far plane stays
    run(0.35f, 1, 5, 0.6f, -50.0f, 6000.0f, o);
    if (!near(o[1], 6000.0f) || !near(o[2], 2401.0f)) bad |= 1 << 5;
    // ... a 20 m fog (7 m at 35 %): dense at 6 m, not at its far plane of 2.8 m
    run(0.35f, 1, 5, 0.6f, 0.0f, 20000.0f, o);
    if (!near(o[1], 6000.0f) || !near(o[2], 7000.0f * 0.4f + 1.0f)) bad |= 1 << 6;
    // Far (since 1.0.0, 160 %): the fog's end times 1.6, its start the room's, the far plane where that linear fog
    // is 95 % dense (the village)
    run(1.6f, 1, 2, 0.6f, -7075.0f, 175030.0f, o);
    if (o[0] != -7075.0f || !near(o[1], 175030.0f * 1.6f) ||
        !near(o[2], -7075.0f + 0.95f * (175030.0f * 1.6f + 7075.0f) + 1.0f)) bad |= 1 << 7;
    // ... an exp2 fog (type 5, the forest): 95 % at sqrt(log2(20) / 8) of the way
    run(1.6f, 1, 5, 0.6f, -1100.0f, 106900.0f, o);
    if (!near(o[2], -1100.0f + sqrtf(log2f(20.0f) / 8.0f) * (106900.0f * 1.6f + 1100.0f) + 1.0f) ||
        !near(o[1], 106900.0f * 1.6f) || o[0] != -1100.0f) bad |= 1 << 8;
    // ... a room that already drew to its fog's end (far_play_ratio 0, the castle): an exp fog is 95 % dense at 54 %
    // of the longer way, short of the game's far plane, which stays; the fog ends further out
    run(1.6f, 1, 4, 0.0f, -1700.0f, 508600.0f, o);
    if (o[2] != 508600.0f + 1.0f || !near(o[1], 508600.0f * 1.6f)) bad |= 1 << 9;
    // ... a reverse exp fog (dense only near its end; ratio 0.1): out to 95 % of the longer fog, short of its end
    run(1.6f, 1, 6, 0.1f, 0.0f, 100000.0f, o);
    if (!near(o[2], (1.0f + log2f(0.95f) / 8.0f) * 160000.0f + 1.0f) || o[2] > 160001.0f) bad |= 1 << 10;
    // ... 0.99.18's Far (farMode 2, measurements): the room's fog, only the far plane out
    o[0] = -7075.0f; o[1] = 175030.0f; o[2] = 175030.0f * 0.4f + 1.0f;
    re4_view_fog_at(1.5f, 1, 2, 0.95f, 2, 0.6f, &o[0], &o[1], &o[2]);
    if (o[1] != 175030.0f || !near(o[2], -7075.0f + 0.95f * 182105.0f + 1.0f)) bad |= 1 << 13;
    // the curves: no fog at the start, all at the end, 95 % for each type where GX's formula says
    const int types[] = {2, 4, 5, 6, 7};
    for (int t : types) {
        if (!near(re4_view_fog_reach(t, 1000.0f, 101000.0f, 0.0f), 1000.0f) ||
            !near(re4_view_fog_reach(t, 1000.0f, 101000.0f, 1.0f), 101000.0f)) bad |= 1 << 11;
        const float x = (re4_view_fog_reach(t, 1000.0f, 101000.0f, 0.95f) - 1000.0f) / 100000.0f;
        float d = 0.0f;
        switch (t) {
        case 2: d = x; break;
        case 4: d = 1.0f - exp2f(-8.0f * x); break;
        case 5: d = 1.0f - exp2f(-8.0f * x * x); break;
        case 6: d = exp2f(-8.0f * (1.0f - x)); break;
        case 7: d = exp2f(-8.0f * (1.0f - x) * (1.0f - x)); break;
        }
        if (fabsf(d - 0.95f) > 0.001f) bad |= 1 << 12;
    }
    if (bad) {
        re4_log("  viewfog: failed checks 0x%x", bad);
    }
    report("viewfog", bad == 0);
}

// Quick-time events by a tap (runtime/qte_touch.cpp; game_probe.cpp re4probe_qte_touch): the
// prompt's buttons for two frames, nothing for doors, in sub screens or without a prompt; the log line
static void testQteTouch()
{
    const int bad = re4probe_qte_touch();
    static char tail[48 * 160];
    re4_log_tail(tail, sizeof tail);
    const bool logged = strstr(tail, "qte: a tap pressed L+R for the prompt (kind 3)") != nullptr;
    if (bad || !logged) {
        re4_log("  qtetouch: failed checks 0x%x%s", bad, logged ? "" : ", no log line");
    }
    report("qtetouch", bad == 0 && logged);
}

// The shooting gallery's rounds from the disc's own st2_4.rel (1.4.0, runtime/gallery_script.cpp, patch 0288): a made-up
// section with the eight tables at the retail discs' places
extern "C" int re4_gallery_round(const void* data, unsigned size, int level, int state, int** table, int maxTable,
                                 int* words, int maxWords);

static void testGallery()
{
    bool ok = true;
    static const unsigned kTable[8] = {0x04AC, 0x0A70, 0x12AC, 0x1968, 0x2208, 0x2B04, 0x36D8, 0x42E8};
    static const int kRecords[8] = {26, 29, 31, 27, 28, 31, 48, 64};
    static const int kEnd[8] = {4800, 6000, 7500, 7500, 7500, 8400, 7500, 7500};
    static unsigned char data[0x4400];
    memset(data, 0, sizeof(data));
    unsigned at = 0;
    for (int r = 0; r < 8; r++) {
        for (int i = 0; i < kRecords[r]; i++) {
            const int type = i == 1 ? 0xFE : i == 2 ? 5 : i == 3 ? 4 : 0;
            const int rec[9] = {i * 60, type, -3000 + i, 300, -26000 - r, 0, 2, 240, 1};
            const int n = type == 0xFE ? 2 : 9;
            for (int k = 0; k < n; k++) {
                // the last record's `begin` instructions (0, one word) fill the round up to its table
                if (i == kRecords[r] - 1 && k == 6) {
                    at = kTable[r] - 3 * 4;
                }
                putBe32(data + at, (unsigned) rec[k]);
                at += 4;
            }
        }
        CHECK(at == kTable[r]);
        putBe32(data + at, (unsigned) kRecords[r]);
        putBe32(data + at + 4, (unsigned) kEnd[r]);
        at += 8 + 4 * (unsigned) kRecords[r];
    }
    int* table[66];
    static int words[1024];
    for (int r = 0; r < 8; r++) {
        const int n = re4_gallery_round(data, sizeof(data), r / 2 + 1, r % 2 + 1, table, 66, words, 1024);
        CHECK(n == kRecords[r]);
        if (n != kRecords[r]) {
            continue;
        }
        CHECK((int) (long) table[0] == kRecords[r] && (int) (long) table[1] == kEnd[r]);
        CHECK(table[2][0] == 0 && table[2][2] == -3000 && table[2][4] == -26000 - r && table[2][8] == 1);
        CHECK(table[3][0] == 60 && table[3][1] == 0xFE);
        CHECK(table[4][1] == 6);  // the bonus target: 5 there, 6 in the port's code
        CHECK(table[5][1] == 4);
        CHECK(table[1 + n][0] == 60 * (n - 1));
    }
    // too little room, another section, one record damaged: nothing taken
    CHECK(re4_gallery_round(data, sizeof(data), 4, 2, table, 65, words, 1024) == 0);
    CHECK(re4_gallery_round(data, sizeof(data), 4, 2, table, 66, words, 100) == 0);
    CHECK(re4_gallery_round(data, 0x1000, 4, 2, table, 66, words, 1024) == 0);
    CHECK(re4_gallery_round(0, 0, 1, 1, table, 66, words, 1024) == 0);
    putBe32(data + 5 * 4, 7);  // an instruction the targets do not know
    CHECK(re4_gallery_round(data, sizeof(data), 1, 1, table, 66, words, 1024) == 0);
    CHECK(re4_gallery_round(data, sizeof(data), 1, 2, table, 66, words, 1024) == 29);
    report("gallery", ok);
}

// Shaking an enemy off with the mouse (1.4.0, runtime/struggle.cpp; game_probe.cpp re4probe_struggle)
static void testStruggle()
{
    const int bad = re4probe_struggle();
    if (bad) {
        re4_log("  struggle: failed checks 0x%x", bad);
    }
    report("struggle", bad == 0);
}

// Automatic QTEs, the cheat switch (runtime/qte_touch.cpp re4_qte_auto; game_probe.cpp
// re4probe_qte_auto): the prompt's buttons by themselves, not the player's own prompts
static void testQteAuto()
{
    const int bad = re4probe_qte_auto();
    static char tail[48 * 160];
    re4_log_tail(tail, sizeof tail);
    const bool logged = strstr(tail, "qte: automatic, L+R pressed for the prompt (kind 3)") != nullptr;
    if (bad || !logged) {
        re4_log("  qteauto: failed checks 0x%x%s", bad, logged ? "" : ", no log line");
    }
    report("qteauto", bad == 0 && logged);
}

// The place for the mods' character archives (runtime/mod_place.cpp, patch 0914); it stays taken for the rest of the
// test process (re4_game_top raised): run late.
extern "C" int re4_mod_place_selftest(void);
static void testModPlace()
{
    const int bad = re4_mod_place_selftest();
    if (bad) {
        re4_log("  modplace: failed checks 0x%x", bad);
    }
    report("modplace", bad == 0);
}

// The radio call's face (runtime/codec_call.cpp): its animation as game/shape.cpp reads it; in the mods' place
extern "C" int re4_codec_face_selftest(void);
static void testCodecFace()
{
    const int bad = re4_codec_face_selftest();
    if (bad) {
        re4_log("  codecface: failed checks 0x%x", bad);
    }
    report("codecface", bad == 0);
    report("carry room", re4_carry_room_test() == 0);
}

// The grenade's throw arc (runtime/grenade_arc.cpp): the game's throw speed, aimed higher farther
extern "C" int re4_grenade_arc_selftest(void);
static void testGrenadeArc()
{
    const int bad = re4_grenade_arc_selftest();
    report("grenadearc", bad == 0);
}

// The case's auto sort (runtime/case_sort.cpp, patch 0973)
extern "C" int re4_case_sort_selftest(void);
static void testCaseSort()
{
    const int bad = re4_case_sort_selftest();
    if (bad) {
        re4_log("  casesort: failed checks 0x%x", bad);
    }
    report("casesort", bad == 0);
}

// Two players (runtime/netplay.cpp, net_link.cpp): a figure's pose there and back; two connections on this machine with
// every third message lost: they find each other, what must arrive does so once and in order, a third one is not let in,
// the end of one is noticed, and meeting again starts anew
extern "C" int re4_net_selftest(void);
int re4_net_mods_selftest(void);  // net_mods.cpp
static bool netUntil(Re4NetLink* l, int state)
{
    for (int i = 0; i < 400 && re4_net_state(l) != state; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return re4_net_state(l) == state;
}
static void testNetplay()
{
    int bad = re4_net_selftest();
    const unsigned port = 28000 + (unsigned) getpid() % 20000;
    const uint32_t here = 0x7F000001u;
    Re4NetLink* host = re4_net_open(1, port, here);
    Re4NetLink* guest = re4_net_open(0, port, here);
    if (!netUntil(host, kNetTogether) || !netUntil(guest, kNetTogether)) bad |= 0x1000;
    if (re4_net_session(host) == 0 || re4_net_session(host) != re4_net_session(guest)) bad |= 0x2000;
    // the byte that is always up to date, without any frame of the game (the room before the game)
    re4_net_say(host, 5);
    for (int i = 0; i < 200 && re4_net_heard(guest) != 5; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    if (re4_net_heard(guest) != 5 || re4_net_heard(host) != 0) bad |= 0x80;
    re4_net_say(host, 0);
    for (int i = 0; i < 200 && re4_net_heard(guest) != 0; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    if (re4_net_heard(guest) != 0) bad |= 0x80;
    re4_net_lose(host, 3);
    re4_net_lose(guest, 3);
    Re4NetLink* third = re4_net_open(0, port, here);
    for (int i = 0; i < 60; i++) {
        const int v = i * 7;
        if (!re4_net_send_sure(i & 1 ? host : guest, &v, sizeof v)) bad |= 0x4000;
        re4_net_send(host, "stale", 5);
    }
    static uint8_t buf[kNetMaxData];
    int next[2] = {0, 1}, stale = 0;
    for (int t = 0; t < 1200 && (next[0] < 60 || next[1] < 60); t++) {
        for (int side = 0; side < 2; side++) {  // 0: what the guest sent, at the host
            int n;
            while ((n = re4_net_receive(side ? guest : host, buf)) > 0) {
                if (n == 5) {
                    stale++;
                    continue;
                }
                int v;
                memcpy(&v, buf, sizeof v);
                if (n != sizeof v || v != next[side] * 7) bad |= 0x8000;
                next[side] += 2;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (next[0] != 60 || next[1] != 61 || stale == 0) bad |= 0x10000;
    if (re4_net_state(third) != kNetLooking) bad |= 0x20000;
    re4_net_close(third);
    const unsigned before = re4_net_session(host);
    re4_net_close(guest);
    if (!netUntil(host, kNetLooking)) bad |= 0x40000;
    re4_net_lose(host, 0);
    guest = re4_net_open(0, port, here);
    if (!netUntil(guest, kNetTogether) || re4_net_session(guest) == before) bad |= 0x80000;
    re4_net_close(guest);
    re4_net_close(host);
    // one from another address asks, is let in and never says a word again: the next one must not wait for minutes
    // (DevJunior's two reports of 25.12.2026)
    {
        host = re4_net_open(1, port + 1, here);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const int s = socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(0x7F000002u);
        const uint32_t ask[4] = {0x4D324543u, 7u, 4711u, 0u};
        if (bind(s, (sockaddr*) &a, sizeof a) != 0) bad |= 0x10000000;
        a.sin_addr.s_addr = htonl(here);
        a.sin_port = htons((uint16_t) (port + 1));
        if (sendto(s, ask, sizeof ask, 0, (sockaddr*) &a, sizeof a) != sizeof ask) bad |= 0x10000000;
        if (!netUntil(host, kNetTogether) || re4_net_session(host) != 4711u) bad |= 0x20000000;
        guest = re4_net_open(0, port + 1, here);
        if (!netUntil(guest, kNetTogether) && !netUntil(guest, kNetTogether)) bad |= 0x40000000;
        close(s);
        re4_net_close(guest);
        re4_net_close(host);
    }
    // over the internet: a STUN server of the test's own, the codes exchanged, one in the middle of a message
    {
        const int s = socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(here);
        socklen_t al = sizeof a;
        if (bind(s, (sockaddr*) &a, sizeof a) != 0 || getsockname(s, (sockaddr*) &a, &al) != 0) bad |= 0x100000;
        std::atomic<bool> end{false};
        std::thread stun([&] {
            while (!end) {
                pollfd p{s, POLLIN, 0};
                if (poll(&p, 1, 20) <= 0) continue;
                uint8_t q[64], r[32] = {1, 1, 0, 12};
                sockaddr_in f{};
                socklen_t n = sizeof f;
                if (recvfrom(s, q, sizeof q, 0, (sockaddr*) &f, &n) != 20) continue;
                memcpy(r + 4, q + 4, 16);
                const uint8_t* ip = (const uint8_t*) &f.sin_addr;
                const uint8_t* pt = (const uint8_t*) &f.sin_port;
                r[21] = 0x20, r[23] = 8, r[25] = 1;
                for (int i = 0; i < 2; i++) r[26 + i] = pt[i] ^ q[4 + i];
                for (int i = 0; i < 4; i++) r[28 + i] = ip[i] ^ q[4 + i];
                sendto(s, r, sizeof r, 0, (sockaddr*) &f, n);
            }
        });
        Re4NetLink* h = re4_net_open_far(1, here, ntohs(a.sin_port));
        Re4NetLink* g = re4_net_open_far(0, here, ntohs(a.sin_port));
        Re4NetLink* x = re4_net_open_far(0, here, ntohs(a.sin_port));  // has the host's code, the host not his
        char hc[kNetCode] = "", gc[kNetCode] = "";
        for (int i = 0; i < 300 && (!hc[0] || !gc[0]); i++) {
            re4_net_code(h, hc), re4_net_code(g, gc);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        if (!hc[0] || !gc[0] || re4_net_state(h) != kNetNoCode) bad |= 0x200000;
        const std::string whole = std::string("Mi codigo: ") + hc + " jaja";
        std::string low = gc, wrong = gc;
        for (char& c : low) c = (char) tolower(c);
        wrong[10] = wrong[10] == '7' ? '8' : '7';
        if (re4_net_peer_code(h, wrong.c_str()) || re4_net_peer_code(h, hc) || re4_net_peer_code(h, "CE4-") || re4_net_peer_code(h, "")) bad |= 0x400000;
        if (!re4_net_peer_code(x, whole.c_str()) || !re4_net_peer_code(g, whole.c_str())) bad |= 0x800000;
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        if (re4_net_session(h) || re4_net_session(g)) bad |= 0x1000000;  // one code alone opens nothing
        if (!re4_net_peer_code(h, low.c_str())) bad |= 0x2000000;
        if (!netUntil(h, kNetTogether) || !netUntil(g, kNetTogether) || re4_net_session(h) != re4_net_session(g)) bad |= 0x4000000;
        int v = 77, n = 0;
        re4_net_send_sure(g, &v, sizeof v);
        for (int i = 0; i < 200 && (n = re4_net_receive(h, buf)) == 0; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (n != sizeof v || memcmp(buf, &v, sizeof v) != 0 || re4_net_state(x) == kNetTogether) bad |= 0x8000000;
        re4_net_close(h), re4_net_close(g), re4_net_close(x);
        end = true;
        stun.join();
        close(s);
    }
    if (bad) {
        re4_log("  netplay: failed checks 0x%x (%d, %d, %d)", bad, next[0], next[1], stale);
    }
    const int packs = re4_net_mods_selftest();
    if (packs) re4_log("  netplay: the packs' transfer: failed checks 0x%x", packs);
    report("netplay", bad == 0 && packs == 0);
}

// The cheat button "unlock the extra games" (runtime/cheats.cpp; game_probe.cpp re4probe_cheat_extras)
static void testCheatExtras()
{
    const int bad = re4probe_cheat_extras();
    if (bad) {
        re4_log("  cheatextras: failed checks 0x%x", bad);
    }
    report("cheatextras", bad == 0);
}

// The handcannon's firepower and endless ammo (patch 0146; game_probe.cpp re4probe_handcannon)
extern "C" int re4probe_aim_sight(void);
static void testAimSight()
{
    const int bad = re4probe_aim_sight();
    if (bad) {
        re4_log("  aim sight: failed checks 0x%x", bad);
    }
    report("aim sight", bad == 0);
}

static void testHandcannon()
{
    const int bad = re4probe_handcannon();
    if (bad) {
        re4_log("  handcannon: failed checks 0x%x", bad);
    }
    report("handcannon", bad == 0);
    const int ammo = re4probe_merchant_ammo();
    if (ammo) {
        re4_log("  merchant's ammo: failed checks 0x%x", ammo);
    }
    report("merchant's ammo", ammo == 0);
}

// The app menu's Potato mode (runtime/potato.cpp, patch 0149; game_probe.cpp re4probe_potato)
static void testPotato()
{
    const int bad = re4probe_potato();
    if (bad) {
        re4_log("  potato: failed checks 0x%x", bad);
    }
    report("potato", bad == 0);
}

// Gyro aiming with the harpoon in the boat (runtime/gyro.cpp; game_probe.cpp re4probe_gyro_boat):
// the sight across and up, the boat turning at the sight's limit, not before the aim, the log line
static void testGyroBoat()
{
    const int bad = re4probe_gyro_boat();
    static char tail[48 * 160];
    re4_log_tail(tail, sizeof tail);
    const bool logged = strstr(tail, "gyro: the harpoon's sight moved by the gyroscope") != nullptr;
    if (bad || !logged) {
        re4_log("  gyroboat: failed checks 0x%x%s", bad, logged ? "" : ", no log line");
    }
    report("gyroboat", bad == 0 && logged);
}

// Swipe aiming in the knife stance (runtime/gyro.cpp, 0.99.9; game_probe.cpp re4probe_aim_knife): holding and
// slashing turn, putting it away, the gyro and a sub screen do not; the log line
static void testAimKnife()
{
    const int bad = re4probe_aim_knife();
    static char tail[48 * 160];
    re4_log_tail(tail, sizeof tail);
    const bool logged = strstr(tail, "touch: the knife's aim turned by a swipe") != nullptr;
    if (bad || !logged) {
        re4_log("  aimknife: failed checks 0x%x%s", bad, logged ? "" : ", no log line");
    }
    report("aimknife", bad == 0 && logged);
}

// The processor lines of the performance log (re4_cpu_info.h): the layout of a phone with two kinds
// of cores and of one with three, and a thread's processor time per picture (it computes here)
static void testCpuInfo()
{
    bool ok = true;
    char text[256];
    re4cpu::Layout a30;  // Galaxy A30s: six slow, two fast cores
    a30.count = 8;
    for (int i = 0; i < 8; i++) {
        a30.maxKHz[i] = i < 6 ? 1586000 : 1794000;
    }
    a30.slowest = 1586000;
    a30.fastest = 1794000;
    a30.Describe(text, sizeof(text));
    ok &= strcmp(text, "8 cores: 0-5 at most 1586 MHz, 6-7 at most 1794 MHz") == 0;
    ok &= a30.Kind(0) == 0 && a30.Kind(7) == 2;
    re4cpu::Layout sd;  // Snapdragon 865 (Retroid): four slow, three middle, one fast
    sd.count = 8;
    for (int i = 0; i < 8; i++) {
        sd.maxKHz[i] = i < 4 ? 1804800 : i < 7 ? 2419200 : 2841600;
    }
    sd.slowest = 1804800;
    sd.fastest = 2841600;
    ok &= sd.Kind(3) == 0 && sd.Kind(5) == 1 && sd.Kind(7) == 2;
    re4cpu::Layout alike;  // clocks not readable: every core counts as fast
    alike.count = 4;
    ok &= alike.Kind(1) == 2;
    alike.Describe(text, sizeof(text));
    ok &= strcmp(text, "4 cores, clocks not readable") == 0;
    re4cpu::ThreadUse use;
    use.Picture();
    volatile double x = 0;
    for (int i = 0; i < 2000000; i++) {
        x = x + i * 0.5;
    }
    use.Picture();
    ok &= use.pictures == 1 && use.cpuNs > 0;
    use.Describe(text, sizeof(text));
    ok &= strstr(text, "ms of processor time each") != nullptr && use.pictures == 0;
    // off the slowest cores (KeepOffSlowCores): alike cores and RE4_FAST_CORES=0 leave the thread;
    // this machine's cores, the lower half made slow, on a thread of its own: it may then use the
    // upper half only
    ok &= !re4cpu::KeepOffSlowCores(alike, text, sizeof(text)) && strstr(text, "clocks not readable");
    setenv("RE4_FAST_CORES", "0", 1);
    ok &= !re4cpu::KeepOffSlowCores(a30, text, sizeof(text)) && strstr(text, "RE4_FAST_CORES=0");
    unsetenv("RE4_FAST_CORES");
    const int cores = (int) sysconf(_SC_NPROCESSORS_ONLN);
    if (cores >= 2 && cores <= re4cpu::Layout::kMax) {
        re4cpu::Layout half;
        half.count = cores;
        for (int i = 0; i < cores; i++) {
            half.maxKHz[i] = i < cores / 2 ? 1000000 : 2000000;
        }
        half.slowest = 1000000;
        half.fastest = 2000000;
        bool placed = false, upper = true;
        char where[160] = "";
        std::thread([&] {
            cpu_set_t before;
            CPU_ZERO(&before);
            sched_getaffinity(0, sizeof(before), &before);
            bool all = true;  // a test machine that gives this process every core
            for (int i = 0; i < cores; i++) {
                all &= CPU_ISSET(i, &before) != 0;
            }
            if (!all) {
                placed = upper = true;
                snprintf(where, sizeof(where), "(not every core given to the test)");
                return;
            }
            placed = re4cpu::KeepOffSlowCores(half, where, sizeof(where));
            cpu_set_t now;
            CPU_ZERO(&now);
            sched_getaffinity(0, sizeof(now), &now);
            for (int i = 0; i < cores; i++) {
                upper &= (CPU_ISSET(i, &now) != 0) == (i >= cores / 2);
            }
        }).join();
        ok &= placed && upper;
        if (!placed || !upper) {
            re4_log("  cpuinfo: placement %s", where);
        }
    }
    // three kinds (the Retroid's Snapdragon 865): the render thread on the fastest kind alone, the game thread on
    // the middle kind (06.11.2026); two kinds (A30s) or RE4_PRIME_CORE=0: no prime core
    ok &= re4cpu::HasPrimeCores(sd) && !re4cpu::HasPrimeCores(a30) && !re4cpu::HasPrimeCores(alike);
    // the render thread's cores now (FastestCoresNow): with the clocks a machine allows not readable, the fastest
    // kind of the layout (the Snapdragon 865's core 7); the clocks line names the cores off the slowest kind
    if (re4cpu::AllowedKHz(7) == 0 && re4cpu::CoreOnline(4) && re4cpu::CoreOnline(7)) {
        cpu_set_t best;
        ok &= re4cpu::FastestCoresNow(sd, &best) && CPU_COUNT(&best) == 1 && CPU_ISSET(7, &best);
    }
    re4cpu::DescribeClocks(sd, text, sizeof(text));
    ok &= strstr(text, "cores now:") == text && strstr(text, " 4 ") != nullptr && strstr(text, " 3 ") == nullptr;
    // the render thread's cores as the clocks allow them (RenderPick, 1.1.0): the user's Xiaomi (Snapdragon 8s Gen 4:
    // 0-1 2016, 2-4 3014, 5-6 2803, 7 3206 MHz), the render thread on core 7
    {
        re4cpu::Layout x;
        x.count = 8;
        const unsigned top[8] = {2016000, 2016000, 3014000, 3014000, 3014000, 2803000, 2803000, 3206000};
        for (int i = 0; i < 8; i++) {
            x.maxKHz[i] = top[i];
        }
        x.slowest = 2016000;
        x.fastest = 3206000;
        unsigned allowed[8];
        bool online[8];
        for (int i = 0; i < 8; i++) {
            allowed[i] = top[i];
            online[i] = true;
        }
        cpu_set_t seven;
        CPU_ZERO(&seven);
        CPU_SET(7, &seven);
        re4cpu::RenderPick p;
        // nothing held back: it stays
        bool pick = !p.Update(x, allowed, online, seven, true, 100.0) && CPU_EQUAL(&p.set, &seven);
        // core 7 at 3014 of 3206 (as fast as the middle cores): it stays (no move without a margin)
        allowed[7] = 3014000;
        pick &= !p.Update(x, allowed, online, seven, true, 110.0);
        // core 7 held at 2054: the middle cores at 3014 are 47 % faster: to cores 2 3 4
        allowed[7] = 2054000;
        pick &= p.Update(x, allowed, online, seven, true, 120.0) && CPU_COUNT(&p.set) == 3 && CPU_ISSET(2, &p.set) &&
                CPU_ISSET(4, &p.set) && !CPU_ISSET(7, &p.set) && strstr(p.last, "from cores 7 (2054 MHz") != nullptr &&
                strstr(p.last, "to cores 2 3 4 (3014 MHz allowed, the middle kind)") != nullptr;
        // core 7 back at 3206 two seconds later: not yet (the pause); after it back to the faster kind (no margin)
        allowed[7] = 3206000;
        pick &= !p.Update(x, allowed, online, seven, true, 122.0) && CPU_ISSET(2, &p.set);
        pick &= p.Update(x, allowed, online, seven, true, 126.0) && CPU_EQUAL(&p.set, &seven);
        // the report: every faster core held at 633, the slow ones may reach 2016 (45 %: 907 > 633 + 15 %): to cores 0 1,
        // but not where the helpers go on the slow cores (slowOk false)
        for (int i = 2; i < 8; i++) {
            allowed[i] = 633000;
        }
        pick &= !p.Update(x, allowed, online, seven, false, 140.0) && CPU_EQUAL(&p.set, &seven);
        pick &= p.Update(x, allowed, online, seven, true, 141.0) && CPU_COUNT(&p.set) == 2 && CPU_ISSET(0, &p.set) &&
                CPU_ISSET(1, &p.set) && strstr(p.last, "the slowest kind") != nullptr;
        // the slow ones held at 1300 a bit later (585 < 633): back to core 7, the faster kind as good or better
        allowed[0] = allowed[1] = 1300000;
        pick &= p.Update(x, allowed, online, seven, true, 150.0) && CPU_EQUAL(&p.set, &seven);
        // the same clocks again: it stays (no back and forth)
        pick &= !p.Update(x, allowed, online, seven, true, 160.0) && !p.Update(x, allowed, online, seven, true, 170.0);
        // core 7 switched off: at once to the best of the rest, without the pause
        online[7] = false;
        allowed[2] = allowed[3] = allowed[4] = 1500000;
        pick &= p.Update(x, allowed, online, seven, true, 171.0) && CPU_ISSET(2, &p.set) && !CPU_ISSET(7, &p.set) &&
                strstr(p.last, "switched off") != nullptr;
        pick &= p.moves == 5;
        // the clocks line names every core with its three clocks (this machine's: some of them not readable)
        re4cpu::DescribeAllClocks(x, text, sizeof(text));
        pick &= strstr(text, "clocks now/allowed/highest:") == text && strstr(text, "/3206") != nullptr;
        if (!pick) {
            re4_log("  cpuinfo: render pick: moves %u, last \"%s\", clocks \"%s\"", p.moves, p.last, text);
        }
        ok &= pick;
    }
    // (1.2.4, GitHub issue 419) the fast pool: the user's POCO X6 Pro (Dimensity 8300: 0-3 at 2200 MHz, 4-6 at 3200, 7 at
    // 3350; HyperOS took the render thread off core 7 again and again, put back 2288 times in a minute)
    {
        re4cpu::Layout d;
        d.count = 8;
        const unsigned top[8] = {2200000, 2200000, 2200000, 2200000, 3200000, 3200000, 3200000, 3350000};
        for (int i = 0; i < 8; i++) {
            d.maxKHz[i] = top[i];
        }
        d.slowest = 2200000;
        d.fastest = 3350000;
        unsigned allowed[8];
        bool online[8];
        for (int i = 0; i < 8; i++) {
            allowed[i] = top[i];
            online[i] = true;
        }
        allowed[4] = allowed[5] = allowed[6] = 0;  // (his minute lines: no readable limit for cores 4-6)
        cpu_set_t seven;
        CPU_ZERO(&seven);
        CPU_SET(7, &seven);
        bool pool = re4cpu::HasPrimeCores(d) && d.Kind(7) == 2 && d.Kind(5) == 1 && d.Kind(0) == 0;
        // the fights: 29 put-backs within 2.9 s are not yet, the 30th is; one a second never
        re4cpu::FightWatch fights;
        for (int i = 0; i < 29; i++) {
            pool &= !fights.Note(10.0 + i * 0.1);
        }
        pool &= fights.Note(12.95);
        re4cpu::FightWatch calm;
        for (int i = 0; i < 200; i++) {
            pool &= !calm.Note(i * 1.0);
        }
        // on core 7 (its limit back at 3350) it stays; then the pool: cores 4 5 6 7
        re4cpu::RenderPick p;
        pool &= !p.Update(d, allowed, online, seven, false, 100.0) && CPU_EQUAL(&p.set, &seven);
        pool &= p.UsePool(d, allowed, online, seven, 101.0) && p.pool && CPU_COUNT(&p.set) == 4 && CPU_ISSET(4, &p.set) &&
                CPU_ISSET(7, &p.set) && !CPU_ISSET(3, &p.set) &&
                strstr(p.last, "from cores 7 (3350 MHz allowed) to cores 4 5 6 7 (the fast pool: at least 70 % of 3350 MHz)") !=
                    nullptr;
        // in the pool it stays: the same clocks; core 7 held at 2700 (his first minutes): still the four (70 % of 3200)
        pool &= !p.Update(d, allowed, online, seven, false, 110.0) && CPU_COUNT(&p.set) == 4;
        allowed[7] = 2700000;
        pool &= !p.Update(d, allowed, online, seven, false, 120.0) && CPU_COUNT(&p.set) == 4;
        // core 7 switched off: at once cores 4 5 6; a second UsePool moves nothing
        online[7] = false;
        pool &= p.Update(d, allowed, online, seven, false, 121.0) && CPU_COUNT(&p.set) == 3 && !CPU_ISSET(7, &p.set);
        pool &= !p.UsePool(d, allowed, online, seven, 122.0) && p.moves == 2;
        if (!pool) {
            re4_log("  cpuinfo: fast pool: moves %u, last \"%s\"", p.moves, p.last);
        }
        ok &= pool;
    }
    // the kinds by the system's capacity (1.1.0): the user's OPPO A53 (Snapdragon 460): cores 0-3 Cortex-A53 at 1804
    // MHz (capacity 494), 4-7 Cortex-A73 at 1612 (1024); by the clock the small ones were "fast"
    {
        re4cpu::Layout o;
        o.count = 8;
        for (int i = 0; i < 8; i++) {
            o.maxKHz[i] = i < 4 ? 1804800 : 1612800;
            o.capacity[i] = i < 4 ? 494 : 1024;
        }
        o.slowest = 1612800;
        o.fastest = 1804800;
        bool kinds = o.Kind(0) == 2 && o.Kind(7) == 0;  // (by the clock, as before)
        o.RankByCapacity();
        kinds &= o.Kind(0) == 0 && o.Kind(3) == 0 && o.Kind(4) == 2 && o.Kind(7) == 2 && !o.Alike() &&
                 o.fastest == 1612800 && o.slowest == 1804800 && !re4cpu::HasPrimeCores(o) &&
                 re4cpu::FasterCores(o) == 4 && !re4cpu::HelpersGoSlow(o);
        o.Describe(text, sizeof(text));
        kinds &= strstr(text, "kinds by the system's capacity: 0-3 494, 4-7 1024 (the last the fastest)") != nullptr;
        // the Snapdragon 865 with a kernel that gives the prime core and the big ones the same 1024: still three kinds
        re4cpu::Layout p = sd;
        for (int i = 0; i < 8; i++) {
            p.capacity[i] = i < 4 ? 410 : 1024;
        }
        p.RankByCapacity();
        kinds &= p.Kind(3) == 0 && p.Kind(5) == 1 && p.Kind(7) == 2 && re4cpu::HasPrimeCores(p);
        // a core without a capacity, or all alike: by the clock as before
        re4cpu::Layout q = sd;
        q.RankByCapacity();
        kinds &= q.rankFast == 0 && q.Kind(7) == 2 && q.Kind(0) == 0;
        if (!kinds) {
            re4_log("  cpuinfo: kinds by capacity: \"%s\"", text);
        }
        ok &= kinds;
    }
    setenv("RE4_PRIME_CORE", "0", 1);
    ok &= !re4cpu::HasPrimeCores(sd);
    unsetenv("RE4_PRIME_CORE");
    if (cores >= 4 && cores <= re4cpu::Layout::kMax) {
        // this machine's cores: the lower half slow, the top one fastest, the rest middle
        re4cpu::Layout three;
        three.count = cores;
        for (int i = 0; i < cores; i++) {
            three.maxKHz[i] = i < cores / 2 ? 1000000 : i < cores - 1 ? 2000000 : 3000000;
        }
        three.slowest = 1000000;
        three.fastest = 3000000;
        bool render = true, game = true, given = true;
        char where[2][200] = {"", ""};
        for (int role = 1; role <= 2; role++) {
            std::thread([&] {
                cpu_set_t before;
                CPU_ZERO(&before);
                sched_getaffinity(0, sizeof(before), &before);
                for (int i = 0; i < cores; i++) {
                    given &= CPU_ISSET(i, &before) != 0;
                }
                if (!given) {
                    return;
                }
                const bool placed = re4cpu::KeepOffSlowCores(three, where[role - 1], sizeof(where[0]), role);
                cpu_set_t now;
                CPU_ZERO(&now);
                sched_getaffinity(0, sizeof(now), &now);
                for (int i = 0; i < cores; i++) {
                    const bool on = CPU_ISSET(i, &now) != 0;
                    if (role == re4cpu::kRenderThread) {
                        render &= placed && on == (i == cores - 1);
                    } else {
                        game &= placed && on == (i >= cores / 2 && i < cores - 1);
                    }
                }
            }).join();
        }
        ok &= !given || (render && game);
        if (given && (!render || !game)) {
            re4_log("  cpuinfo: render thread %s; game thread %s", where[0], where[1]);
        }
    }
    // the helpers on the slow cores (PutOnSlowCores) only with two faster cores or fewer: the A30s
    // (two) yes, the Retroid (four) and alike cores no; a helper thread of this machine, the cores
    // above the lowest two made slow, lands below them; RE4_HELPERS_SLOW=0 leaves it
    ok &= re4cpu::FasterCores(a30) == 2 && re4cpu::FasterCores(sd) == 4 && re4cpu::FasterCores(alike) == 0;
    // HelpersGoSlow: the placement's tries and the hint without the helpers only where they go on the slow cores
    ok &= re4cpu::HelpersGoSlow(a30) && !re4cpu::HelpersGoSlow(sd) && !re4cpu::HelpersGoSlow(alike);
    ok &= !re4cpu::PutOnSlowCores(sd, re4cpu::ThreadId(), nullptr, text, sizeof(text)) &&
          strstr(text, "4 faster cores") != nullptr;
    ok &= !re4cpu::PutOnSlowCores(alike, re4cpu::ThreadId(), nullptr, text, sizeof(text)) &&
          strstr(text, "clocks not readable") != nullptr;
    setenv("RE4_HELPERS_SLOW", "0", 1);
    ok &= !re4cpu::PutOnSlowCores(a30, re4cpu::ThreadId(), nullptr, text, sizeof(text)) &&
          strstr(text, "RE4_HELPERS_SLOW=0") != nullptr;
    ok &= !re4cpu::HelpersGoSlow(a30);
    unsetenv("RE4_HELPERS_SLOW");
    if (cores >= 3 && cores <= re4cpu::Layout::kMax) {
        re4cpu::Layout two;  // the two highest cores fast
        two.count = cores;
        for (int i = 0; i < cores; i++) {
            two.maxKHz[i] = i < cores - 2 ? 1000000 : 2000000;
        }
        two.slowest = 1000000;
        two.fastest = 2000000;
        std::atomic<int> helperTid(0);
        std::atomic<bool> placedDone(false);
        bool placed = false, lower = true;
        char where[160] = "";
        std::thread helper([&] {
            helperTid = re4cpu::ThreadId();
            while (!placedDone.load()) {
                std::this_thread::yield();
            }
        });
        while (!helperTid.load()) {
            std::this_thread::yield();
        }
        cpu_set_t before, set, now;
        CPU_ZERO(&before);
        sched_getaffinity(helperTid, sizeof(before), &before);
        bool all = true;
        for (int i = 0; i < cores; i++) {
            all &= CPU_ISSET(i, &before) != 0;
        }
        if (all) {
            placed = re4cpu::PutOnSlowCores(two, helperTid, &set, where, sizeof(where));
            CPU_ZERO(&now);
            sched_getaffinity(helperTid, sizeof(now), &now);
            for (int i = 0; i < cores; i++) {
                lower &= (CPU_ISSET(i, &now) != 0) == (i < cores - 2);
            }
            lower &= CPU_EQUAL(&now, &set) && !re4cpu::KeepThreadOn(helperTid, set);
            re4cpu::ReleaseThread(helperTid);
            CPU_ZERO(&now);
            sched_getaffinity(helperTid, sizeof(now), &now);
            lower &= CPU_ISSET(cores - 1, &now) != 0;
            // a helper that has only the two fast cores (started by a thread already on them; user report
            // 20.11.2026): the main thread's cores count, it still lands below them
            cpu_set_t top;
            CPU_ZERO(&top);
            CPU_SET(cores - 2, &top);
            CPU_SET(cores - 1, &top);
            if (sched_setaffinity(helperTid, sizeof(top), &top) == 0) {
                const bool again = re4cpu::PutOnSlowCores(two, helperTid, &set, where, sizeof(where));
                CPU_ZERO(&now);
                sched_getaffinity(helperTid, sizeof(now), &now);
                lower &= again && !CPU_ISSET(cores - 1, &now) && CPU_ISSET(0, &now);
                re4cpu::ReleaseThread(helperTid);
            }
        } else {
            placed = true;  // a test machine that does not give this process every core
        }
        placedDone = true;
        helper.join();
        ok &= placed && lower;
        if (!placed || !lower) {
            re4_log("  cpuinfo: helper placement %s", where);
        }
    }
    // Android's performance hint: none on Linux, said so
    {
        re4cpu::PerfHint hint;
        const char* why = "";
        const int tid = re4cpu::ThreadId();
        ok &= !hint.Open(&tid, 1, 33333333LL, &why) && strcmp(why, "not on this system") == 0 && !hint.On();
        hint.Report(1000000);  // nothing happens
    }
    if (!ok) {
        re4_log("  cpuinfo: %s", text);
    }
    report("cpuinfo", ok);
}

// The enemy health bars' fade (runtime/health_bars.cpp, 1.1.0): 12 game frames (0.4 s) from nothing to whole and back,
// a step of up to 3 frames at once, never below 0 or above 1
extern "C" float re4_hb_fade_step(float a, int want, unsigned frames);
static void testHealthBarFade()
{
    bool ok = true;
    float a = 0.0f;
    int frames = 0;
    while (a < 1.0f && frames < 100) {
        a = re4_hb_fade_step(a, 1, 1);
        frames++;
    }
    ok &= frames == 12;
    a = re4_hb_fade_step(a, 1, 1);
    ok &= a == 1.0f;
    a = re4_hb_fade_step(a, 0, 6);  // a gap of 6 frames counts as 3
    ok &= a > 0.74f && a < 0.76f;
    a = re4_hb_fade_step(a, 0, 3);
    a = re4_hb_fade_step(a, 0, 3);
    a = re4_hb_fade_step(a, 0, 3);
    ok &= a == 0.0f;
    ok &= re4_hb_fade_step(0.5f, 1, 0) == 0.5f;
    report("health bar fade", ok);
}

// The error log's core file (log.cpp re4_log_file, CoreBridge.setLogFile): the lines remembered
// before it, then every line with logcat's time; at the size limit (RE4_LOG_FILE_LIMIT here, 4 MB
// in the app) the file becomes <file>.1 and starts anew; after "" nothing more
static void testLogFile()
{
    bool ok = true;
    char dir[] = "/tmp/re4-log-file-XXXXXX";
    CHECK(mkdtemp(dir) != nullptr);
    const std::string path = std::string(dir) + "/core-log.txt";
    re4_log("log file: a line before the file");
    setenv("RE4_LOG_FILE_LIMIT", "4096", 1);
    re4_log_file(path.c_str());
    unsetenv("RE4_LOG_FILE_LIMIT");
    for (int i = 0; i < 80; i++) {
        re4_log("log file: line %d of 80", i);
    }
    re4_log_file("");
    re4_log("log file: a line after it");
    auto read = [](const std::string& name) {
        std::string text;
        if (FILE* f = fopen(name.c_str(), "rb")) {
            char buffer[4096];
            size_t n;
            while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0) {
                text.append(buffer, n);
            }
            fclose(f);
        }
        return text;
    };
    const std::string now = read(path), before = read(path + ".1");
    CHECK(!before.empty() && !now.empty());
    CHECK(before.size() <= 4096 && now.size() <= 4096);
    CHECK(before.find("--- core log, process ") != std::string::npos);
    CHECK(before.find("log file: a line before the file") != std::string::npos);
    CHECK(now.find("log file: line 79 of 80") != std::string::npos);
    CHECK((before + now).find("a line after it") == std::string::npos);
    // "10-21 14:03:07.512 " in front of every line
    int lines = 0, stamped = 0;
    for (size_t at = 0; at < now.size();) {
        size_t end = now.find('\n', at);
        if (end == std::string::npos) {
            end = now.size();
        }
        const std::string line = now.substr(at, end - at);
        lines++;
        if (line.size() > 19 && line[2] == '-' && line[5] == ' ' && line[8] == ':' && line[11] == ':' &&
            line[14] == '.' && line[18] == ' ') {
            stamped++;
        }
        at = end + 1;
    }
    CHECK(lines > 0 && stamped == lines);
    if (!ok) {
        re4_log("  log file: %u + %u bytes, %d lines, %d with the time", (unsigned) before.size(),
                (unsigned) now.size(), lines, stamped);
    }
    unlink((path + ".1").c_str());
    unlink(path.c_str());
    rmdir(dir);
    report("logfile", ok);
}

// --- re4_valid_port_ptr in the game's libraries ------------------------------------

struct LibGapSearch {
    int segments, segmentsRefused, gaps, gapsTaken;
};

// Every readable segment of a libre4_ library counts, the gaps between them (PROT_NONE, the
// linker keeps the library's whole range) do not (reports of 08.11.2026, SEGV_ACCERR)
static void testLibraryGaps()
{
    bool ok = true;
    LibGapSearch search = {};
    dl_iterate_phdr(
        [](struct dl_phdr_info* info, size_t, void* data) -> int {
            LibGapSearch* s = (LibGapSearch*) data;
            if (!info->dlpi_name || !strstr(info->dlpi_name, "libre4_")) {
                return 0;
            }
            std::vector<std::pair<unsigned long, unsigned long>> segs;
            for (int i = 0; i < info->dlpi_phnum; i++) {
                const ElfW(Phdr)& ph = info->dlpi_phdr[i];
                if (ph.p_type == PT_LOAD && (ph.p_flags & PF_R) && ph.p_memsz) {
                    unsigned long b = (unsigned long) (info->dlpi_addr + ph.p_vaddr);
                    segs.push_back({b, b + (unsigned long) ph.p_memsz});
                }
            }
            std::sort(segs.begin(), segs.end());
            unsigned long page = (unsigned long) sysconf(_SC_PAGESIZE);
            for (size_t i = 0; i < segs.size(); i++) {
                s->segments++;
                if (!re4_valid_port_ptr((const void*) segs[i].first) ||
                    !re4_valid_port_ptr((const void*) (segs[i].second - 1))) {
                    s->segmentsRefused++;
                }
                if (i + 1 == segs.size()) {
                    continue;
                }
                unsigned long gap = (segs[i].second + page - 1) / page * page;
                if (gap >= segs[i + 1].first / page * page) {
                    continue;
                }
                unsigned long lo = 0, hi = 0;
                char prot[5] = {};
                if (findMapping(gap, &lo, &hi, prot) && prot[0] == 'r') {
                    continue;  // mapped readable after all (not a gap)
                }
                s->gaps++;
                if (re4_valid_port_ptr((const void*) gap)) {
                    s->gapsTaken++;
                }
            }
            return 0;
        },
        &search);
    CHECK(search.segments > 0 && search.segmentsRefused == 0);
    CHECK(search.gapsTaken == 0);
    re4_log("  %d readable segments of the game's libraries (%d refused), %d gaps between them (%d taken)",
            search.segments, search.segmentsRefused, search.gaps, search.gapsTaken);
    report("library gaps", ok);
}

// The shop's enciphered mod files (runtime/shop_file.cpp; the app's ShopFileTests.java checks the same numbers)
static void testShopFile()
{
    bool ok = true;
    unsigned char key[32], s[64] = {};
    for (int i = 0; i < 32; i++) {
        key[i] = (unsigned char) i;
    }
    const unsigned char nonce[12] = {0, 0, 0, 9, 0, 0, 0, 0x4a, 0, 0, 0, 0};
    const unsigned char want[16] = {0x10, 0xf1, 0xe7, 0xe4, 0xd1, 0x3b, 0x59, 0x15,
                                    0x50, 0x0f, 0xdd, 0x1f, 0xa3, 0x20, 0x71, 0xc4};  // RFC 8439, 2.3.2 (block 1)
    re4_shop_cipher(key, nonce, 64, s, sizeof(s));
    CHECK(memcmp(s, want, sizeof(want)) == 0 && s[63] == 0x4e);
    const char* path = "/tmp/re4-shop-test.dat";
    const int n = 200000;
    unsigned char* plain = (unsigned char*) malloc(n);
    unsigned char* mixed = (unsigned char*) malloc(n);
    for (int i = 0; i < n; i++) {
        plain[i] = mixed[i] = (unsigned char) (i * 7 + i / 251);
    }
    unsigned char head[32] = {'C', 'E', '4', 'S', 'H', 'O', 'P', '1'};
    memcpy(head + 8, nonce, 12);
    re4_shop_cipher(key, nonce, 0, mixed, n);
    FILE* w = fopen(path, "wb");
    CHECK(w != 0);
    if (w) {
        fwrite(head, 1, sizeof(head), w);
        fwrite(mixed, 1, n, w);
        fclose(w);
    }
    unsetenv("RE4_SHOP_KEY");
    CHECK(re4_mod_fopen(path) == 0);  // no key: not a word of it
    setenv("RE4_SHOP_KEY", "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f", 1);
    FILE* f = re4_mod_fopen(path);
    CHECK(f != 0);
    if (f) {
        CHECK(fseek(f, 0, SEEK_END) == 0 && ftell(f) == n);
        unsigned char part[5000];
        const int at[] = {0, 1, 63, 64, 65, 4095, 65535, 65537, 131000, 199999, 7};
        for (int a : at) {
            const int len = n - a < (int) sizeof(part) ? n - a : (int) sizeof(part);
            CHECK(fseek(f, a, SEEK_SET) == 0 && (int) fread(part, 1, sizeof(part), f) == len);
            CHECK(memcmp(part, plain + a, len) == 0);
        }
        CHECK(fseek(f, 10, SEEK_SET) == 0 && fgetc(f) == plain[10] && fseek(f, 5, SEEK_CUR) == 0 && fgetc(f) == plain[16]);
        fclose(f);
    }
    w = fopen(path, "wb");  // any other file as it is, a short one too
    if (w) {
        fwrite("em", 1, 2, w);
        fclose(w);
    }
    f = re4_mod_fopen(path);
    CHECK(f && fgetc(f) == 'e' && fgetc(f) == 'm' && fgetc(f) == EOF);
    if (f) {
        fclose(f);
    }
    unsetenv("RE4_SHOP_KEY");
    remove(path);
    free(plain);
    free(mixed);
    report("shop file", ok);
}

int re4_runtime_tests()
{
    gFailures = 0;
    testLink();
    testDvd();
    testDvdMods();
    testDiscRelease();
    testRetailOrder();
    testYz2();
    testDvdQueue();
    testStream();
    testGx();
    testMath();
    testTrace();
    testTasks();
    testLibraryGaps();
    testLight();
    testPartner();
    testRoute();
    testLogFile();
    testEmAtFlags();
    testEnemyLog();
    testDeathLog();
    testArc();
    testArcTable();
    testMovieSubtitles();
    testCpuInfo();
    testHealthBarFade();
    testPartnerDamage();
    testBerserker();
    testCoopRow();
    testTitleScene();
    testBulletTime();
    testKickPace();
    testCaseFreePlace();
    testQuickWeaponParts();
    testStackCombine();
    testMenuTouch();
    testLetterbox();
    testKnifeSwipe();
    testFreeMove();
    testQuickSlots();
    testModSound();
    testWeaponSound();
    testModMusic();
    testShutMusic();
    testMusicResume();
    testLockAim();
    testRoomGone();
    testTouchScene();
    testKeyBar();
    testFarPose();
    testLockOn();
    testParry();
    testWardrobe();
    testMelee();
    testFinish();
    testCombatCfg();
    testGanadoCfg();
    testFistsCfg();
    testFollowCam();
    testFinishCam();
    testSkipIntro();
    testKnifeSpeed();
    testAshleyGun();
    testQteTouch();
    testQteLevel();
    testQteAuto();
    testStruggle();
    testGallery();
    testCheatExtras();
    testModPlace();
    testCodecFace();
    testGrenadeArc();
    testCaseSort();
    testNetplay();
    testEventSkins();
    testEventSkinFigure();
    testStudio();
    testPotato();
    testHandcannon();
    testAimSight();
    testGyroBoat();
    testAimKnife();
    testSndBank();
    testFrameSections();
    testPathEntry();
    testViewFog();
    testVsync();
    testWatch();
    testShopFile();
    re4_log("runtime-test: %d failed", gFailures);
    return gFailures;
}
