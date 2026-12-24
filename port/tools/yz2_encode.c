/* Encoder for Capcom's yz2 streams (format: tools/motion/yz2.py): greedy with one step of lookahead over the 512-entry
 * dictionary rings the decoder itself builds. Own code; built on demand by port/tools/yz2_pack.py:
 *   cc -O3 -shared -fPIC -o yz2_encode.so yz2_encode.c
 * yz2_encode() gives the stream's length (without the text header), 0 when `cap` is too small. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int n, bits, range, total; uint32_t f[0x500], s[0x500], q[0x500]; } Model;
typedef struct { uint8_t count; uint32_t start; } Step;

static void init(Model* m, int n)
{
    uint32_t sum = 0;
    m->n = n;
    for (int i = 0; i < n; i++) {
        m->f[i] = 0x8000 / n + (i < 0x8000 % n);
        m->s[i] = sum;
        sum += m->f[i];
        m->q[i] = 1;
    }
    m->total = n;
    m->bits = 1;
    while (m->bits <= 14 && n >= (1 << m->bits)) m->bits++;
    m->range = 1 << m->bits;
}

static void update(Model* m, int s)
{
    uint32_t run = 0;
    m->q[s]++;
    m->total++;
    if (m->bits <= 14) {
        if (m->total == m->range) {
            int sh = 15 - m->bits;
            for (int i = 0; i < m->n; i++) { m->f[i] = m->q[i] << sh; m->s[i] = run; run += m->f[i]; }
            m->bits++;
            m->range = 1 << m->bits;
        }
    } else if (m->total > 0x7FFF) {
        uint32_t total = 0;
        for (int i = 0; i < m->n; i++) {
            m->f[i] = m->q[i]; m->s[i] = run; run += m->q[i];
            if (m->q[i] > 1) m->q[i] >>= 1;
            total += m->q[i];
        }
        m->total = total;
    }
}

static float LOG[0x8001];
static float cost(const Model* m, int s) { return LOG[m->f[s]]; }

typedef struct { uint32_t cnt, ptr[512], len[512]; } Ring;
typedef struct { int sym, len; float gain; } Match;

/* the best run for position o: its bits against writing the same bytes as literals */
static Match find(const uint8_t* d, uint32_t n, uint32_t o, const Ring* g, const Model* mm, const Model* sm)
{
    Match b = { -1, 1, 0 };
    uint32_t max = n - o;
    static float lit[0x10001];
    uint32_t done = 0;
    if (max > 0xFFFE) max = 0xFFFE;
    lit[0] = 0;
    for (uint32_t k = 1; k <= 512; k++) {
        uint32_t slot = (g->cnt - k) & 511, p = g->ptr[slot], l = 0, sl = g->len[slot];
        int s = 512 - k;
        if (!sl) break; /* never written */
        while (l < max && d[p + l] == d[o + l]) l++;
        if (!l) continue;
        for (; done < l; done++) lit[done + 1] = lit[done] + cost(mm, 0x400 + d[o + done]);
        if (sl <= l) {
            float v = lit[sl] - cost(mm, 0x200 + s);
            if (v > b.gain) { b.sym = 0x200 + s; b.len = sl; b.gain = v; }
        }
        if (l >= 2) {
            float v = lit[l] - cost(mm, s);
            if (l + 1 <= 255) v -= cost(sm, l + 1);
            else v -= cost(sm, 2) + cost(sm, (l + 1) >> 8) + cost(sm, (l + 1) & 255);
            if (v > b.gain) { b.sym = s; b.len = l; b.gain = v; }
        }
    }
    return b;
}

#include <math.h>
size_t yz2_encode(const uint8_t* d, uint32_t n, uint8_t* out, size_t cap)
{
    static Model mm, sm;
    Ring* rings = calloc(256, sizeof(Ring));
    Step* st = malloc(((size_t) n + 1024) * 2 * sizeof(Step));
    size_t ns = 0, total = 1;
    uint32_t R = 0x80, o = 0, scan = 0;
    if (!rings || !st) return 0;
    LOG[0] = 40;
    for (int i = 1; i <= 0x8000; i++) LOG[i] = 15 - log2f((float) i);
    init(&mm, 0x500);
    init(&sm, 0x100);
#define PUT(m, sy) do { Step e; int s_ = (sy); uint32_t step; e.count = 0; \
        if (R <= 0x800000) { e.count = R > 0x8000 ? 1 : R > 0x80 ? 2 : 3; R <<= e.count * 8; } \
        step = R >> 14; e.start = step * (m).s[s_]; st[ns++] = e; total += e.count; R = (step * (m).f[s_]) >> 1; update(&(m), s_); } while (0)
    while (o < n) {
        uint32_t len = 1;
        Match a = { -1, 1, 0 };
        if (o) a = find(d, n, o, &rings[d[scan]], &mm, &sm);
        if (a.sym >= 0 && a.len < 64 && o + 1 < n) { /* a literal first, when the next place has a clearly better run */
            Match b = find(d, n, o + 1, &rings[d[o]], &mm, &sm);
            if (b.gain > a.gain + 1) a.sym = -1;
        }
        if (a.sym < 0) {
            PUT(mm, 0x400 + d[o]);
        } else {
            len = a.len;
            PUT(mm, a.sym);
            if (a.sym < 0x200) {
                uint32_t t = len + 1;
                if (t <= 255 && t > 2) PUT(sm, t);
                else { PUT(sm, 2); PUT(sm, t >> 8); PUT(sm, t & 255); }
            }
        }
        o += len;
        if (scan < o - 1) {
            Ring* g = &rings[d[scan]];
            g->ptr[g->cnt] = scan + 1;
            g->len[g->cnt] = len;
            g->cnt = (g->cnt + 1) & 511;
            scan = o - 1;
        }
    }
    if (total > cap) { free(rings); free(st); return 0; }
    { /* back to front: undo every subtraction and renormalisation from a final rest of 0 */
        uint64_t c = 0;
        size_t w = total;
        while (ns--) {
            c += st[ns].start;
            for (int k = 0; k < st[ns].count; k++) { out[--w] = (uint8_t) c; c >>= 8; }
        }
        out[0] = (uint8_t) c;
    }
    free(rings);
    free(st);
    return total;
}
