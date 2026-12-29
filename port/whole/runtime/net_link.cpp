// The two devices' connection (net_link.h).
#include "net_link.h"
#include "re4_runtime.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr uint32_t kMagic = 0x4D324543;  // "CE2M"
constexpr uint16_t kVersion = 7;         // raised with every change of the messages (here or in netplay.cpp)
constexpr long long kAskEvery = 500, kRoleFor = 4000, kCallEvery = 300, kLifeEvery = 500, kAgainAfter = 80;
constexpr long long kSilentAfter = 3000, kGoneAfter = 180000, kGoneFar = 45000;  // (far: then both call each other again)
// one who was let in and never says a word, or falls silent, must not keep the others out (reports of 25.12.2026: three minutes)
constexpr long long kProveIn = 8000, kStrangerAfter = 5000;
constexpr long long kStunFirst = 700, kStunRest = 15000, kStunWait = 6000, kNoWayAfter = 40000;
constexpr uint32_t kSweepStep = 64;  // addresses asked one by one with every asking (all at once drowned the answers in address questions)
constexpr size_t kMaxWaiting = 256, kMaxIn = 512, kFlying = 8;

enum Kind : uint8_t { kAsk, kWelcome, kOtherVersion, kLife, kLifeBack, kData, kSure, kGot, kBye, kCall, kBulk };

struct Head {
    uint32_t magic;
    uint16_t version;
    uint8_t kind;
    uint8_t zero;
    uint32_t session;
    uint32_t number;
};
static_assert(sizeof(Head) == 16, "the same on both kinds of devices");

long long nowMs()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

void randomBytes(void* out, size_t n)
{
    const int f = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    size_t got = 0;
    while (f >= 0 && got < n) {
        const ssize_t k = read(f, static_cast<uint8_t*>(out) + got, n - got);
        if (k <= 0) break;
        got += static_cast<size_t>(k);
    }
    if (f >= 0) close(f);
    if (got < n) {  // (never seen; the session's number still differs)
        const long long t = nowMs() * 2654435761LL;
        for (size_t i = got; i < n; i++) static_cast<uint8_t*>(out)[i] = static_cast<uint8_t>(t >> (i % 8 * 8));
    }
}

uint32_t newNumber()
{
    uint32_t v = 0;
    randomBytes(&v, sizeof v);
    return v ? v : 1;
}

bool privateAddress(uint32_t a)
{
    return (a >> 24) == 10 || (a >> 20) == 0xAC1 || (a >> 16) == 0xC0A8;
}

// An address and port; IPv4 as ::ffff:a.b.c.d
struct Place {
    uint8_t ip[16] = {};
    uint16_t port = 0;  // host byte order
    int via = 0;        // the interface it came by or shall leave by, 0 any (no part of the address)

    static Place v4(uint32_t a, unsigned port)
    {
        Place p;
        p.ip[10] = p.ip[11] = 0xFF;
        for (int i = 0; i < 4; i++) p.ip[12 + i] = static_cast<uint8_t>(a >> (24 - 8 * i));
        p.port = static_cast<uint16_t>(port);
        return p;
    }
    bool isV4() const
    {
        static const uint8_t mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
        return memcmp(ip, mapped, 12) == 0;
    }
    uint32_t v4Address() const
    {
        return static_cast<uint32_t>(ip[12]) << 24 | static_cast<uint32_t>(ip[13]) << 16 | static_cast<uint32_t>(ip[14]) << 8 | ip[15];
    }
    bool operator==(const Place& o) const { return port == o.port && memcmp(ip, o.ip, 16) == 0; }
};

// --- the code: "CE4-" and letters and digits (Crockford's 32: no I, L, O, U) --------------------------------------------

const char kLetters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

struct Code {
    uint8_t key[6] = {};
    bool hasV4 = false, hasV6 = false;
    Place outside, local, six;
};

uint16_t checksum(const uint8_t* b, size_t n)
{
    uint16_t c = 0xFFFF;
    for (size_t i = 0; i < n; i++) {
        c = static_cast<uint16_t>(c ^ b[i] << 8);
        for (int k = 0; k < 8; k++) c = static_cast<uint16_t>(c & 0x8000 ? c << 1 ^ 0x1021 : c << 1);
    }
    return c;
}

std::string writeCode(const Code& c)
{
    std::vector<uint8_t> b;
    b.push_back(static_cast<uint8_t>(kVersion << 4 | (c.hasV4 ? 1 : 0) | (c.hasV6 ? 2 : 0)));
    b.insert(b.end(), c.key, c.key + 6);
    auto port = [&](uint16_t p) {
        b.push_back(static_cast<uint8_t>(p >> 8));
        b.push_back(static_cast<uint8_t>(p));
    };
    if (c.hasV4) {
        b.insert(b.end(), c.outside.ip + 12, c.outside.ip + 16);
        port(c.outside.port);
    }
    b.insert(b.end(), c.local.ip + 12, c.local.ip + 16);
    port(c.local.port);
    if (c.hasV6) {
        b.insert(b.end(), c.six.ip, c.six.ip + 16);
        port(c.six.port);
    }
    const uint16_t sum = checksum(b.data(), b.size());
    port(sum);
    std::string out = "CE4-";
    uint32_t bits = 0;
    int have = 0;
    for (uint8_t x : b) {
        bits = bits << 8 | x;
        have += 8;
        while (have >= 5) out += kLetters[bits >> (have -= 5) & 31];
    }
    if (have) out += kLetters[bits << (5 - have) & 31];
    return out;
}

