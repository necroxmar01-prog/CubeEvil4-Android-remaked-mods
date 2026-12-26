// The active mods pack's combat tuning, melee/combat.cfg (runtime/combat_cfg.h has its form): read when the pack
// changes and again when the file does (CubeEvil4 Studio saves it while the game runs), looked at about twice a
// second. No file: the defaults (as the game was before the file).
#include "shop_file.h"
#include "combat_cfg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

extern "C" void re4_log(const char* fmt, ...);
extern "C" const char* re4_mod_finish_path(void);  // runtime/dvd.cpp

namespace {

re4combat::Tuning gTuning;
bool gReady;
unsigned gVersion = 1;
char gPath[1600];
long long gStamp = -1;  // the file's change time and size as read (-1: none)
unsigned gCalls;

void readFile()
{
    re4combat::defaults(&gTuning);
    gReady = true;
    gVersion++;
    if (!*gPath) {
        return;
    }
    FILE* f = re4_mod_fopen(gPath);
    if (!f) {
        re4_log("combat tuning: %s: none (the defaults)", gPath);
        return;
    }
    static char text[64 * 1024];
    const size_t n = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[n] = 0;
    const bool any = re4combat::parse(text, (unsigned long) n, &gTuning);
    re4_log("combat tuning: %s: %s%d pairs, %d cameras", gPath, any ? "" : "no sections, the defaults; ",
            gTuning.pairCount, gTuning.camCount);
    for (int i = 0; i < re4combat::kShots; i++) {
        const re4combat::Shot& s = gTuning.shots[i];
        re4_log("combat tuning: the %s's shot: %.0f..%.0f mm, from %.0f degrees round %.0f, zoom %.0f/%.0f %%, "
                "shake %.0f mm %d frames, blow at %.0f %%", re4combat::shotName(i), (double) s.far_,
                (double) s.near_, (double) (s.start * 57.29578f), (double) (s.sweep * 57.29578f),
                (double) (s.zoom * 100.0f), (double) (s.punch * 100.0f), (double) s.shake, s.shakeFrames,
                (double) (s.hit * 100.0f));
    }
}

}  // namespace

extern "C" {

// The tuning now (never null); *version (if given) changes whenever it was read anew
const re4combat::Tuning* re4_combat_tuning(unsigned* version)
{
    const char* fin = re4_mod_finish_path();
    char path[1600];
    path[0] = 0;
    if (*fin) {
        snprintf(path, sizeof(path), "%s", fin);
        char* slash = strrchr(path, '/');
        snprintf(slash ? slash + 1 : path, sizeof(path) - (size_t) (slash ? slash + 1 - path : 0), "combat.cfg");
    }
    bool again = !gReady || strcmp(path, gPath) != 0;
    if (again) {
        snprintf(gPath, sizeof(gPath), "%s", path);
        gStamp = -2;
    }
    if (again || ++gCalls >= 30) {
        gCalls = 0;
        struct stat st;
        const long long stamp = *gPath && stat(gPath, &st) == 0
                                     ? ((long long) st.st_mtime * 1000000000LL + st.st_mtim.tv_nsec) ^ (long long) st.st_size
                                     : -1;
        if (stamp != gStamp) {
            gStamp = stamp;
            readFile();
        }
    }
    if (version) {
        *version = gVersion;
    }
    return &gTuning;
}

// The file looked at again on the next call (the runtime test, after writing it)
void re4_combat_tuning_recheck(void)
{
    gCalls = 30;
}

}  // extern "C"
