// The two devices' connection of the two-player mode (runtime/netplay.cpp; DevJunior, 24.12.2026: "un modo multijugador
// de 2 jugadores simple", the same Wi-Fi). One device hosts, one joins; UDP on the local network only.
//
//  - Finding: the joining device asks every private IPv4 network it is on (a broadcast, and every address of its /24:
//    phones often do not get broadcasts). The host answers the first one that asks and nobody else until that one is gone.
//  - A thread of its own keeps the connection (a sign of life each half second), so it survives the app's menu, where
//    the game stands still.
//  - Two ways to send: what is stale a moment later (poses) as it is, newest only; what must arrive (a hit, a death, the
//    way to another room) in order and again until the other device has it.
//  - Whatever comes from the network is checked for its size, its version, the peer's address and the session's number
//    before the game sees it.
#ifndef RE4_NET_LINK_H
#define RE4_NET_LINK_H

#include <stdint.h>

enum Re4NetState {
    kNetOff = 0,
    kNetLooking = 1,    // the host waits, the other one asks
    kNetTogether = 2,
    kNetSilent = 3,     // together, but nothing heard for a while
    kNetVersion = 4,    // the other device runs another version of the mode
    kNetNoNetwork = 5,  // no socket (no Wi-Fi, the port in use)
};

enum { kNetPort = 27404, kNetMaxData = 4000, kNetMaxSure = 1300 };

struct Re4NetLink;

// host: 1 waits, 0 asks. onlyPeer (host byte order) other than 0: asks that address alone (the tests: 127.0.0.1).
Re4NetLink* re4_net_open(int host, unsigned port, uint32_t onlyPeer);
void re4_net_close(Re4NetLink* l);  // says goodbye
int re4_net_state(Re4NetLink* l);
unsigned re4_net_session(Re4NetLink* l);  // another number for every meeting; 0 while alone
int re4_net_delay_ms(Re4NetLink* l);      // there and back; -1 unknown
void re4_net_send(Re4NetLink* l, const void* data, int size);       // may be lost
bool re4_net_send_sure(Re4NetLink* l, const void* data, int size);  // false: too many wait already
// the next message (its size; 0 none), out at least kNetMaxData bytes
int re4_net_receive(Re4NetLink* l, void* out);
// (tests) every nth message out is lost
void re4_net_lose(Re4NetLink* l, int every);

#endif
