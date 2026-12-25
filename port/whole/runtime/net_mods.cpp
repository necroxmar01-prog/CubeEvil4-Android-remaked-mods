// Mods from one device to the other (net_mods.h).
#include "net_mods.h"

#include "net_link.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern "C" void re4_log(const char* fmt, ...);
extern "C" const char* re4_data_dir(void);  // runtime/dvd.cpp

namespace {

constexpr size_t kPacks = 24, kFiles = 4000, kName = 80, kPath = 200, kDepth = 8;
constexpr uint64_t kFileMost = 512ull << 20, kPackMost = 1024ull << 20, kSpare = 200ull << 20;
constexpr size_t kPiece = 1100, kGroup = 64;
constexpr long long kOfferEvery = 2000;

enum Word : uint8_t { kOffer = 1, kAskList, kList, kWant, kPieceIs };

long long nowMs()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

struct Hash {
    uint64_t h = 1469598103934665603ull;
    void add(const void* p, size_t n)
    {
        const auto* b = static_cast<const uint8_t*>(p);
        for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ull;
    }
    uint32_t value() const { return static_cast<uint32_t>(h ^ h >> 32); }
};

struct File {
    std::string path;
    uint32_t size = 0, print = 0;
};

struct Pack {
    std::string name;
    uint32_t print = 0;  // of its files' paths and sizes
    uint32_t count = 0;
    uint64_t bytes = 0;
    std::vector<File> files;
};

// one step of a path, and the pack's name: letters of any language, nothing that means something to a file system
bool goodName(const std::string& s, size_t most)
{
    if (s.empty() || s.size() > most || s[0] == '.' || s[0] == ' ' || s.back() == ' ' || s.back() == '.') return false;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<uint8_t>(s[i]);
        if (c < 0x20 || c == 0x7F || strchr("/\\:*?\"<>|", c)) return false;
        const size_t more = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 && c >= 0xC2 ? 1 : (c & 0xF0) == 0xE0 ? 2 : 9;  // (Java's texts want no four)
        if (more == 9 || i + more >= s.size() + (more == 0)) return false;
        for (size_t k = 1; k <= more; k++) {
            if (i + k >= s.size() || (static_cast<uint8_t>(s[i + k]) & 0xC0) != 0x80) return false;
        }
        i += more + 1;
    }
    return true;
}

bool goodPath(const std::string& s)
{
    if (s.empty() || s.size() > kPath) return false;
    size_t at = 0, steps = 0;
    for (;;) {
        const size_t end = s.find('/', at);
        if (++steps > kDepth || !goodName(s.substr(at, end == std::string::npos ? end : end - at), kPath)) return false;
        if (end == std::string::npos) return true;
        at = end + 1;
    }
}

void collect(const std::string& dir, const std::string& rel, std::vector<File>* out, size_t depth)
{
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    while (dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name[0] == '.' || out->size() > kFiles) continue;
        const std::string path = dir + "/" + name, mine = rel.empty() ? name : rel + "/" + name;
        struct stat st{};
        if (lstat(path.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth < kDepth) collect(path, mine, out, depth + 1);
        } else if (S_ISREG(st.st_mode) && static_cast<uint64_t>(st.st_size) <= kFileMost && goodPath(mine)) {
            File f;
            f.path = mine;
            f.size = static_cast<uint32_t>(st.st_size);
            out->push_back(f);
        }
    }
    closedir(d);
}

bool readPack(const std::string& mods, const std::string& name, Pack* p)
{
    p->name = name;
    collect(mods + "/" + name, "", &p->files, 1);
    if (p->files.empty() || p->files.size() > kFiles) return false;
    std::sort(p->files.begin(), p->files.end(), [](const File& a, const File& b) { return a.path < b.path; });
    Hash h;
    for (const File& f : p->files) {
        h.add(f.path.c_str(), f.path.size() + 1);
        h.add(&f.size, 4);
        p->bytes += f.size;
    }
    p->count = static_cast<uint32_t>(p->files.size());
    p->print = h.value();
    return p->bytes <= kPackMost;
}

uint32_t printOf(const std::string& path, bool* ok)
{
    FILE* f = fopen(path.c_str(), "rb");
    *ok = f != nullptr;
    Hash h;
    std::vector<uint8_t> b(1 << 16);
    size_t n;
    while (f && (n = fread(b.data(), 1, b.size(), f)) > 0) h.add(b.data(), n);
    if (f) {
        *ok = ferror(f) == 0;
        fclose(f);
    }
    return h.value();
}

