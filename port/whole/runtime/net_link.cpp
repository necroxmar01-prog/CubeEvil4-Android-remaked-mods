// The two devices' connection (net_link.h).
#include "net_link.h"
#include "re4_runtime.h"

#include <arpa/inet.h>
#include <errno.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace {

constexpr uint32_t kMagic = 0x4D324543;  // "CE2M"
constexpr uint16_t kVersion = 1;         // raised with every change of the messages (here or in netplay.cpp)
constexpr long long kAskEvery = 1000, kLifeEvery = 500, kAgainAfter = 80;
constexpr long long kSilentAfter = 3000, kGoneAfter = 180000;
constexpr size_t kMaxWaiting = 256, kMaxIn = 512;

enum Kind : uint8_t { kAsk, kWelcome, kOtherVersion, kLife, kLifeBack, kData, kSure, kGot, kBye };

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

bool privateAddress(uint32_t a)
{
    return (a >> 24) == 10 || (a >> 20) == 0xAC1 || (a >> 16) == 0xC0A8;
}

}  // namespace

struct Re4NetLink {
    int host = 0;
    int fd = -1;
    unsigned port = 0;
    uint32_t onlyPeer = 0;
    std::atomic<int> state{kNetLooking};
    std::atomic<int> delay{-1};
    std::atomic<int> lose{0};
    std::atomic<bool> stop{false};
    std::thread worker;

    std::mutex m;  // everything below
    sockaddr_in peer{};
    uint32_t session = 0;  // 0: alone
    uint32_t asked = 0;    // the joining device's number for its next session
    long long heard = 0, asks = 0, life = 0, sureSent = 0;
    uint32_t dataOut = 0, dataIn = 0, sureOut = 0, sureIn = 0;
    std::deque<std::vector<uint8_t>> sure;  // the first one is on its way
    std::deque<std::vector<uint8_t>> in;
    int sent = 0;

    void put(const sockaddr_in& to, Kind kind, uint32_t number, const void* data, int size)
    {
        uint8_t b[sizeof(Head) + kNetMaxData];
        const Head h{kMagic, kVersion, kind, 0, session ? session : asked, number};
        memcpy(b, &h, sizeof h);
        if (size > 0) memcpy(b + sizeof h, data, static_cast<size_t>(size));
        const int n = lose.load(std::memory_order_relaxed);
        if (n > 0 && ++sent % n == 0) return;
        (void) sendto(fd, b, sizeof h + static_cast<size_t>(size), 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
    }

    void together(const sockaddr_in& who, uint32_t number, long long now)
    {
        peer = who;
        session = number;
        heard = now;
        dataOut = dataIn = sureOut = sureIn = 0;
        sure.clear();
        in.clear();
        state = kNetTogether;
        re4_log("net: together with %s (%s)", inet_ntoa(who.sin_addr), host ? "host" : "joined");
    }

    void alone(const char* why)
    {
        if (session) re4_log("net: alone again (%s)", why);
        session = 0;
        asked = newNumber();
        sure.clear();
        in.clear();
        delay = -1;
        state = kNetLooking;
    }

    static uint32_t newNumber()
    {
        timespec t{};
        clock_gettime(CLOCK_REALTIME, &t);
        const uint32_t v = static_cast<uint32_t>(t.tv_nsec) * 2654435761u ^ static_cast<uint32_t>(t.tv_sec) ^
                           static_cast<uint32_t>(getpid()) << 16;
        return v ? v : 1;
    }

    void ask()
    {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(static_cast<uint16_t>(port));
        if (onlyPeer) {
            to.sin_addr.s_addr = htonl(onlyPeer);
            put(to, kAsk, 0, nullptr, 0);
            return;
        }
        ifreq list[16];
        ifconf c{};
        c.ifc_len = sizeof list;
        c.ifc_req = list;
        if (ioctl(fd, SIOCGIFCONF, &c) < 0) return;
        for (int i = 0; i < c.ifc_len / static_cast<int>(sizeof(ifreq)); i++) {
            const uint32_t own = ntohl(reinterpret_cast<const sockaddr_in*>(&list[i].ifr_addr)->sin_addr.s_addr);
            ifreq f = list[i];
            if (!privateAddress(own) || ioctl(fd, SIOCGIFFLAGS, &f) < 0 || !(f.ifr_flags & IFF_UP) ||
                !(f.ifr_flags & IFF_BROADCAST)) {
                continue;  // (the mobile network's is point to point)
            }
            for (uint32_t k = 1; k <= 255; k++) {
                const uint32_t a = (own & 0xFFFFFF00u) | k;
                if (a == own) continue;
                to.sin_addr.s_addr = htonl(a);
                put(to, kAsk, 0, nullptr, 0);
            }
        }
    }

    void take(const uint8_t* b, int size, const sockaddr_in& from)
    {
        Head h;
        if (size < static_cast<int>(sizeof h)) return;
        memcpy(&h, b, sizeof h);
        if (h.magic != kMagic || h.session == 0) return;
        const uint8_t* data = b + sizeof h;
        const int n = size - static_cast<int>(sizeof h);
        const long long now = nowMs();
        const bool his = session && h.session == session && from.sin_addr.s_addr == peer.sin_addr.s_addr &&
                         from.sin_port == peer.sin_port;
        if (h.version != kVersion) {
            if (h.kind == kAsk && host && !session) {
                put(from, kOtherVersion, 0, nullptr, 0);
                state = kNetVersion;
            } else if (h.kind == kOtherVersion && !host && !session) {
                state = kNetVersion;
            }
            return;
        }
        if (h.kind == kAsk) {
            if (!host) return;
            // his own device again, its old connection dead (the app started anew)
            const bool again = session && h.session != session && from.sin_addr.s_addr == peer.sin_addr.s_addr &&
                               now - heard > 1500;
            if (!session || again) together(from, h.session, now);
            if (h.session == session) put(from, kWelcome, 0, nullptr, 0);
            return;
        }
        if (h.kind == kWelcome) {
            if (!host && !session && h.session == asked && (!onlyPeer || ntohl(from.sin_addr.s_addr) == onlyPeer)) {
                together(from, h.session, now);
            }
            return;
        }
        if (!his) return;
        heard = now;
        if (state == kNetSilent) state = kNetTogether;
        switch (h.kind) {
        case kLife:
            put(peer, kLifeBack, h.number, nullptr, 0);
            break;
        case kLifeBack:
            delay = static_cast<int>(static_cast<uint32_t>(now) - h.number);
            break;
        case kData:
            if (n > 0 && static_cast<int32_t>(h.number - dataIn) > 0) {
                dataIn = h.number;
                keep(data, n);
            }
            break;
        case kSure:
            if (n <= 0 || n > kNetMaxSure) break;
            if (h.number == sureIn + 1) {
                if (in.size() >= kMaxIn) break;  // (the game stands still: he sends it again)
                sureIn = h.number;
                in.emplace_back(data, data + n);
            }
            if (static_cast<int32_t>(h.number - sureIn) <= 0) put(peer, kGot, h.number, nullptr, 0);
            break;
        case kGot:
            if (!sure.empty() && h.number == sureOut) {
                sure.pop_front();
                if (!sure.empty()) sendSure(now, true);
            }
            break;
        case kBye:
            alone("the other one left");
            break;
        default:
            break;
        }
    }

    void keep(const uint8_t* data, int n)
    {
        if (in.size() >= kMaxIn / 2) return;  // half of the room is for what must arrive
        in.emplace_back(data, data + n);
    }

    void sendSure(long long now, bool next)
    {
        if (next) sureOut++;
        sureSent = now;
        put(peer, kSure, sureOut, sure.front().data(), static_cast<int>(sure.front().size()));
    }

    void run()
    {
        std::vector<uint8_t> b(sizeof(Head) + kNetMaxData);
        while (!stop) {
            pollfd p{fd, POLLIN, 0};
            const int got = poll(&p, 1, 20);
            if (got < 0 && errno != EINTR) break;
            std::lock_guard<std::mutex> g(m);
            for (int k = 0; got > 0 && k < 64; k++) {
                sockaddr_in from{};
                socklen_t fl = sizeof from;
                const ssize_t n = recvfrom(fd, b.data(), b.size(), MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&from), &fl);
                if (n < 0) break;
                take(b.data(), static_cast<int>(n), from);
            }
            const long long now = nowMs();
            if (!session) {
                if (!host && now - asks >= kAskEvery) {
                    asks = now;
                    ask();
                }
                continue;
            }
            if (now - life >= kLifeEvery) {
                life = now;
                put(peer, kLife, static_cast<uint32_t>(now), nullptr, 0);
            }
            if (!sure.empty() && now - sureSent >= kAgainAfter) sendSure(now, false);
            if (now - heard >= kGoneAfter) {
                alone("nothing heard for three minutes");
            } else if (now - heard >= kSilentAfter && state == kNetTogether) {
                state = kNetSilent;
            }
        }
    }
};