bool readCode(const char* text, Code* c, bool* otherVersion)
{
    const std::string s(text);
    for (size_t at = 0; at + 4 < s.size(); at++) {
        if (strncasecmp(s.c_str() + at, "CE4-", 4) != 0) continue;
        std::vector<uint8_t> b;
        uint32_t bits = 0;
        int have = 0;
        size_t need = 0;
        for (size_t i = at + 4; i < s.size() && b.size() < 64 && (!need || b.size() < need); i++) {
            char x = s[i];
            if (x == '-' || x == ' ' || x == '\n' || x == '\r') continue;
            if (x >= 'a' && x <= 'z') x = static_cast<char>(x - 32);
            x = x == 'O' ? '0' : x == 'I' || x == 'L' ? '1' : x;
            const char* l = x ? strchr(kLetters, x) : nullptr;
            if (!l) break;
            bits = bits << 5 | static_cast<uint32_t>(l - kLetters);
            have += 5;
            if (have >= 8) {
                b.push_back(static_cast<uint8_t>(bits >> (have -= 8)));
                if (b.size() == 1) need = 1 + 6 + 6 + 2 + (b[0] & 1 ? 6 : 0) + (b[0] & 2 ? 18 : 0);
            }
        }
        if (!need || b.size() < need) continue;
        const uint16_t sum = checksum(b.data(), need - 2);
        if (b[need - 2] != sum >> 8 || b[need - 1] != (sum & 0xFF)) continue;
        if (b[0] >> 4 != kVersion) {
            *otherVersion = true;
            return false;
        }
        *c = Code();
        const uint8_t* q = b.data() + 1;
        memcpy(c->key, q, 6);
        q += 6;
        auto four = [&] {
            const Place p = Place::v4(static_cast<uint32_t>(q[0]) << 24 | static_cast<uint32_t>(q[1]) << 16 |
                                          static_cast<uint32_t>(q[2]) << 8 | q[3], static_cast<unsigned>(q[4] << 8 | q[5]));
            q += 6;
            return p;
        };
        c->hasV4 = (b[0] & 1) != 0;
        c->hasV6 = (b[0] & 2) != 0;
        if (c->hasV4) c->outside = four();
        c->local = four();
        if (c->hasV6) {
            memcpy(c->six.ip, q, 16);
            c->six.port = static_cast<uint16_t>(q[16] << 8 | q[17]);
        }
        return true;
    }
    return false;
}

}  // namespace

struct Re4NetLink {
    // set before the thread starts
    int host = 0;
    bool far = false;
    unsigned port = 0;
    uint32_t onlyPeer = 0, stunOnly = 0;
    unsigned stunPort = 0;

    std::atomic<int> state{kNetLooking};
    std::atomic<int> delay{-1};
    std::atomic<int> lose{0};
    std::atomic<uint8_t> says{0}, heardSay{0};  // re4_net_say, re4_net_heard
    std::atomic<bool> stop{false};

    std::mutex m;  // everything below
    int fd = -1;
    bool six = false;  // the socket speaks both
    Place peer;
    uint32_t session = 0;  // 0: alone
    uint32_t asked = 0;    // the joining device's number for its next session
    long long heard = 0, since = 0, sameRole = -100000;  // (since: together; sameRole: last heard of one with this device's role)
    bool proved = false;   // something of this session came from the other one
    long long asks = 0, life = 0, sureSent = 0;
    uint32_t dataOut = 0, dataIn = 0;
    uint32_t sureFront = 1, sureIn = 0;     // the number of the first one waiting; the last one taken
    size_t flying = 0;                      // of those waiting, sent
    std::deque<std::vector<uint8_t>> sure;
    std::deque<std::vector<uint8_t>> in, bulk;
    std::condition_variable bulkCame;
    int sent = 0;
    // over the internet
    Code mine, his;
    bool codeKnown = false, hisKnown = false;
    std::string code;
    std::vector<Place> servers, calls;
    uint8_t stunId[12] = {};
    long long stunAsked = -100000, opened = 0, calling = 0;
    bool stunAnswered = false;
    // the local network
    uint32_t sweepAt = 0, here = 0;
    long long lookSaid = -100000;
    int foundNets = -1;
    unsigned strange = 0;  // messages of ours heard while looking