void removeAll(const std::string& path, int depth = 0)
{
    DIR* d = depth < 12 ? opendir(path.c_str()) : nullptr;
    if (d) {
        while (dirent* e = readdir(d)) {
            const std::string name = e->d_name;
            if (name == "." || name == "..") continue;
            const std::string at = path + "/" + name;
            struct stat st{};
            if (lstat(at.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) removeAll(at, depth + 1); else (void) unlink(at.c_str());
        }
        closedir(d);
    }
    (void) rmdir(path.c_str());
}

struct Out {
    uint8_t b[1300];
    size_t n = 0;
    bool ok = true;
    void raw(const void* p, size_t k)
    {
        if (n + k > sizeof b) {
            ok = false;
            return;
        }
        memcpy(b + n, p, k);
        n += k;
    }
    template <class T> void put(T v) { raw(&v, sizeof v); }
    void text(const std::string& s)
    {
        put(static_cast<uint8_t>(s.size()));
        raw(s.data(), s.size());
    }
};

struct In {
    const uint8_t* b;
    size_t n, at = 0;
    bool ok = true;
    template <class T> T get()
    {
        T v{};
        if (at + sizeof v > n) {
            ok = false;
        } else {
            memcpy(&v, b + at, sizeof v);
            at += sizeof v;
        }
        return v;
    }
    std::string text()
    {
        const size_t k = get<uint8_t>();
        if (!ok || at + k > n) {
            ok = false;
            return "";
        }
        at += k;
        return std::string(reinterpret_cast<const char*>(b + at - k), k);
    }
};

std::mutex gChosenLock;
std::vector<std::string> gChosen;  // the packs this player shares
std::atomic<unsigned> gChosenIs{1};
std::atomic<unsigned> gArrived{0};

}  // namespace

struct Re4NetMods {
    Re4NetLink* link = nullptr;
    std::string mods;
    std::vector<std::string> fixed;  // (tests: this one's own choice)
    bool own = false;

    std::mutex m;  // what the menu sees
    int phase = kModsNothing;
    uint64_t done = 0, total = 0;
    std::vector<Pack> missing;
    int answer = 0;  // 1 yes, -1 no

    // the rest: the thread's own
    unsigned session = 0;
    // giving
    unsigned chosenIs = 0;
    uint32_t serial = 0;
    std::vector<Pack> giving;
    std::vector<std::vector<bool>> printed;
    long long offered = -100000, gave = -100000;
    FILE* reading = nullptr;
    int readingPack = -1, readingFile = -1;
    // taking
    uint32_t his = 0, settled = 0;  // the offer's number; the one answered or needing no answer
    std::vector<Pack> offer;
    std::vector<bool> offerIn;
    std::vector<int> fetch;    // which of them are missing here
    size_t at = 0;             // of `fetch`
    bool taking = false;
    size_t file = 0;
    int fd = -1;
    std::vector<uint8_t> have;     // the pieces of the file
    std::vector<long long> asked;  // the groups of them
    size_t left = 0;
    int again = 0;
    long long listAsked = 0, came = 0;
    double allowance = 0.0;
    long long allowedAt = 0;

    std::string temp() const { return mods + "/.incoming"; }

    void setPhase(int p)
    {
        std::lock_guard<std::mutex> g(m);
        phase = p;
    }

    void send(const Out& o)
    {
        if (o.ok) re4_net_bulk_send(link, o.b, static_cast<int>(o.n));
    }

    // ---- giving ----

    void choose()
    {
        const unsigned is = own ? 1 : gChosenIs.load();
        if (is == chosenIs) return;
        chosenIs = is;
        std::vector<std::string> names = fixed;
        if (!own) {
            std::lock_guard<std::mutex> g(gChosenLock);
            names = gChosen;
        }
        giving.clear();
        printed.clear();
        closeReading();
        for (const std::string& n : names) {
            Pack p;
            if (giving.size() < kPacks && goodName(n, kName) && readPack(mods, n, &p)) {
                printed.emplace_back(p.files.size(), false);
                giving.push_back(std::move(p));
            } else {
                re4_log("net mods: \"%s\" cannot be shared", n.c_str());
            }
        }
        serial = static_cast<uint32_t>(nowMs()) | 1;
        offered = -100000;
    }

