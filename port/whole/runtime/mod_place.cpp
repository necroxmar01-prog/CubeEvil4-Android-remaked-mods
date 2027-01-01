// A place for the mods' character archives (wish of DevJunior, 11.11.2026: skins for Ashley, Luis, Ada and the other
// characters; port/docs/npc-skins-plan.md, his approval of the extra 16 MB the same day). 8 MB more behind those
// (his approval, 12.11.2026, for the hair of a Leon skin: the player's place in MEM1 holds 6 MB): a player archive
// larger than that place (runtime/dvd.cpp re4_player_data_place) is read there, always to the same address.
//
// The game reads a character's archive (Ashley as the partner, Luis, the people of the events, every enemy:
// read.cpp readEmData through EmReadSearch) into a block of its heap as large as the file. A skin converted from the
// PC release is several MB: the room's heap has no such room. Patch 0914 asks re4_mod_em_place first: an archive a
// mod pack replaces (runtime/dvd.cpp, the mods/ folder) gets a block of this place instead, which patch 0914's
// InitModule gives back (re4_mod_em_release) when the game frees the module.
//
// The place: kSize bytes of address space above MEM1 (0x80000000..0x83000000, which the development half already
// fills), taken the first time a mod's archive asks, never given back: on LP64 from the game's window
// (game_window.cpp, below 4 GB), on ILP32 the first free 16 MB from 0x83000000 up (bit 31 set, as the game tells its
// own data by it). Without mods nothing is taken. Once it is, re4_game_top (the game's checks of "a pointer into
// game memory", 0x82FFFFFF on the GameCube; port/tools/whole_prepare.py rewrites them) reaches to its end, and the
// graphics processor and ARAM find it at the physical addresses kPhysical.. (gx_fifo.cpp, aram.cpp).
#include "re4_runtime.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

extern "C" int re4_mod_file_bytes(const char* name);  // runtime/dvd.cpp: 0 when no mod replaces it

// The game's upper bound of its memory (src: the checks `<= 0x82FFFFFF`, VALID_PTR), the place's end once it is taken.
extern "C" __attribute__((visibility("default"))) unsigned int re4_game_top = 0x82FFFFFFu;

namespace {

const unsigned long kSize = RE4_MOD_PLACE_SIZE;
// (DevJunior's report 02.12.2026: "sometimes the weapon on the back does not show"; its log: the eighth block was
// Ashley's pistol, then "no room left" for the weapon on the back with 9 MB of the 24 still free) blocks, not bytes,
// had run out: the remake's moves, the melee, the finishers, the reactions, the primitives' overflow and a skin take
// eight already
const int kBlocks = 32;

// the motions' slots (re4_mod_motions_place): move.dat, fists.dat, melee.dat, react.dat, finish.dat, the small melee one
const unsigned long kMotions = RE4_MOD_PLACE_EM - RE4_MOD_PLACE_MOTIONS;
const unsigned long kSlot[7] = {0, 0x300000, 0x500000, 0x600000, 0x900000, 0xD80000, RE4_MOD_PLACE_MOTIONS};

struct Block {
    unsigned long at;    // 0: free entry
    unsigned long size;
    bool kept;           // (17.12.2026) re4_mod_place_keep: the game's freeing of a module leaves it
};

pthread_mutex_t gLock = PTHREAD_MUTEX_INITIALIZER;
unsigned long gBase;     // 0 until taken
bool gFailed;
Block gBlock[kBlocks];

bool take()
{
    if (gBase || gFailed) {
        return gBase != 0;
    }
#if __SIZEOF_POINTER__ == 4
    for (unsigned long hint = 0x83000000ul; hint + kSize <= 0xF0000000ul; hint += 0x01000000ul) {
        void* p = mmap((void*) hint, kSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
                       -1, 0);
        if (p == MAP_FAILED) {
            continue;
        }
        if (p == (void*) hint) {
            gBase = (unsigned long) p;
            break;
        }
        munmap(p, kSize);  // an old kernel that took the address as a hint
    }
#else
    gBase = (unsigned long) re4_window_map(kSize, PROT_READ | PROT_WRITE);
#endif
    if (!gBase || gBase < 0x83000000ul || gBase + kSize > 0x100000000ull) {
        if (gBase) {
            munmap((void*) gBase, kSize);
        }
        gBase = 0;
        gFailed = true;
        re4_log("mods: no %lu MB above MEM1 for the mods' character archives: they go to the game's heap", kSize >> 20);
        return false;
    }
    if (gBase + kSize - 1 > re4_game_top) {
        re4_game_top = (unsigned int) (gBase + kSize - 1);
    }
    re4_log("mods: %lu MB for the mods' character archives at 0x%08lx (game memory now up to 0x%08x)", kSize >> 20,
            gBase, re4_game_top);
    return true;
}

// The whole pages inside a block back to the system. (DevJunior, 31.12.2026: "se quedó en negro al pasar al pueblo") Blocks lie at
// 32 bytes, side by side in a page: madvise takes the page the end lies in too, so the life ring put away (0x89D00 bytes from a
// page's start) also cleared the first 0x300 of Dr. Salvador's skin behind it; his model had no version any more, and the game waits
// for ever at such a one (cModInfoMgr::create, "not bin data")
void pagesBack(unsigned long at, unsigned long size)
{
    const unsigned long page = (unsigned long) sysconf(_SC_PAGESIZE);
    const unsigned long from = (at + page - 1) & ~(page - 1), to = (at + size) & ~(page - 1);
    if (to > from) {
        madvise((void*) from, to - from, MADV_DONTNEED);
    }
}

// The first free range of `size` bytes (32-byte aligned) between the blocks, 0 if none.
unsigned long firstFit(unsigned long size)
{
    unsigned long at = gBase;
    for (;;) {
        bool moved = false;
        for (const Block& b : gBlock) {
            if (b.at && at < b.at + b.size && b.at < at + size) {
                at = (b.at + b.size + 31) & ~31ul;
                moved = true;
            }
        }
        if (at + size > gBase + kMotions) {  // behind them: the motions' and the player's (re4_mod_player_place)
            return 0;
        }
        if (!moved) {
            return at;
        }
    }
}

}  // namespace