    void rawTo(const Place& to, const void* b, size_t n)
    {
        if (fd < 0) return;
        if (six) {
            sockaddr_in6 a{};
            a.sin6_family = AF_INET6;
            a.sin6_port = htons(to.port);
            memcpy(&a.sin6_addr, to.ip, 16);
            (void) sendto(fd, b, n, 0, reinterpret_cast<const sockaddr*>(&a), sizeof a);
        } else if (to.isV4()) {
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_port = htons(to.port);
            a.sin_addr.s_addr = htonl(to.v4Address());
            if (to.via > 0) {
                iovec part{const_cast<void*>(b), n};
                alignas(cmsghdr) char room[CMSG_SPACE(sizeof(in_pktinfo))] = {};
                msghdr m{};
                m.msg_name = &a;
                m.msg_namelen = sizeof a;
                m.msg_iov = &part;
                m.msg_iovlen = 1;
                m.msg_control = room;
                m.msg_controllen = sizeof room;
                cmsghdr* c = CMSG_FIRSTHDR(&m);
                c->cmsg_level = IPPROTO_IP;
                c->cmsg_type = IP_PKTINFO;
                c->cmsg_len = CMSG_LEN(sizeof(in_pktinfo));
                in_pktinfo way{};
                way.ipi_ifindex = to.via;
                memcpy(CMSG_DATA(c), &way, sizeof way);
                if (sendmsg(fd, &m, 0) >= 0) return;  // (else as the system wants)
            }
            (void) sendto(fd, b, n, 0, reinterpret_cast<const sockaddr*>(&a), sizeof a);
        }
    }

    void put(const Place& to, Kind kind, uint32_t number, const void* data, int size)
    {
        uint8_t b[sizeof(Head) + kNetMaxData];
        const Head h{kMagic, kVersion, kind, 0, session ? session : asked, number};
        memcpy(b, &h, sizeof h);
        if (size > 0) memcpy(b + sizeof h, data, static_cast<size_t>(size));
        const int n = lose.load(std::memory_order_relaxed);
        if (n > 0 && ++sent % n == 0) return;
        rawTo(to, b, sizeof h + static_cast<size_t>(size));
    }

    // both keys, the host's first: who knows them has both codes
    void keys(uint8_t out[12]) const
    {
        memcpy(out, host ? mine.key : his.key, 6);
        memcpy(out + 6, host ? his.key : mine.key, 6);
    }
    void putKeyed(const Place& to, Kind kind)
    {
        uint8_t k[12];
        keys(k);
        put(to, kind, 0, k, far ? 12 : 0);
    }
    bool keyed(const uint8_t* data, int n) const
    {
        if (!far) return true;
        uint8_t k[12];
        keys(k);
        return hisKnown && n == 12 && memcmp(k, data, 12) == 0;
    }

    void together(const Place& who, uint32_t number, long long now)
    {
        peer = who;
        session = number;
        heard = since = now;
        proved = false;
        heardSay = 0;
        dataOut = dataIn = sureIn = 0;
        sureFront = 1;
        flying = 0;
        sure.clear();
        in.clear();
        bulk.clear();
        state = kNetTogether;
        re4_log("net: together (%s, %s%s)", host ? "host" : "joined", far ? "internet, " : "local, ", who.isV4() ? "IPv4" : "IPv6");
    }

    void alone(const char* why)
    {
        if (session) re4_log("net: alone again (%s)", why);
        session = 0;
        heardSay = 0;
        asked = newNumber();
        sure.clear();
        in.clear();
        flying = 0;
        delay = -1;
        calling = nowMs();
        state = kNetLooking;
    }

    // one of this device's own addresses (two Wi-Fi interfaces of one phone hear each other)
    bool ownAddress(const Place& p) const
    {
        if (!p.isV4() || (p.v4Address() >> 24) == 127) return false;
        ifreq list[16];
        ifconf c{};
        c.ifc_len = sizeof list;
        c.ifc_req = list;
        if (ioctl(fd, SIOCGIFCONF, &c) < 0) return false;
        for (int i = 0; i < c.ifc_len / static_cast<int>(sizeof(ifreq)); i++) {
            if (ntohl(reinterpret_cast<const sockaddr_in*>(&list[i].ifr_addr)->sin_addr.s_addr) == p.v4Address()) return true;
        }
        return false;
    }