Re4NetLink* re4_net_open(int host, unsigned port, uint32_t onlyPeer)
{
    auto* l = new Re4NetLink;
    l->host = host != 0;
    l->port = port;
    l->onlyPeer = onlyPeer;
    l->asked = Re4NetLink::newNumber();
    l->fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    int on = 1, room = 512 * 1024;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<uint16_t>(host ? port : 0));
    a.sin_addr.s_addr = htonl(onlyPeer == INADDR_LOOPBACK ? INADDR_LOOPBACK : INADDR_ANY);
    if (l->fd >= 0) {
        (void) setsockopt(l->fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
        (void) setsockopt(l->fd, SOL_SOCKET, SO_RCVBUF, &room, sizeof room);
    }
    if (l->fd < 0 || bind(l->fd, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0) {
        re4_log("net: no socket (%s)", strerror(errno));
        l->state = kNetNoNetwork;
        return l;
    }
    re4_log("net: %s, port %u", host ? "waiting for the second player" : "looking for the host", port);
    l->worker = std::thread([l] { l->run(); });
    return l;
}

void re4_net_close(Re4NetLink* l)
{
    if (!l) return;
    l->stop = true;
    if (l->worker.joinable()) l->worker.join();
    if (l->session) {
        for (int i = 0; i < 3; i++) l->put(l->peer, kBye, 0, nullptr, 0);
    }
    if (l->fd >= 0) close(l->fd);
    delete l;
}

int re4_net_state(Re4NetLink* l) { return l ? l->state.load() : kNetOff; }

int re4_net_delay_ms(Re4NetLink* l) { return l ? l->delay.load() : -1; }

unsigned re4_net_session(Re4NetLink* l)
{
    if (!l) return 0;
    std::lock_guard<std::mutex> g(l->m);
    return l->session;
}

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
    if (l->sure.size() == 1) l->sendSure(nowMs(), true);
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

void re4_net_lose(Re4NetLink* l, int every)
{
    if (l) l->lose = every;
}