extern "C" {

// (DevJunior, 30.12.2026: "a veces el juego vuelve a las animaciones originales, la mochila no carga bien") A pack's motions or
// items that could not be read (no room left just then, the file not to be opened) counted as read: the game's own until the app
// was started again. Now each reader notes the room it failed in (re4_mod_try) and tries again in the next one
static unsigned gTry = 1;  // never 0
unsigned re4_mod_try(void)  // (and every five seconds: a file that could not be opened just then)
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    const unsigned n = gTry + (unsigned) (t.tv_sec / 5);
    return n ? n : 1;
}
void re4_mod_try_again(void) { gTry += gTry == ~0u ? 2 : 1; }

// Patch 0914 (read.cpp readEmData, the game thread): where the archive `name` is read when a mod replaces it: a
// block of the place of at least the file and at least `need` (the room's own size for the block); 0 = as the game
// does (the disc's file, no place, or no room left: the heap).
void* re4_mod_em_place(const char* name, unsigned int need)
{
    const int bytes = name ? re4_mod_file_bytes(name) : 0;
    if (bytes <= 0) {
        return 0;
    }
    const unsigned long size = (((unsigned long) bytes > need ? (unsigned long) bytes : need) + 31) & ~31ul;
    pthread_mutex_lock(&gLock);
    void* result = 0;
    int slot = -1;
    for (int i = 0; i < kBlocks; i++) {
        if (!gBlock[i].at) {
            slot = i;
            break;
        }
    }
    if (slot >= 0 && take()) {
        const unsigned long at = firstFit(size);
        if (at) {
            gBlock[slot].at = at;
            gBlock[slot].size = size;
            result = (void*) at;
        }
    }
    pthread_mutex_unlock(&gLock);
    if (result) {
        re4_log("mods: %s (%d bytes, block of %lu) read to %p", name, bytes, size, result);
    } else if (gBase) {
        re4_log("mods: %s (%d bytes): no room left in the place for the mods' character archives, read to the heap",
                name, bytes);
    }
    return result;
}

// A block of `size` bytes of the place for the port's own use (runtime/dvd.cpp: the skins of the event bodies,
// patch 0915), 0 when none is left; given back with re4_mod_em_release.
void* re4_mod_place_alloc(unsigned long size, const char* what)
{
    size = (size + 31) & ~31ul;
    pthread_mutex_lock(&gLock);
    void* result = 0;
    bool slot = false;
    for (Block& b : gBlock) {
        if (!b.at) {
            slot = true;
            if (take()) {
                if (const unsigned long at = firstFit(size)) {
                    b.at = at;
                    b.size = size;
                    result = (void*) at;
                }
            }
            break;
        }
    }
    pthread_mutex_unlock(&gLock);
    if (result) {
        re4_log("mods: %s (%lu bytes) at %p", what, size, result);
    } else {
        re4_log("mods: %s (%lu bytes): no room left in the place for the mods' character archives (%s)", what, size,
                slot ? "not that much free in one piece" : "all its blocks taken");
    }
    return result;
}