    // The joining one asks, the host calls (he is asked then). Every network this device is on: the whole of it at once, and
    // kSweepStep of its addresses by themselves (some access points swallow the first kind), the next ones the next time
    void look()
    {
        const Kind kind = host ? kCall : kAsk;
        if (onlyPeer) {
            if (!host) put(Place::v4(onlyPeer, port), kAsk, 0, nullptr, 0);
            return;
        }
        ifreq list[64];
        ifconf c{};
        c.ifc_len = sizeof list;
        c.ifc_req = list;
        if (ioctl(fd, SIOCGIFCONF, &c) < 0) return;
        int nets = 0;
        uint32_t steps = 0;
        const uint32_t first = here;
        here = 0;
        for (int i = 0; i < c.ifc_len / static_cast<int>(sizeof(ifreq)); i++) {
            const uint32_t own = ntohl(reinterpret_cast<const sockaddr_in*>(&list[i].ifr_addr)->sin_addr.s_addr);
            ifreq f = list[i], m = list[i], x = list[i];
            if (!privateAddress(own) || ioctl(fd, SIOCGIFFLAGS, &f) < 0 || !(f.ifr_flags & IFF_UP) ||
                !(f.ifr_flags & IFF_BROADCAST)) {
                continue;  // (the mobile network's is point to point)
            }
            uint32_t mask = 0xFFFFFF00u;
            if (ioctl(fd, SIOCGIFNETMASK, &m) == 0) {
                const uint32_t got = ntohl(reinterpret_cast<const sockaddr_in*>(&m.ifr_addr)->sin_addr.s_addr);
                if (got && got != 0xFFFFFFFFu) mask = got;
            }
            const int via = ioctl(fd, SIOCGIFINDEX, &x) == 0 ? x.ifr_ifindex : 0;
            nets++;
            if (!here || strncmp(list[i].ifr_name, "wlan0", 6) == 0) here = own;
            auto to = [&](uint32_t a) {
                Place p = Place::v4(a, port);
                p.via = via;
                put(p, kind, 0, nullptr, 0);
            };
            to(own | ~mask);
            if ((own | 0xFFu) != (own | ~mask)) to(own | 0xFFu);  // (harmless where it is one device's address)
            // a larger network than 1022 addresses: the part this device is in
            const uint32_t part = mask < 0xFFFFFC00u ? 0xFFFFFC00u : mask, size = ~part + 1;
            steps = std::max(steps, size);
            for (uint32_t k = 0; k < std::min(kSweepStep, size); k++) {
                const uint32_t a = (own & part) | ((sweepAt + k) & ~part);
                if (a != own && (a & ~mask) != 0 && a != (own | ~mask)) to(a);
            }
        }
        sweepAt = steps && sweepAt + kSweepStep < steps ? sweepAt + kSweepStep : 0;
        if (state == kNetLooking && !nets) state = kNetNoNetwork;
        if (state == kNetNoNetwork && nets) state = kNetLooking;
        if (nets != foundNets || here != first || asks - lookSaid >= 15000) {
            foundNets = nets;
            lookSaid = asks;
            re4_log("net: %s on %d network%s, this device %u.%u.%u.%u, a network of %u addresses, %u of ours heard", host ? "calling" : "asking", nets,
                    nets == 1 ? "" : "s", here >> 24, here >> 16 & 255, here >> 8 & 255, here & 255, steps, strange);
        }
    }

    // over the internet, both sides at once: what goes out opens the way in
    void call()
    {
        for (const Place& p : calls) putKeyed(p, host ? kCall : kAsk);
    }

    void mayCall(const Place& p)
    {
        if (p.port && calls.size() < 6 && std::find(calls.begin(), calls.end(), p) == calls.end()) calls.push_back(p);
    }

    // --- this device's code ---

