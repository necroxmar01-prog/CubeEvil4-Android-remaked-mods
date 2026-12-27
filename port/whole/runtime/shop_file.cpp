// The shop's enciphered mod files read in place (shop_file.h). The file: "CE4SHOP1", 12 bytes nonce, 12 bytes zero, then
// the contents under ChaCha20; ShopFile.java writes them. The key comes from the app at the start (RE4_SHOP_KEY, 64 hex
// digits; core_mode.cpp keeps it out of the log).
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "shop_file.h"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <sys/types.h>

extern "C" void re4_log(const char* fmt, ...);

namespace {

constexpr char kMagic[] = "CE4SHOP1";
constexpr long kHead = 32;

uint32_t le(const unsigned char* p)
{
    return p[0] | (uint32_t) p[1] << 8 | (uint32_t) p[2] << 16 | (uint32_t) p[3] << 24;
}

inline uint32_t rol(uint32_t v, int n)
{
    return v << n | v >> (32 - n);
}

inline void quarter(uint32_t* x, int a, int b, int c, int d)
{
    x[a] += x[b];
    x[d] = rol(x[d] ^ x[a], 16);
    x[c] += x[d];
    x[b] = rol(x[b] ^ x[c], 12);
    x[a] += x[b];
    x[d] = rol(x[d] ^ x[a], 8);
    x[c] += x[d];
    x[b] = rol(x[b] ^ x[c], 7);
}

void block(const uint32_t in[16], unsigned char out[64])
{
    uint32_t x[16];
    memcpy(x, in, sizeof(x));
    for (int i = 0; i < 10; i++) {
        quarter(x, 0, 4, 8, 12);
        quarter(x, 1, 5, 9, 13);
        quarter(x, 2, 6, 10, 14);
        quarter(x, 3, 7, 11, 15);
        quarter(x, 0, 5, 10, 15);
        quarter(x, 1, 6, 11, 12);
        quarter(x, 2, 7, 8, 13);
        quarter(x, 3, 4, 9, 14);
    }
    for (int i = 0; i < 16; i++) {
        const uint32_t v = x[i] + in[i];
        out[i * 4] = (unsigned char) v;
        out[i * 4 + 1] = (unsigned char) (v >> 8);
        out[i * 4 + 2] = (unsigned char) (v >> 16);
        out[i * 4 + 3] = (unsigned char) (v >> 24);
    }
}

struct Open {
    FILE* f;
    long long at, size;
    unsigned char key[32], nonce[12];
};

long readSome(Open* o, char* to, size_t n)
{
    const long long left = o->size - o->at;
    if (left <= 0) {
        return 0;
    }
    if ((long long) n > left) {
        n = (size_t) left;
    }
    if (fseek(o->f, (long) (kHead + o->at), SEEK_SET) != 0) {
        return -1;
    }
    const size_t got = fread(to, 1, n, o->f);
    re4_shop_cipher(o->key, o->nonce, (unsigned long long) o->at, (unsigned char*) to, got);
    o->at += (long long) got;
    return got || !ferror(o->f) ? (long) got : -1;
}

long long seekTo(Open* o, long long to, int whence)
{
    to += whence == SEEK_CUR ? o->at : whence == SEEK_END ? o->size : 0;
    if (to < 0) {
        errno = EINVAL;
        return -1;
    }
    return o->at = to;
}

int closeIt(void* c)
{
    Open* o = (Open*) c;
    fclose(o->f);
    memset(o->key, 0, sizeof(o->key));
    free(o);
    return 0;
}

#ifdef __BIONIC__
int readB(void* c, char* to, int n)
{
    return (int) readSome((Open*) c, to, n > 0 ? (size_t) n : 0);
}

fpos_t seekB(void* c, fpos_t to, int whence)
{
    return (fpos_t) seekTo((Open*) c, (long long) to, whence);
}
#else
ssize_t readG(void* c, char* to, size_t n)
{
    return (ssize_t) readSome((Open*) c, to, n);
}

int seekG(void* c, off64_t* to, int whence)
{
    const long long at = seekTo((Open*) c, *to, whence);
    if (at < 0) {
        return -1;
    }
    *to = at;
    return 0;
}
#endif

bool keyHere(unsigned char key[32])
{
    const char* s = getenv("RE4_SHOP_KEY");
    if (!s || strlen(s) != 64) {
        return false;
    }
    for (int i = 0; i < 32; i++) {
        unsigned v = 0;
        for (int k = 0; k < 2; k++) {
            const char c = s[i * 2 + k];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (d < 0) {
                return false;
            }
            v = v << 4 | (unsigned) d;
        }
        key[i] = (unsigned char) v;
    }
    return true;
}

}  // namespace

void re4_shop_cipher(const unsigned char key[32], const unsigned char nonce[12], unsigned long long offset,
                     unsigned char* p, size_t n)
{
    uint32_t in[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574};
    for (int i = 0; i < 8; i++) {
        in[4 + i] = le(key + i * 4);
    }
    in[12] = (uint32_t) (offset / 64);
    for (int i = 0; i < 3; i++) {
        in[13 + i] = le(nonce + i * 4);
    }
    size_t skip = (size_t) (offset % 64);
    while (n) {
        unsigned char s[64];
        block(in, s);
        in[12]++;
        const size_t take = n < 64 - skip ? n : 64 - skip;
        for (size_t i = 0; i < take; i++) {
            p[i] ^= s[skip + i];
        }
        p += take;
        n -= take;
        skip = 0;
    }
}

bool re4_mod_shut(const char* path)
{
    FILE* f = fopen(path, "rb");
    unsigned char head[8];
    const bool shut = f && fread(head, 1, sizeof(head), f) == sizeof(head) && memcmp(head, kMagic, 8) == 0;
    if (f) {
        fclose(f);
    }
    return shut;
}

FILE* re4_mod_fopen(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f) {
        return 0;
    }
    unsigned char head[kHead];
    if (fread(head, 1, sizeof(head), f) != sizeof(head) || memcmp(head, kMagic, 8) != 0) {
        rewind(f);
        return f;
    }
    Open* o = (Open*) calloc(1, sizeof(Open));
    long end = -1;
    if (o && keyHere(o->key) && fseek(f, 0, SEEK_END) == 0) {
        end = ftell(f);
    }
    if (end < kHead) {
        static int told;
        if (told++ < 4) {
            re4_log("shop: %s cannot be read (%s)", strrchr(path, '/') ? strrchr(path, '/') + 1 : path,
                    end < 0 ? "no key" : "too short");
        }
        free(o);
        fclose(f);
        errno = EACCES;
        return 0;
    }
    o->f = f;
    o->size = end - kHead;
    memcpy(o->nonce, head + 8, 12);
#ifdef __BIONIC__
    FILE* out = funopen(o, readB, 0, seekB, closeIt);
#else
    cookie_io_functions_t io = {readG, 0, seekG, closeIt};
    FILE* out = fopencookie(o, "rb", io);
#endif
    if (!out) {
        closeIt(o);
        return 0;
    }
    setvbuf(out, 0, _IOFBF, 1 << 16);
    return out;
}