// The place of a library of motions: `slot` 0 move.dat, 1 fists.dat, 2 melee.dat, 3 react.dat, 4 finish.dat, 5 the small melee
// archive: always the same and nobody else's, so that they are never left out for a skin or a weapon; 0 when it is larger than
// its slot or there is no place at all. re4_mod_em_release gives its pages back
void* re4_mod_motions_place(int slot, unsigned long size, const char* what)
{
    if (slot < 0 || slot > 5 || size > kSlot[slot + 1] - kSlot[slot]) {
        return 0;
    }
    pthread_mutex_lock(&gLock);
    const bool ok = take();
    pthread_mutex_unlock(&gLock);
    void* const at = ok ? (void*) (gBase + kMotions + kSlot[slot]) : 0;
    re4_log("mods: %s (%lu bytes) at %p, their own place", what, size, at);
    return at;
}

// A player archive larger than its place in MEM1 (runtime/dvd.cpp re4_player_data_place): the place's last
// RE4_MOD_PLAYER_MAX bytes, always the same; 0 when it is larger or the place could not be taken.
void* re4_mod_player_place(unsigned int size)
{
    if (size > RE4_MOD_PLAYER_MAX) {
        return 0;
    }
    pthread_mutex_lock(&gLock);
    const bool ok = take();
    pthread_mutex_unlock(&gLock);
    return ok ? (void*) (gBase + RE4_MOD_PLACE_EM) : 0;
}