    // the address this device uses towards `to`; false: no way there
    bool ownTowards(const Place& to, Place* own) const
    {
        const bool v4 = to.isV4();
        const int s = socket(v4 ? AF_INET : AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        if (s < 0) return false;
        bool ok = false;
        if (v4) {
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_port = htons(to.port);
            a.sin_addr.s_addr = htonl(to.v4Address());
            socklen_t n = sizeof a;
            ok = connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0 && getsockname(s, reinterpret_cast<sockaddr*>(&a), &n) == 0;
            if (ok) *own = Place::v4(ntohl(a.sin_addr.s_addr), port);
        } else {
            sockaddr_in6 a{};
            a.sin6_family = AF_INET6;
            a.sin6_port = htons(to.port);
            memcpy(&a.sin6_addr, to.ip, 16);
            socklen_t n = sizeof a;
            ok = connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0 && getsockname(s, reinterpret_cast<sockaddr*>(&a), &n) == 0;
            if (ok) memcpy(own->ip, &a.sin6_addr, 16), own->port = static_cast<uint16_t>(port);
            ok = ok && (own->ip[0] & 0xE0) == 0x20;  // (a global one)
        }
        close(s);
        return ok;
    }

    void newCode()
    {
        // (addresses of documentation and of public name servers: nothing is sent, only the way there is looked up)
        Place far4 = Place::v4(0x08080808, 53), far6;
        static const uint8_t dns6[16] = {0x20, 0x01, 0x48, 0x60, 0x48, 0x60, 0, 0, 0, 0, 0, 0, 0, 0, 0x88, 0x88};
        memcpy(far6.ip, dns6, 16);
        far6.port = 53;
        Place own;
        if (stunOnly) far4 = Place::v4(stunOnly, stunPort);
        mine.local = ownTowards(far4, &own) ? own : Place::v4(0, port);
        mine.hasV6 = six && !stunOnly && ownTowards(far6, &own);
        if (mine.hasV6) mine.six = own;
        const std::string was = code;
        if (!mine.hasV4 && !mine.hasV6 && mine.local.v4Address() == 0) {
            codeKnown = false;
            code.clear();
            state = kNetNoNetwork;
            return;
        }
        codeKnown = true;
        code = writeCode(mine);
        if (state == kNetNoNetwork) state = kNetLooking;
        if (was != code) {
            re4_log("net: this device's code is %s (outside address %s, IPv6 %s)", was.empty() ? "ready" : "a new one: the network changed",
                    mine.hasV4 ? "known" : "unknown", mine.hasV6 ? "yes" : "no");
        }
    }

    void askStun()
    {
        uint8_t q[20] = {0, 1, 0, 0, 0x21, 0x12, 0xA4, 0x42};
        memcpy(q + 8, stunId, 12);
        for (const Place& s : servers) rawTo(s, q, sizeof q);
    }

    bool takeStun(const uint8_t* b, int n)
    {
        static const uint8_t cookie[4] = {0x21, 0x12, 0xA4, 0x42};
        if (!far || n < 20 || b[0] != 1 || b[1] != 1 || memcmp(b + 4, cookie, 4) != 0 || memcmp(b + 8, stunId, 12) != 0) return false;
        for (int at = 20; at + 4 <= n;) {
            const int type = b[at] << 8 | b[at + 1], size = b[at + 2] << 8 | b[at + 3];
            if (at + 4 + size > n) break;
            const uint8_t* v = b + at + 4;
            if (type == 0x20 && size >= 8 && v[1] == 1) {  // XOR-MAPPED-ADDRESS, IPv4
                const unsigned p = static_cast<unsigned>((v[2] ^ 0x21) << 8 | (v[3] ^ 0x12));
                uint32_t a = 0;
                for (int i = 0; i < 4; i++) a = a << 8 | static_cast<uint32_t>(v[4 + i] ^ cookie[i]);
                const Place seen = Place::v4(a, p);
                if (!stunAnswered) {
                    stunAnswered = true;
                    mine.hasV4 = true;
                    mine.outside = seen;
                    newCode();
                } else if (!(seen == mine.outside) && seen.v4Address() == mine.outside.v4Address()) {
                    // another server sees another port: so would the other player
                    static std::atomic<bool> said{false};
                    if (!said.exchange(true)) re4_log("net: this network gives every partner another port: a direct way needs luck or IPv6");
                } else if (!(seen == mine.outside)) {
                    mine.outside = seen;  // another network meanwhile
                    newCode();
                }
                return true;
            }
            at += 4 + (size + 3) / 4 * 4;
        }
        return true;
    }

    // --- messages ---

    void take(const uint8_t* b, int size, const Place& from)
    {
        if (takeStun(b, size)) return;
        Head h;
        if (size < static_cast<int>(sizeof h)) return;
        memcpy(&h, b, sizeof h);
        if (h.magic != kMagic || h.session == 0) return;
        const uint8_t* data = b + sizeof h;
        const int n = size - static_cast<int>(sizeof h);
        const long long now = nowMs();
        if (h.version != kVersion) {
            if (h.kind == kAsk && host && !session && !far) {
                put(from, kOtherVersion, 0, nullptr, 0);
                state = kNetVersion;
            } else if (h.kind == kOtherVersion && !host && !session && !far) {
                state = kNetVersion;
            }
            return;
        }
        if (!far && !session && !onlyPeer && (h.kind == kAsk || h.kind == kCall)) {
            if (ownAddress(from)) return;  // (its own broadcast)
            strange++;
            if ((h.kind == kAsk) != (host != 0)) {  // he looks for what this one looks for
                if (state == kNetLooking) re4_log("net: another device %s as well", host ? "hosts" : "wants to join");
                sameRole = now;
                state = kNetSameRole;
                return;
            }
            if (h.kind == kCall) {
                putKeyed(from, kAsk);
                return;
            }
        }
        if (h.kind == kAsk) {
            if (!host || !keyed(data, n)) return;
            if (h.session != session && ownAddress(from)) return;
            // his own device again, its old connection dead (the app started anew, maybe with another address)
            const bool again = session && h.session != session &&
                               now - heard > (far || memcmp(from.ip, peer.ip, 16) == 0 ? 1500 : kStrangerAfter);
            if (!session || again) together(from, h.session, now);
            if (h.session == session) {
                putKeyed(from, kWelcome);
                if (!far) putKeyed(from, kWelcome);  // (a sleeping Wi-Fi loses the first one)
            }
            return;
        }
        if (h.kind == kWelcome) {
            const bool right = far ? keyed(data, n) : !onlyPeer || (from.isV4() && from.v4Address() == onlyPeer);
            if (!host && !session && h.session == asked && right) together(from, h.session, now);
            return;
        }
        if (h.kind == kCall) {
            if (far && !host && !session && keyed(data, n)) {
                mayCall(from);  // (his way out has another port than his code says)
                putKeyed(from, kAsk);
            }
            return;
        }
        if (!session || h.session != session || !(from == peer)) return;
        heard = now;
        proved = true;
        if (state == kNetSilent) state = kNetTogether;
        switch (h.kind) {
        case kLife:
            if (n > 0) heardSay = data[0];
            put(peer, kLifeBack, h.number, nullptr, 0);
            break;
        case kLifeBack:
            delay = std::min(60000, static_cast<int>(static_cast<uint32_t>(now) - h.number) & 0x7FFFFFFF);
            break;
        case kData:
            if (n > 0 && static_cast<int32_t>(h.number - dataIn) > 0) {
                dataIn = h.number;
                if (in.size() < kMaxIn / 2) in.emplace_back(data, data + n);  // half of the room is for what must arrive
            }
            break;
        case kBulk:
            if (n > 0 && n <= kNetMaxSure && bulk.size() < 2048) {
                bulk.emplace_back(data, data + n);
                bulkCame.notify_one();
            }
            break;
        case kSure:
            if (n <= 0 || n > kNetMaxSure) break;
            if (h.number == sureIn + 1 && in.size() < kMaxIn) {  // (full: the game stands still, he sends it again)
                sureIn = h.number;
                in.emplace_back(data, data + n);
            }
            put(peer, kGot, sureIn, nullptr, 0);
            break;
        case kGot:
            while (flying && static_cast<int32_t>(h.number - sureFront) >= 0) {
                sure.pop_front();
                sureFront++;
                flying--;
                sureSent = now;
            }
            fly(now);
            break;
        case kBye:
            alone("the other one left");
            break;
        default:
            break;
        }
    }

    void fly(long long now)
    {
        while (flying < kFlying && flying < sure.size()) {
            if (!flying) sureSent = now;
            const auto& s = sure[flying];
            put(peer, kSure, sureFront + static_cast<uint32_t>(flying), s.data(), static_cast<int>(s.size()));
            flying++;
        }
    }

    // --- the thread ---

    bool openSocket()
    {
        const bool lone = onlyPeer == INADDR_LOOPBACK || stunOnly == INADDR_LOOPBACK;
        // both at the same port, so that either can call the other; one device with both (tests) or with the old one still
        // open: the joining one at any
        unsigned at = !far && (host || !onlyPeer) ? port : 0;
        int s = -1;
        bool both = false;
        const int one = 1;
        if (far && !lone) {
            s = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0);
            int off = 0;
            sockaddr_in6 a{};
            a.sin6_family = AF_INET6;
            if (s >= 0 && (setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof off) < 0 ||
                           bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0)) {
                close(s);
                s = -1;
            }
            both = s >= 0;
        }
        if (s < 0) {
            s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_port = htons(static_cast<uint16_t>(at));
            a.sin_addr.s_addr = htonl(lone ? INADDR_LOOPBACK : INADDR_ANY);
            bool bound = s >= 0 && bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
            if (!bound && s >= 0 && !host && at) {
                a.sin_port = 0;
                bound = bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
            }
            if (!bound) {
                if (s >= 0) close(s);
                return false;
            }
            if (!far) (void) setsockopt(s, IPPROTO_IP, IP_PKTINFO, &one, sizeof one);
        }
        int on = 1, room = 512 * 1024;
        (void) setsockopt(s, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
        (void) setsockopt(s, SOL_SOCKET, SO_RCVBUF, &room, sizeof room);
        std::lock_guard<std::mutex> g(m);
        if (far) {
            sockaddr_in6 a{};
            socklen_t n = sizeof a;
            if (getsockname(s, reinterpret_cast<sockaddr*>(&a), &n) == 0) port = ntohs(a.sin6_port);  // (the port sits alike in both)
        }
        fd = s;
        six = both;
        return true;
    }