    void tellOffer()
    {
        for (size_t i = 0; i < giving.size(); i++) {
            const Pack& p = giving[i];
            Out o;
            o.put<uint8_t>(kOffer);
            o.put(serial);
            o.put(static_cast<uint8_t>(i));
            o.put(static_cast<uint8_t>(giving.size()));
            o.put(p.count);
            o.put(p.bytes);
            o.put(p.print);
            o.text(p.name);
            send(o);
        }
    }

    void closeReading()
    {
        if (reading) fclose(reading);
        reading = nullptr;
        readingPack = readingFile = -1;
    }

    void giveList(In& in)
    {
        const uint32_t s = in.get<uint32_t>();
        const size_t i = in.get<uint8_t>(), from = in.get<uint16_t>();
        if (!in.ok || s != serial || i >= giving.size() || from >= giving[i].files.size()) return;
        Out o;
        o.put<uint8_t>(kList);
        o.put(s);
        o.put(static_cast<uint8_t>(i));
        o.put(static_cast<uint16_t>(from));
        const size_t countAt = o.n;
        o.put<uint8_t>(0);
        uint8_t n = 0;
        const long long began = nowMs();
        for (size_t k = from; k < giving[i].files.size() && n < 255; k++) {
            File& f = giving[i].files[k];
            if (o.n + 9 + f.path.size() > 1200 || (n && nowMs() - began > 100)) break;
            if (!printed[i][k]) {
                bool ok;
                f.print = printOf(mods + "/" + giving[i].name + "/" + f.path, &ok);
                if (!ok) return;
                printed[i][k] = true;
            }
            o.put(f.size);
            o.put(f.print);
            o.text(f.path);
            n++;
        }
        o.b[countAt] = n;
        send(o);
        gave = nowMs();
    }

    void givePieces(In& in)
    {
        const uint32_t s = in.get<uint32_t>();
        const int i = in.get<uint8_t>(), k = in.get<uint16_t>();
        const uint32_t base = in.get<uint32_t>();
        const uint64_t bits = in.get<uint64_t>();
        if (!in.ok || s != serial || i >= static_cast<int>(giving.size()) || k >= static_cast<int>(giving[static_cast<size_t>(i)].files.size())) return;
        const Pack& p = giving[static_cast<size_t>(i)];
        const File& f = p.files[static_cast<size_t>(k)];
        if (i != readingPack || k != readingFile) {
            closeReading();
            reading = fopen((mods + "/" + p.name + "/" + f.path).c_str(), "rb");
            readingPack = i;
            readingFile = k;
        }
        if (!reading) return;
        for (uint32_t c = 0; c < kGroup; c++) {
            const uint64_t from = (static_cast<uint64_t>(base) + c) * kPiece;
            if (!(bits >> c & 1) || from >= f.size) continue;
            const size_t n = static_cast<size_t>(std::min<uint64_t>(kPiece, f.size - from));
            uint8_t data[kPiece];
            if (fseeko(reading, static_cast<off_t>(from), SEEK_SET) != 0 || fread(data, 1, n, reading) != n) return;
            Out o;
            o.put<uint8_t>(kPieceIs);
            o.put(s);
            o.put(static_cast<uint8_t>(i));
            o.put(static_cast<uint16_t>(k));
            o.put(base + c);
            o.raw(data, n);
            send(o);
        }
        gave = nowMs();
    }

    // ---- taking ----

    void hearOffer(In& in)
    {
        const uint32_t s = in.get<uint32_t>();
        const size_t i = in.get<uint8_t>(), count = in.get<uint8_t>();
        Pack p;
        p.count = in.get<uint32_t>();
        p.bytes = in.get<uint64_t>();
        p.print = in.get<uint32_t>();
        p.name = in.text();
        if (!in.ok || i >= count || count > kPacks || !goodName(p.name, kName) || p.count < 1 || p.count > kFiles || p.bytes > kPackMost) return;
        if (s != his) {
            stopTaking();
            his = s;
            settled = 0;
            offer.assign(count, Pack());
            offerIn.assign(count, false);
            std::lock_guard<std::mutex> g(m);
            missing.clear();
            answer = 0;
            phase = kModsNothing;
        }
        if (count != offer.size()) return;
        offer[i] = p;
        offerIn[i] = true;
        if (settled == his || std::find(offerIn.begin(), offerIn.end(), false) != offerIn.end()) return;
        settled = his;
        compare();
    }