// Patch 0914 (read.cpp InitModule): the game frees a module; its archive's block is free again. 1 = it was one.
int re4_mod_em_release(const void* p)
{
    if (!p) {
        return 0;
    }
    for (int i = 0; gBase && i < 6; i++) {
        if ((unsigned long) p == gBase + kMotions + kSlot[i]) {
            pagesBack((unsigned long) p, kSlot[i + 1] - kSlot[i]);
            return 1;
        }
    }
    pthread_mutex_lock(&gLock);
    int found = 0;
    for (Block& b : gBlock) {
        if (b.at == (unsigned long) p) {
            if (b.kept) {
                break;  // a place the port keeps (a mod's weapon, patch 0987): it is used again
            }
            pagesBack(b.at, b.size);  // its pages back to the system
            b.at = 0;
            b.size = 0;
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&gLock);
    return found;
}

// (17.12.2026) The block at p stays when the game frees the module whose data it held (re4_mod_em_release): the place
// of a mod's weapon (patch 0987) is the weapon module's data; freed with the weapon it went to the next taker (the
// weapon on the back) while the next weapon was read to it again (DevJunior's crash after the shotgun, ARM64:
// commonModelTrans, wep02 and wep07 both at 0x9b03a000).
void re4_mod_place_keep(const void* p)
{
    pthread_mutex_lock(&gLock);
    for (Block& b : gBlock) {
        if (b.at && b.at == (unsigned long) p) {
            b.kept = true;
        }
    }
    pthread_mutex_unlock(&gLock);
    re4_log("mods: the block at %p kept when the game frees its module", p);
}

// For the log (mod_preload.cpp): the bytes taken, the largest free piece, the blocks
void re4_mod_place_state(unsigned long* used, unsigned long* largest, int* blocks)
{
    pthread_mutex_lock(&gLock);
    *used = *largest = 0;
    *blocks = 0;
    if (gBase) {
        unsigned long at = gBase;
        for (;;) {  // from block to block, in their order
            const Block* next = 0;
            for (const Block& b : gBlock) {
                if (b.at >= at && b.at && (!next || b.at < next->at)) {
                    next = &b;
                }
            }
            const unsigned long end = next ? next->at : gBase + kMotions;
            *largest = end > at && end - at > *largest ? end - at : *largest;
            if (!next) {
                break;
            }
            *used += next->size;
            ++*blocks;
            at = next->at + next->size;
        }
    }
    pthread_mutex_unlock(&gLock);
}

// 1 when `size` bytes from p lie in the place (taken).
int re4_mod_place_holds(const void* p, unsigned long size)
{
    const unsigned long a = (unsigned long) p;
    return gBase && a >= gBase && a - gBase <= kSize && size <= kSize - (a - gBase);
}

// The graphics processor's and ARAM's view (gx_fifo.cpp, aram.cpp): the place at the physical addresses
// RE4_MOD_PLACE_PHYSICAL.. (above MEM1 and the GX windows of port memory).
unsigned int re4_mod_place_physical(const void* p)
{
    return re4_mod_place_holds(p, 1) ? RE4_MOD_PLACE_PHYSICAL + (unsigned int) ((unsigned long) p - gBase) : 0;
}

void* re4_mod_place_at(unsigned int physical, unsigned int* available)
{
    if (!gBase || physical < RE4_MOD_PLACE_PHYSICAL || physical - RE4_MOD_PLACE_PHYSICAL >= kSize) {
        if (available) {
            *available = 0;
        }
        return 0;
    }
    const unsigned long offset = physical - RE4_MOD_PLACE_PHYSICAL;
    if (available) {
        *available = (unsigned int) (kSize - offset);
    }
    return (void*) (gBase + offset);
}

// For the runtime test: blocks from the place (taken for it), the graphics processor's addresses, freeing; a bit per
// failed check, 0 = all passed. Leaves the place empty.
int re4_mod_place_selftest(void)
{
    int bad = 0;
    pthread_mutex_lock(&gLock);
    const bool ok = take();
    pthread_mutex_unlock(&gLock);
    if (!ok) {
        return 1;
    }
    if (re4_game_top != gBase + kSize - 1 || (re4_game_top & 0x80000000u) == 0) bad |= 2;
    // (22.11.2026) the blocks earlier tests took (the primitive buffer's overflow) set aside, given back at the end
    Block saved[kBlocks];
    pthread_mutex_lock(&gLock);
    memcpy(saved, gBlock, sizeof(saved));
    memset(gBlock, 0, sizeof(gBlock));
    pthread_mutex_unlock(&gLock);
    // three blocks by hand, as re4_mod_em_place gives them (no disc file in the test)
    pthread_mutex_lock(&gLock);
    const unsigned long a = firstFit(0x300000);
    gBlock[0] = {a, 0x300000};
    const unsigned long b = firstFit(0x500020);
    gBlock[1] = {b, 0x500020};
    const unsigned long c = firstFit(kSize);  // larger than what is left
    pthread_mutex_unlock(&gLock);
    if (a != gBase || b != gBase + 0x300000 || c != 0) bad |= 4;
    memset((void*) b, 0x5A, 0x500020);  // writable
    if (re4_mod_place_physical((void*) (b + 0x10)) != RE4_MOD_PLACE_PHYSICAL + 0x300010) bad |= 8;
    unsigned int left = 0;
    if (re4_mod_place_at(RE4_MOD_PLACE_PHYSICAL + 0x300010, &left) != (void*) (b + 0x10) || left != kSize - 0x300010)
        bad |= 0x10;
    if (re4_mod_place_at(RE4_MOD_PLACE_PHYSICAL + (unsigned int) kSize, &left) != 0) bad |= 0x20;
    if (!re4_mod_em_release((void*) a) || re4_mod_em_release((void*) a)) bad |= 0x40;
    pthread_mutex_lock(&gLock);
    const unsigned long again = firstFit(0x200000);  // the freed room first
    pthread_mutex_unlock(&gLock);
    if (again != gBase) bad |= 0x80;
    re4_mod_em_release((void*) b);
    if (re4_mod_em_place(0, 0) != 0) bad |= 0x100;
    // a block put away leaves what lies in the same page behind it and before it
    {
        unsigned char* const x = (unsigned char*) re4_mod_place_alloc(0x89D00, "a test's first block");
        unsigned char* const y = (unsigned char*) re4_mod_place_alloc(0x10340, "a test's second block");
        unsigned char* const z = (unsigned char*) re4_mod_place_alloc(0x400, "a test's third block");
        if (!x || y != x + 0x89D00 || z != y + 0x10340) {
            bad |= 0x800;
        } else {
            memset(y, 0x77, 0x10340);
            memset(z, 0x78, 0x400);
            re4_mod_em_release(x);
            for (unsigned i = 0; i < 0x10340; i++) bad |= y[i] != 0x77 ? 0x800 : 0;
            memset(x + 0x89C00, 0x79, 0x100);
            re4_mod_em_release(y);
            for (unsigned i = 0; i < 0x400; i++) bad |= z[i] != 0x78 ? 0x800 : 0;
        }
        re4_mod_em_release(x);
        re4_mod_em_release(y);
        re4_mod_em_release(z);
    }
    // the characters' blocks end where the motions' place begins, the player's behind it
    pthread_mutex_lock(&gLock);
    const unsigned long whole = firstFit(kMotions), over = firstFit(kMotions + 32);
    pthread_mutex_unlock(&gLock);
    if (whole != gBase || over != 0) bad |= 0x200;
    void* pl = re4_mod_player_place(RE4_MOD_PLAYER_MAX);
    if (pl != (void*) (gBase + RE4_MOD_PLACE_EM) || re4_mod_player_place(RE4_MOD_PLAYER_MAX + 1) != 0 ||
        !re4_mod_place_holds(pl, RE4_MOD_PLAYER_MAX) ||
        re4_mod_place_physical(pl) != RE4_MOD_PLACE_PHYSICAL + RE4_MOD_PLACE_EM)
        bad |= 0x400;
    else
        memset(pl, 0x33, RE4_MOD_PLAYER_MAX);  // writable
    pthread_mutex_lock(&gLock);
    memcpy(gBlock, saved, sizeof(saved));
    pthread_mutex_unlock(&gLock);
    return bad;
}

}  // extern "C"