    // names to addresses: may take seconds, so without the lock
    std::vector<Place> findServers() const
    {
        if (stunOnly) return {Place::v4(stunOnly, stunPort)};
        std::vector<Place> out;
        static const char* const names[][2] = {{"stun.l.google.com", "19302"}, {"stun.cloudflare.com", "3478"}};
        for (const auto& name : names) {
            addrinfo want{}, *got = nullptr;
            want.ai_family = AF_INET;
            want.ai_socktype = SOCK_DGRAM;
            if (getaddrinfo(name[0], name[1], &want, &got) == 0 && got) {
                const auto* a = reinterpret_cast<const sockaddr_in*>(got->ai_addr);
                out.push_back(Place::v4(ntohl(a->sin_addr.s_addr), ntohs(a->sin_port)));
            }
            if (got) freeaddrinfo(got);
        }
        return out;
    }

    void run()
    {
        // (the link before this one may still hold the port for a moment)
        for (int k = 0; !openSocket(); k++) {
            if (stop || k >= 20) {
                if (!stop) re4_log("net: no socket (%s)", strerror(errno));
                state = kNetNoNetwork;
                return;
            }
            usleep(100000);
        }
        opened = nowMs();
        long long lookedUp = -100000;
        std::vector<uint8_t> b(sizeof(Head) + kNetMaxData);
        while (!stop) {
            if (far && servers.empty() && nowMs() - lookedUp > 10000) {
                std::vector<Place> found = findServers();
                lookedUp = nowMs();
                std::lock_guard<std::mutex> g(m);
                servers = std::move(found);
                stunAsked = -100000;
            }
            pollfd p{fd, POLLIN, 0};
            const int got = poll(&p, 1, 20);
            if (got < 0 && errno != EINTR) break;
            std::lock_guard<std::mutex> g(m);
            for (int k = 0; got > 0 && k < 64; k++) {
                sockaddr_storage raw{};
                iovec part{b.data(), b.size()};
                alignas(cmsghdr) char room[128];
                msghdr came{};
                came.msg_name = &raw;
                came.msg_namelen = sizeof raw;
                came.msg_iov = &part;
                came.msg_iovlen = 1;
                came.msg_control = room;
                came.msg_controllen = sizeof room;
                const ssize_t n = recvmsg(fd, &came, MSG_DONTWAIT);
                if (n < 0) break;
                Place from;
                if (raw.ss_family == AF_INET6) {
                    const auto* a = reinterpret_cast<const sockaddr_in6*>(&raw);
                    memcpy(from.ip, &a->sin6_addr, 16);
                    from.port = ntohs(a->sin6_port);
                } else {
                    const auto* a = reinterpret_cast<const sockaddr_in*>(&raw);
                    from = Place::v4(ntohl(a->sin_addr.s_addr), ntohs(a->sin_port));
                    for (cmsghdr* c = CMSG_FIRSTHDR(&came); !far && !onlyPeer && c; c = CMSG_NXTHDR(&came, c)) {
                        if (c->cmsg_level != IPPROTO_IP || c->cmsg_type != IP_PKTINFO) continue;
                        in_pktinfo way{};
                        memcpy(&way, CMSG_DATA(c), sizeof way);
                        from.via = way.ipi_ifindex;  // the answer leaves where this came in
                    }
                }
                take(b.data(), static_cast<int>(n), from);
            }
            tick(nowMs());
        }
        std::lock_guard<std::mutex> g(m);
        for (int i = 0; session && i < 3; i++) put(peer, kBye, 0, nullptr, 0);
        session = 0;
        sure.clear();
        in.clear();
        close(fd);
        fd = -1;
        state = kNetOff;
    }

