// Two players on the lake (24.12.2026, runtime/netplay.cpp; patches 1031 and 1032): one boat. Whoever boarded first has the
// tiller, and his device plays the boat and Del Lago; on the other one both are shown as they come over the net, and its
// player sits at the bow and throws the harpoons.
#ifndef RE4_NET_BOAT_H
#define RE4_NET_BOAT_H

class cEm;

struct Re4NetBoat {
    unsigned char routine;  // the boat's r_no_1 there
    unsigned char fresh;    // 1: another one than the frame before
    unsigned char tiller;   // cPl0f's Tiller bits
    unsigned char chase;    // Del Lago pulls it
    short hp;
};

struct Re4NetBoss {
    unsigned flag;          // cEm::flag bits 2..8
    unsigned work;          // Em2fWork::flags
    unsigned char r1, r2;   // his routine there
    unsigned char fresh;    // 1: another one than the frame before
    unsigned short seq;     // Motion.Seq_old.Free
    short hp;
};

extern "C" {
// each frame, the boat's and Del Lago's move: 0 played here, 1 shown as the other device has it (its pose is on it
// already), 2 played here again from now on
int re4_net_boat_move(cEm* boat, Re4NetBoat* out);
int re4_net_boss_move(cEm* boss, Re4NetBoss* out);
void re4_net_boss_died(cEm* boss);
void re4_net_boat_is(int routine, int tiller, int chase, int hp);  // as it is played here
void re4_net_boss_is(unsigned flag, unsigned work, int r1, int r2, int seq);
int re4_net_boat_mate(void);            // 1: this player has the tiller and the other one sits at the bow
float re4_net_boat_seat(void);          // how far before the tiller this player sits
void re4_net_spear(const float* from, const float* speed);  // this player threw a harpoon
}

#endif