    void compare()
    {
        std::vector<uint32_t> here;
        DIR* d = opendir(mods.c_str());
        while (dirent* e = d ? readdir(d) : nullptr) {
            Pack p;
            if (e->d_name[0] != '.' && readPack(mods, e->d_name, &p)) here.push_back(p.print);
        }
        if (d) closedir(d);
        fetch.clear();
        std::lock_guard<std::mutex> g(m);
        missing.clear();
        total = done = 0;
        for (size_t i = 0; i < offer.size(); i++) {
            if (std::find(here.begin(), here.end(), offer[i].print) != here.end()) continue;
            fetch.push_back(static_cast<int>(i));
            missing.push_back(offer[i]);
            total += offer[i].bytes;
        }
        phase = fetch.empty() ? kModsNothing : kModsAsk;
        re4_log("net mods: the other player shares %u packs, %u are not here (%llu bytes)", static_cast<unsigned>(offer.size()),
                static_cast<unsigned>(fetch.size()), static_cast<unsigned long long>(total));
    }

    void stopTaking()
    {
        if (fd >= 0) close(fd);
        fd = -1;
        if (taking) removeAll(temp());
        taking = false;
    }

    void fail(int why, const char* what)
    {
        re4_log("net mods: %s", what);
        stopTaking();
        setPhase(why);
    }

    Pack& pack() { return offer[static_cast<size_t>(fetch[at])]; }

    void hearAnswer()
    {
        int a;
        {
            std::lock_guard<std::mutex> g(m);
            a = answer;
            answer = 0;
            if (!a || phase != kModsAsk) return;
            phase = a > 0 ? kModsLoading : kModsNothing;
            done = 0;
        }
        if (a < 0) return;
        struct statvfs v{};
        if (statvfs(mods.c_str(), &v) == 0 && static_cast<uint64_t>(v.f_bavail) * v.f_frsize < total + kSpare) {
            fail(kModsNoRoom, "not enough free space for the other player's packs");
            return;
        }
        removeAll(temp());
        taking = true;
        at = 0;
        beginPack();
    }

    void beginPack()
    {
        pack().files.clear();
        listAsked = 0;
        came = nowMs();
        file = 0;
        if (mkdir(temp().c_str(), 0700) != 0) fail(kModsFailed, "no folder for the other player's pack");
    }

    void hearList(In& in)
    {
        const uint32_t s = in.get<uint32_t>();
        const size_t i = in.get<uint8_t>(), from = in.get<uint16_t>(), n = in.get<uint8_t>();
        if (!taking || !in.ok || s != his || static_cast<int>(i) != fetch[at] || from != pack().files.size()) return;
        Pack& p = pack();
        for (size_t k = 0; k < n; k++) {
            File f;
            f.size = in.get<uint32_t>();
            f.print = in.get<uint32_t>();
            f.path = in.text();
            if (!in.ok || !goodPath(f.path) || f.size > kFileMost || p.files.size() >= p.count) {
                fail(kModsFailed, "the other player's list of files is not right");
                return;
            }
            p.files.push_back(f);
        }
        listAsked = 0;
        came = nowMs();
        if (p.files.size() == p.count) {
            uint64_t sum = 0;
            for (const File& f : p.files) sum += f.size;
            if (sum != p.bytes) {
                fail(kModsFailed, "the other player's list of files does not add up");
                return;
            }
            beginFile();
        }
    }

    void beginFile()
    {
        Pack& p = pack();
        for (; file < p.files.size(); file++) {
            const File& f = p.files[file];
            std::string dir = temp();
            for (size_t from = 0, end; (end = f.path.find('/', from)) != std::string::npos; from = end + 1) {
                dir = temp() + "/" + f.path.substr(0, end);
                (void) mkdir(dir.c_str(), 0700);
            }
            fd = open((temp() + "/" + f.path).c_str(), O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0600);
            if (fd < 0) {
                fail(kModsFailed, "a file of the other player's pack cannot be written");
                return;
            }
            left = (f.size + kPiece - 1) / kPiece;
            have.assign(left, 0);
            asked.assign((left + kGroup - 1) / kGroup, 0);
            if (left) return;
            close(fd);
            fd = -1;
        }
        endPack();
    }