    void tellLife(long long now)
    {
        const uint8_t what = says.load();
        life = now;
        put(peer, kLife, static_cast<uint32_t>(now), &what, 1);
    }

    void tick(long long now)
    {
        if (!session) {
            if (far) {
                if (now - stunAsked >= (stunAnswered ? kStunRest : kStunFirst)) {  // (again and again: keeps the way in open)
                    stunAsked = now;
                    askStun();
                }
                if (!codeKnown && !stunAnswered && now - opened >= kStunWait && (now - opened) % 2000 < 40) newCode();
                if (hisKnown && codeKnown && now - asks >= kCallEvery) {
                    asks = now;
                    call();
                    if (state == kNetLooking && now - calling >= kNoWayAfter) {
                        state = kNetNoWay;  // (it goes on trying)
                        re4_log("net: no way to the other device yet: nothing from it in %lld s", kNoWayAfter / 1000);
                    }
                }
            } else if (now - asks >= kAskEvery) {
                asks = now;
                if (state == kNetSameRole && now - sameRole >= kRoleFor) state = kNetLooking;
                look();
            }
            return;
        }
        if (now - life >= kLifeEvery) {
            tellLife(now);
        }
        if (flying && now - sureSent >= std::max(kAgainAfter, std::min(1000LL, 2LL * delay.load()))) {
            flying = 0;
            fly(now);
        }
        if (!far && !proved && now - since >= kProveIn) {
            alone("no word from it");
        } else if (now - heard >= (far ? kGoneFar : kGoneAfter)) {
            alone("nothing heard for a long time");
        } else if (now - heard >= kSilentAfter && state == kNetTogether) {
            state = kNetSilent;
        }
    }
};

static Re4NetLink* start(Re4NetLink* l)
{
    l->asked = newNumber();
    randomBytes(l->mine.key, 6);
    randomBytes(l->stunId, 12);
    std::thread([l] { l->run(); }).detach();
    return l;
}

Re4NetLink* re4_net_open(int host, unsigned port, uint32_t onlyPeer)
{
    auto* l = new Re4NetLink;
    l->host = host != 0;
    l->port = port;
    l->onlyPeer = onlyPeer;
    re4_log("net: %s, port %u", host ? "waiting for the second player" : "looking for the host", port);
    return start(l);
}

Re4NetLink* re4_net_open_far(int host, uint32_t stun, unsigned stunPort)
{
    auto* l = new Re4NetLink;
    l->host = host != 0;
    l->far = true;
    l->stunOnly = stun;
    l->stunPort = stunPort;
    re4_log("net: over the internet, as the %s", host ? "host" : "second player");
    return start(l);
}

