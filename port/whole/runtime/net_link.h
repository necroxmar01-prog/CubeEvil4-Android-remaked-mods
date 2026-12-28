// The two devices' connection of the two-player mode (runtime/netplay.cpp; DevJunior, 24.12.2026: "un modo multijugador
// de 2 jugadores simple", the same Wi-Fi). One device hosts, one joins; UDP, either on the local network or over the
// internet ("o con datos", the same evening).
//
//  - Finding: both look, the joining device asks and the host calls, on every private IPv4 network they are on: its broadcast,
//    and one address after the other (phones often do not get broadcasts; up to 1022 of them: a mesh Wi-Fi hands out
//    192.168.68.x and 192.168.70.x in one network, DevJunior, 27.12.2026: "nunca se encontraban"). Each message leaves by
//    the interface it is meant for: with mobile data as the way out, the phone would send it there. The host takes the
//    first one that asks and nobody else until that one is gone.
//  - Over the internet (Wi-Fi or mobile data) nobody can be asked without knowing where he is. Each device learns its own
//    address as seen from outside from a public STUN server (RFC 5389: a question of 20 bytes, no account, nothing of the
//    game in it) and puts it with its local ones and a random key into a code. The players send each other their codes (any
//    messenger); with both codes both devices call each other at once, which opens the way through both routers. No server
//    of ours, and none carries the game. Where both networks give every partner another port (some mobile networks) and
//    there is no IPv6, there is no such way: kNetNoWay.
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
    kNetNoCode = 6,     // over the internet: the other one's code is not in yet
    kNetNoWay = 7,      // both codes are there, but the two networks let nothing through
    kNetSameRole = 8,   // the same Wi-Fi: the other one is there, but both host or both join
};

enum { kNetPort = 27404, kNetMaxData = 4000, kNetMaxSure = 1300 };

struct Re4NetLink;

// host: 1 waits, 0 asks. onlyPeer (host byte order) other than 0: asks that address alone (the tests: 127.0.0.1).
Re4NetLink* re4_net_open(int host, unsigned port, uint32_t onlyPeer);
// the same over the internet, with codes. stun (host byte order, tests): that server's address and port instead of the public ones
Re4NetLink* re4_net_open_far(int host, uint32_t stun, unsigned stunPort);
bool re4_net_far(Re4NetLink* l);
bool re4_net_host(Re4NetLink* l);
// this device's code ("" while it is not known), at least kNetCode bytes
enum { kNetCode = 80 };
void re4_net_code(Re4NetLink* l, char* out);
// the other one's code, anywhere in a text (a whole message pasted); false: none in it, damaged, or this device's own
bool re4_net_peer_code(Re4NetLink* l, const char* text);
void re4_net_close(Re4NetLink* l);  // says goodbye; returns at once. The link stays valid (off) for whoever still has it
int re4_net_state(Re4NetLink* l);
unsigned re4_net_session(Re4NetLink* l);  // another number for every meeting; 0 while alone
// this device's address on the local network ("192.168.1.5", "" none), at least 16 bytes
void re4_net_here(Re4NetLink* l, char* out);
int re4_net_delay_ms(Re4NetLink* l);      // there and back; -1 unknown
void re4_net_send(Re4NetLink* l, const void* data, int size);       // may be lost
bool re4_net_send_sure(Re4NetLink* l, const void* data, int size);  // false: too many wait already
// a byte that is always up to date on the other side, told at every change and twice a second by the connection's own thread: also
// while the game stands (the app's menu). heard: the other one's, 0 while alone
void re4_net_say(Re4NetLink* l, uint8_t what);
uint8_t re4_net_heard(Re4NetLink* l);
// the next message (its size; 0 none), out at least kNetMaxData bytes
int re4_net_receive(Re4NetLink* l, void* out);
// pieces of the mods (net_mods.cpp), a way of their own beside the game's: may be lost; size up to kNetMaxSure. receive waits up
// to `wait` ms for one
void re4_net_bulk_send(Re4NetLink* l, const void* data, int size);
int re4_net_bulk_receive(Re4NetLink* l, void* out, int wait);
// (tests) every nth message out is lost
void re4_net_lose(Re4NetLink* l, int every);

#endif