    void hearPiece(In& in)
    {
        const uint32_t s = in.get<uint32_t>();
        const int i = in.get<uint8_t>();
        const size_t k = in.get<uint16_t>(), c = in.get<uint32_t>();
        if (!taking || fd < 0 || !in.ok || s != his || i != fetch[at] || k != file || c >= have.size() || have[c]) return;
        const File& f = pack().files[file];
        const uint64_t from = static_cast<uint64_t>(c) * kPiece;
        const size_t n = in.n - in.at;
        if (n != std::min<uint64_t>(kPiece, f.size - from)) return;
        if (pwrite(fd, in.b + in.at, n, static_cast<off_t>(from)) != static_cast<ssize_t>(n)) {
            fail(errno == ENOSPC ? kModsNoRoom : kModsFailed, "a file of the other player's pack cannot be written");
            return;
        }
        have[c] = 1;
        left--;
        came = nowMs();
        {
            std::lock_guard<std::mutex> g(m);
            done += n;
        }
        if (left) return;
        close(fd);
        fd = -1;
        bool ok;
        if (printOf(temp() + "/" + f.path, &ok) != f.print || !ok) {
            {
                std::lock_guard<std::mutex> g(m);
                done -= std::min<uint64_t>(done, f.size);
            }
            (void) unlink((temp() + "/" + f.path).c_str());
            if (++again > 2) {
                fail(kModsFailed, "a file of the other player's pack came in damaged");
                return;
            }
        } else {
            again = 0;
            file++;
        }
        beginFile();
    }

