// Unpacks the title scene's pictures (raw deflate, RFC 1951; data/title-scene.bin, port/tools/title_scene.py). Every length is
// checked against both ends. Returns true when exactly `outBytes` came out.
#ifndef RE4_TITLE_INFLATE_H
#define RE4_TITLE_INFLATE_H

namespace titlescene {

struct Bits {
    const unsigned char* p;
    unsigned n, at, held;
    int count;
    bool bad;
    unsigned take(int want)
    {
        while (count < want) {
            if (at >= n) {
                bad = true;
                return 0;
            }
            held |= (unsigned) p[at++] << count;
            count += 8;
        }
        const unsigned v = held & ((1u << want) - 1);
        held >>= want;
        count -= want;
        return v;
    }
};

struct Codes {
    enum { kBits = 10 };
    unsigned short count[16], symbol[288];
    unsigned short quick[1 << kBits];  // a short code as it lies in the stream: symbol << 4 | its length, 0 a longer one
    void make(const unsigned char* lengths, int n)
    {
        for (int i = 0; i < 16; i++) count[i] = 0;
        for (int i = 0; i < n; i++) count[lengths[i]]++;
        count[0] = 0;
        unsigned short from[16];
        from[1] = 0;
        for (int i = 1; i < 15; i++) from[i + 1] = (unsigned short) (from[i] + count[i]);
        for (int i = 0; i < n; i++) {
            if (lengths[i]) symbol[from[lengths[i]]++] = (unsigned short) i;
        }
        for (int i = 0; i < 1 << kBits; i++) quick[i] = 0;
        unsigned code = 0;
        for (int len = 1, at = 0; len <= kBits; len++, code <<= 1) {
            for (int k = 0; k < count[len]; k++, code++, at++) {
                unsigned turned = 0;
                for (int b = 0; b < len; b++) turned |= (code >> b & 1) << (len - 1 - b);
                if (code >> len) return;  // (more codes than there are: the slow way says so)
                for (unsigned i = turned; i < 1u << kBits; i += 1u << len) quick[i] = (unsigned short) (symbol[at] << 4 | len);
            }
        }
    }
    int next(Bits& b) const
    {
        while (b.count < kBits && b.at < b.n) {
            b.held |= (unsigned) b.p[b.at++] << b.count;
            b.count += 8;
        }
        const unsigned q = quick[b.held & ((1u << kBits) - 1)];
        const int size = (int) (q & 15);
        if (q && size <= b.count) {
            b.held >>= size;
            b.count -= size;
            return (int) (q >> 4);
        }
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 15; len++) {
            code |= (int) b.take(1);
            if (b.bad) return -1;
            const int c = count[len];
            if (code - c < first) return symbol[index + (code - first)];
            index += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        return -1;
    }
};

inline bool inflate(const unsigned char* in, unsigned inBytes, unsigned char* out, unsigned outBytes)
{
    static const unsigned short kLen[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const unsigned char kLenMore[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const unsigned short kDist[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const unsigned char kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    Bits b = {in, inBytes, 0, 0, 0, false};
    unsigned n = 0;
    for (bool last = false; !last;) {
        last = b.take(1) != 0;
        const unsigned type = b.take(2);
        if (b.bad || type == 3) return false;
        if (type == 0) {
            b.at -= (unsigned) b.count >> 3;  // (whole bytes read ahead go back)
            b.held = 0;
            b.count = 0;
            if (b.at + 4 > b.n) return false;
            const unsigned len = in[b.at] | in[b.at + 1] << 8, inverse = in[b.at + 2] | in[b.at + 3] << 8;
            b.at += 4;
            if ((len ^ inverse) != 0xFFFF || len > b.n - b.at || len > outBytes - n) return false;
            for (unsigned i = 0; i < len; i++) out[n++] = in[b.at++];
            continue;
        }
        unsigned char lengths[320];
        int lits = 288, dists = 30;
        if (type == 1) {
            for (int i = 0; i < 288; i++) lengths[i] = (unsigned char) (i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8);
            for (int i = 0; i < 30; i++) lengths[288 + i] = 5;
        } else {
            lits = (int) b.take(5) + 257;
            dists = (int) b.take(5) + 1;
            const int codes = (int) b.take(4) + 4;
            if (b.bad || lits > 286 || dists > 30) return false;
            unsigned char own[19] = {0};
            for (int i = 0; i < codes; i++) own[kOrder[i]] = (unsigned char) b.take(3);
            Codes c;
            c.make(own, 19);
            for (int i = 0; i < lits + dists;) {
                const int s = c.next(b);
                if (s < 0 || b.bad) return false;
                if (s < 16) {
                    lengths[i++] = (unsigned char) s;
                    continue;
                }
                if (s == 16 && i == 0) return false;
                const unsigned char v = s == 16 ? lengths[i - 1] : 0;
                int times = s == 16 ? 3 + (int) b.take(2) : s == 17 ? 3 + (int) b.take(3) : 11 + (int) b.take(7);
                if (b.bad || i + times > lits + dists) return false;
                while (times--) lengths[i++] = v;
            }
        }
        Codes lit, dist;
        lit.make(lengths, lits);
        dist.make(lengths + lits, dists);
        for (;;) {
            const int s = lit.next(b);
            if (s < 0) return false;
            if (s == 256) break;
            if (s < 256) {
                if (n >= outBytes) return false;
                out[n++] = (unsigned char) s;
                continue;
            }
            if (s > 285) return false;
            unsigned len = kLen[s - 257] + b.take(kLenMore[s - 257]);
            const int d = dist.next(b);
            if (d < 0 || d > 29) return false;
            const unsigned back = kDist[d] + b.take(d < 2 ? 0 : (d >> 1) - 1);
            if (b.bad || back > n || len > outBytes - n) return false;
            for (; len; len--, n++) out[n] = out[n - back];
        }
    }
    return n == outBytes;
}

}  // namespace titlescene

#endif