bool re4_net_far(Re4NetLink* l) { return l && l->far; }
bool re4_net_host(Re4NetLink* l) { return l && l->host; }

void re4_net_code(Re4NetLink* l, char* out)
{
    out[0] = 0;
    if (!l) return;
    std::lock_guard<std::mutex> g(l->m);
    if (l->codeKnown) snprintf(out, kNetCode, "%s", l->code.c_str());
}

bool re4_net_peer_code(Re4NetLink* l, const char* text)
{
    if (!l || !l->far || !text) return false;
    Code c;
    bool other = false;
    const bool ok = readCode(text, &c, &other);
    std::lock_guard<std::mutex> g(l->m);
    if (other) l->state = kNetVersion;
    if (!ok || memcmp(c.key, l->mine.key, 6) == 0) return false;
    if (l->session) l->alone("another player's code");
    l->his = c;
    l->hisKnown = true;
    l->calls.clear();
    if (c.hasV6 && l->six) l->mayCall(c.six);
    // his local address only where it can be this very network's
    if (c.local.v4Address()) l->mayCall(c.local);
    if (c.hasV4) l->mayCall(c.outside);
    l->calling = nowMs();
    l->state = kNetLooking;
    re4_log("net: the other one's code is in (%s%s)", c.hasV4 ? "IPv4" : "", c.hasV6 ? " IPv6" : "");
    return true;
}

// (never freed: the game thread or the menu's may still hold it; a few hundred bytes for every change of the choice)
void re4_net_close(Re4NetLink* l)
{
    if (l) l->stop = true;
}

int re4_net_state(Re4NetLink* l)
{
    if (!l || l->stop) return kNetOff;
    const int s = l->state.load();
    if (l->far && s == kNetLooking) {
        std::lock_guard<std::mutex> g(l->m);
        if (!l->hisKnown) return kNetNoCode;
    }
    return s;
}

int re4_net_delay_ms(Re4NetLink* l) { return l ? l->delay.load() : -1; }

unsigned re4_net_session(Re4NetLink* l)
{
    if (!l || l->stop) return 0;
    std::lock_guard<std::mutex> g(l->m);
    return l->session;
}

void re4_net_say(Re4NetLink* l, uint8_t what)
{
    if (!l || l->says.exchange(what) == what) return;
    std::lock_guard<std::mutex> g(l->m);
    if (l->session) l->tellLife(nowMs());
}

void re4_net_here(Re4NetLink* l, char* out)
{
    out[0] = 0;
    if (!l || l->stop) return;
    std::lock_guard<std::mutex> g(l->m);
    if (const uint32_t a = l->here) snprintf(out, 16, "%u.%u.%u.%u", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255);
}

uint8_t re4_net_heard(Re4NetLink* l) { return l && !l->stop ? l->heardSay.load() : 0; }

void re4_net_send(Re4NetLink* l, const void* data, int size)
{
    if (!l || size <= 0 || size > kNetMaxData) return;
    std::lock_guard<std::mutex> g(l->m);
    if (l->session) l->put(l->peer, kData, ++l->dataOut, data, size);
}

bool re4_net_send_sure(Re4NetLink* l, const void* data, int size)
{
    if (!l || size <= 0 || size > kNetMaxSure) return false;
    std::lock_guard<std::mutex> g(l->m);
    if (!l->session || l->sure.size() >= kMaxWaiting) return false;
    const auto* b = static_cast<const uint8_t*>(data);
    l->sure.emplace_back(b, b + size);
    l->fly(nowMs());
    return true;
}

int re4_net_receive(Re4NetLink* l, void* out)
{
    if (!l) return 0;
    std::lock_guard<std::mutex> g(l->m);
    if (l->in.empty()) return 0;
    const int n = static_cast<int>(l->in.front().size());
    memcpy(out, l->in.front().data(), static_cast<size_t>(n));
    l->in.pop_front();
    return n;
}

void re4_net_bulk_send(Re4NetLink* l, const void* data, int size)
{
    if (!l || size <= 0 || size > kNetMaxSure) return;
    std::lock_guard<std::mutex> g(l->m);
    if (l->session) l->put(l->peer, kBulk, 0, data, size);
}

int re4_net_bulk_receive(Re4NetLink* l, void* out, int wait)
{
    if (!l) return 0;
    std::unique_lock<std::mutex> g(l->m);
    if (l->bulk.empty() && wait > 0) l->bulkCame.wait_for(g, std::chrono::milliseconds(wait), [l] { return !l->bulk.empty(); });
    if (l->bulk.empty()) return 0;
    const int n = static_cast<int>(l->bulk.front().size());
    memcpy(out, l->bulk.front().data(), static_cast<size_t>(n));
    l->bulk.pop_front();
    return n;
}

void re4_net_lose(Re4NetLink* l, int every)
{
    if (l) l->lose = every;
}