    void endPack()
    {
        Pack& p = pack();
        const int off = open((temp() + "/.off").c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
        if (off < 0) {
            fail(kModsFailed, "the other player's pack cannot be finished");
            return;
        }
        close(off);
        std::string name = p.name;
        struct stat st{};
        for (int k = 2; lstat((mods + "/" + name).c_str(), &st) == 0 && k < 100; k++) name = p.name + " (" + std::to_string(k) + ")";
        if (lstat((mods + "/" + name).c_str(), &st) == 0 || rename(temp().c_str(), (mods + "/" + name).c_str()) != 0) {
            fail(kModsFailed, "the other player's pack cannot be put among the mods");
            return;
        }
        re4_log("net mods: \"%s\" is here (%u files, %llu bytes), switched off", name.c_str(), p.count, static_cast<unsigned long long>(p.bytes));
        gArrived++;
        if (++at < fetch.size()) {
            beginPack();
            return;
        }
        taking = false;
        setPhase(kModsDone);
    }

    void askOn(long long now)
    {
        if (!taking) return;
        if (now - came > 60000) {
            fail(kModsFailed, "nothing came from the other player for a minute");
            return;
        }
        Pack& p = pack();
        if (p.files.size() < p.count) {
            if (now - listAsked > 700) {
                listAsked = now;
                Out o;
                o.put<uint8_t>(kAskList);
                o.put(his);
                o.put(static_cast<uint8_t>(fetch[at]));
                o.put(static_cast<uint16_t>(p.files.size()));
                send(o);
            }
            return;
        }
        if (fd < 0) return;
        // (the game's own messages go the same way: not all of the network for the mods)
        const double rate = re4_net_far(link) ? 700.0 : 5000.0;  // bytes per ms
        allowance = std::min(allowance + static_cast<double>(now - allowedAt) * rate, rate * 60.0 + kGroup * kPiece);
        allowedAt = now;
        const long long wait = std::max(150, 3 * std::max(0, re4_net_delay_ms(link)));
        int flying = 0;
        for (size_t g = 0; g < asked.size() && flying < 8 && allowance > 0.0; g++) {
            uint64_t bits = 0;
            size_t n = 0;
            for (size_t c = g * kGroup; c < std::min(have.size(), (g + 1) * kGroup); c++) {
                if (!have[c]) bits |= 1ull << (c % kGroup), n++;
            }
            if (!bits) continue;
            flying++;
            if (asked[g] && now - asked[g] < wait) continue;
            asked[g] = now;
            allowance -= static_cast<double>(n * kPiece);
            Out o;
            o.put<uint8_t>(kWant);
            o.put(his);
            o.put(static_cast<uint8_t>(fetch[at]));
            o.put(static_cast<uint16_t>(file));
            o.put(static_cast<uint32_t>(g * kGroup));
            o.put(bits);
            send(o);
        }
    }

    void run()
    {
        std::vector<uint8_t> b(kNetMaxSure);
        while (re4_net_state(link) != kNetOff) {
            const unsigned now = re4_net_session(link);
            if (now != session) {
                session = now;
                stopTaking();
                his = settled = 0;
                offered = -100000;
                std::lock_guard<std::mutex> g(m);
                if (phase != kModsDone) phase = kModsNothing;
                missing.clear();
                answer = 0;
            }
            if (!session) {
                usleep(200000);
                continue;
            }
            choose();
            const int n = re4_net_bulk_receive(link, b.data(), taking || nowMs() - gave < 1000 ? 5 : 100);
            for (int k = 0, size = n; size > 0 && k < 256; k++) {
                In in{b.data(), static_cast<size_t>(size)};
                switch (in.get<uint8_t>()) {
                case kOffer: hearOffer(in); break;
                case kAskList: giveList(in); break;
                case kList: hearList(in); break;
                case kWant: givePieces(in); break;
                case kPieceIs: hearPiece(in); break;
                default: break;
                }
                size = k < 255 ? re4_net_bulk_receive(link, b.data(), 0) : 0;
            }
            hearAnswer();
            const long long t = nowMs();
            askOn(t);
            if (!giving.empty() && t - offered >= kOfferEvery) {
                offered = t;
                tellOffer();
            }
        }
        stopTaking();
        closeReading();
        setPhase(kModsNothing);
    }
};

Re4NetMods* re4_net_mods_open(Re4NetLink* l, const char* mods)
{
    auto* s = new Re4NetMods;  // (as the link: never freed)
    s->link = l;
    s->mods = mods;
    std::thread([s] { s->run(); }).detach();
    return s;
}

unsigned re4_net_mods_arrived(void) { return gArrived.load(); }

static std::vector<std::string> lines(const char* p)
{
    std::vector<std::string> out;
    while (*p) {
        const char* end = strchr(p, '\n');
        const std::string line = end ? std::string(p, end) : std::string(p);
        if (!line.empty()) out.push_back(line);
        if (!end) break;
        p = end + 1;
    }
    return out;
}

bool re4_net_mods_command(Re4NetMods* s, const char* text, std::string* answer)
{
    answer->clear();
    if (strncmp(text, "mods:", 5) != 0) return false;
    text += 5;
    if (strncmp(text, "share", 5) == 0) {
        std::vector<std::string> names = lines(text + 5);
        std::lock_guard<std::mutex> g(gChosenLock);
        if (names != gChosen) {
            gChosen = std::move(names);
            gChosenIs++;
        }
        return true;
    }
    if (!s) {
        *answer = "0\t0\t0";
        return true;
    }
    std::lock_guard<std::mutex> g(s->m);
    if (strcmp(text, "yes") == 0 || strcmp(text, "no") == 0) {
        if (s->phase == kModsAsk) s->answer = text[0] == 'y' ? 1 : -1;
    } else if (strcmp(text, "seen") == 0) {
        if (s->phase >= kModsDone) s->phase = kModsNothing;
    }
    char head[80];
    snprintf(head, sizeof head, "%d\t%llu\t%llu", s->phase, static_cast<unsigned long long>(s->done), static_cast<unsigned long long>(s->total));
    *answer = head;
    for (size_t i = 0; s->phase == kModsAsk && i < s->missing.size(); i++) {
        snprintf(head, sizeof head, "\t%llu", static_cast<unsigned long long>(s->missing[i].bytes));
        *answer += "\n" + s->missing[i].name + head;
    }
    return true;
}

static std::atomic<Re4NetMods*> gNow{nullptr};

void re4_net_mods_link(Re4NetLink* l)
{
    gNow = l ? re4_net_mods_open(l, (std::string(re4_data_dir()) + "/mods").c_str()) : nullptr;
}

extern "C" int re4_net_mods_text(const char* text, char* out, int size)
{
    std::string answer;
    if (!text || !re4_net_mods_command(gNow.load(), text, &answer)) return 0;
    if (answer.size() >= static_cast<size_t>(size)) {  // (whole lines only)
        answer.resize(static_cast<size_t>(size) - 1);
        answer.resize(answer.rfind('\n'));
    }
    memcpy(out, answer.c_str(), answer.size() + 1);
    return 1;
}

// ---- runtime-test netplay: 0 all right -------------------------------------------------------------------------------

int re4_net_mods_selftest(void)
{
    int bad = 0;
    static const char* const wrong[] = {"", ".", "..", "../a", "a/../b", "/etc/x", "a//b", "a/.off", "a\\b", "a\nb", "c:x", "a/", "a\xFF", "a/b/c/d/e/f/g/h/i"};
    for (const char* w : wrong) {
        if (goodPath(w)) bad |= 1;
    }
    if (!goodPath("em/pl08.drs") || !goodPath("Espa\xC3\xB1" "a/em/pl08.drs") || goodName("a/b", kName) || !goodName("Mochila v1", kName)) bad |= 2;
    char root[] = "/tmp/re4modsXXXXXX";
    if (!mkdtemp(root)) return 4;
    const std::string a = std::string(root) + "/a", b = std::string(root) + "/b";
    auto put = [](const std::string& path, size_t n, unsigned seed) {
        FILE* f = fopen(path.c_str(), "wb");
        for (size_t i = 0; f && i < n; i++) fputc(static_cast<int>((seed = seed * 1103515245u + 12345u) >> 16 & 0xFF), f);
        if (f) fclose(f);
    };
    for (const std::string& d : {a, b, a + "/One", a + "/One/em", a + "/Two", a + "/Private", b + "/Two", b + "/One"}) (void) mkdir(d.c_str(), 0700);
    put(a + "/One/em/pl08.drs", 700001, 1);
    put(a + "/One/empty.txt", 0, 0);
    put(a + "/One/.off-files", 5, 2);
    put(a + "/Two/x.dat", 5000, 3);
    put(a + "/Private/secret.dat", 5000, 4);
    put(b + "/Two/x.dat", 5000, 3);
    put(b + "/One/other.dat", 77, 5);  // (another pack of the same name)
    Re4NetLink* h = re4_net_open(1, kNetPort + 7, 0x7F000001u);
    Re4NetLink* j = re4_net_open(0, kNetPort + 7, 0x7F000001u);
    re4_net_lose(h, 9);
    re4_net_lose(j, 7);
    auto side = [](Re4NetLink* l, const std::string& mods, std::vector<std::string> names) {
        auto* s = new Re4NetMods;
        s->link = l;
        s->mods = mods;
        s->own = true;
        s->fixed = std::move(names);
        std::thread([s] { s->run(); }).detach();
        return s;
    };
    (void) side(h, a, {"One", "Two", "../b", "Gone"});
    Re4NetMods* taker = side(j, b, {});
    std::string state;
    const long long until = nowMs() + 40000;
    auto waitFor = [&](int phase) {
        while (nowMs() < until) {
            re4_net_mods_command(taker, "mods:state", &state);
            if (atoi(state.c_str()) == phase) return true;
            usleep(20000);
        }
        return false;
    };
    struct stat st{};
    if (!waitFor(kModsAsk) || state.find("\nOne\t700001") == std::string::npos || state.find("Two") != std::string::npos) bad |= 8;
    if (stat((b + "/.incoming").c_str(), &st) == 0) bad |= 16;  // nothing before his yes
    re4_net_mods_command(taker, "mods:yes", &state);
    if (!waitFor(kModsDone)) bad |= 32;
    Pack one, came;
    if (!readPack(a, "One", &one) || !readPack(b, "One (2)", &came) || one.print != came.print || came.files.size() != 2) bad |= 64;
    bool ok1 = false, ok2 = false;
    if (printOf(a + "/One/em/pl08.drs", &ok1) != printOf(b + "/One (2)/em/pl08.drs", &ok2) || !ok1 || !ok2) bad |= 128;
    if (stat((b + "/One (2)/.off").c_str(), &st) != 0 || stat((b + "/One (2)/.off-files").c_str(), &st) == 0) bad |= 256;
    if (stat((b + "/One/other.dat").c_str(), &st) != 0 || stat((b + "/Private").c_str(), &st) == 0) bad |= 512;
    re4_net_close(h);
    re4_net_close(j);
    usleep(300000);
    removeAll(root);
    return bad;
}
