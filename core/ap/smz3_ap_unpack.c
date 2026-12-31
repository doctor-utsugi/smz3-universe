#include "smz3_ap_unpack.h"
#include <stdlib.h>
#include <string.h>

static int room(ApBuf *b, size_t n)
{
    if (n > b->max || b->n > b->max - n) return -1;
    if (b->n + n <= b->cap) return 0;
    size_t c = b->cap ? b->cap : 4096;
    while (c < b->n + n) c *= 2;
    if (c > b->max) c = b->max;
    uint8_t *p = realloc(b->p, c);
    if (!p) return -1;
    b->p = p; b->cap = c;
    return 0;
}

int ap_buf_add(ApBuf *b, const void *data, size_t n)
{
    if (!n) return 0;
    if (room(b, n)) return -1;
    memcpy(b->p + b->n, data, n);
    b->n += n;
    return 0;
}

void ap_buf_free(ApBuf *b) { free(b->p); b->p = NULL; b->n = b->cap = 0; }

/* ---- deflate (RFC 1951) ---- */

typedef struct { const uint8_t *p, *end; uint32_t bits; int n, bad; } In;
typedef struct { uint16_t count[16], sym[288]; } Huff;

static int take(In *s, int n)
{
    while (s->n < n) {
        if (s->p == s->end) { s->bad = 1; return 0; }
        s->bits |= (uint32_t)*s->p++ << s->n;
        s->n += 8;
    }
    int v = (int)(s->bits & ((1u << n) - 1));
    s->bits >>= n; s->n -= n;
    return v;
}

static int huff_make(Huff *h, const uint8_t *len, int n)
{
    uint16_t at[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    int left = 1;
    for (int i = 1; i < 16; i++) if ((left = left * 2 - h->count[i]) < 0) return -1;
    at[1] = 0;
    for (int i = 1; i < 15; i++) at[i + 1] = at[i] + h->count[i];
    for (int i = 0; i < n; i++) if (len[i]) h->sym[at[len[i]]++] = (uint16_t)i;
    h->count[0] = 0;
    return left;
}

static int huff_get(In *s, const Huff *h)
{
    int code = 0, first = 0, at = 0;
    for (int i = 1; i < 16; i++) {
        code |= take(s, 1);
        if (s->bad) return -1;
        int c = h->count[i];
        if (code - c < first) return h->sym[at + code - first];
        at += c; first = (first + c) << 1; code <<= 1;
    }
    return -1;
}

static int inflate_codes(In *s, const Huff *lit, const Huff *dist, ApBuf *out)
{
    static const uint16_t LB[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const uint8_t LX[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t DB[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const uint8_t DX[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    for (;;) {
        int c = huff_get(s, lit);
        if (c < 0) return -1;
        if (c == 256) return 0;
        if (c < 256) {
            if (room(out, 1)) return -1;
            out->p[out->n++] = (uint8_t)c;
            continue;
        }
        if ((c -= 257) >= 29) return -1;
        size_t len = LB[c] + (size_t)take(s, LX[c]);
        int d = huff_get(s, dist);
        if (d < 0 || d >= 30) return -1;
        size_t back = DB[d] + (size_t)take(s, DX[d]);
        if (s->bad || back > out->n || room(out, len)) return -1;
        for (; len; len--, out->n++) out->p[out->n] = out->p[out->n - back];
    }
}

int ap_inflate(const uint8_t *in, size_t n, int partial, ApBuf *out)
{
    static const uint8_t ORDER[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    In s = {in, in + n, 0, 0, 0};
    for (int last = 0; !last;) {
        if (partial && s.p == s.end) return 0;
        last = take(&s, 1);
        int type = take(&s, 2);
        if (s.bad || type == 3) return -1;
        if (!type) {
            s.bits = 0; s.n = 0;
            if (s.end - s.p < 4) return -1;
            size_t len = s.p[0] | s.p[1] << 8, inv = s.p[2] | s.p[3] << 8;
            s.p += 4;
            if (len != (~inv & 0xffff) || (size_t)(s.end - s.p) < len || ap_buf_add(out, s.p, len)) return -1;
            s.p += len;
            continue;
        }
        uint8_t len[320];
        Huff lit, dist;
        int nl = 288, nd = 30;
        if (type == 1) {
            for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            memset(len + 288, 5, 30);
        } else {
            nl = take(&s, 5) + 257; nd = take(&s, 5) + 1;
            int nc = take(&s, 4) + 4, i = 0;
            uint8_t cl[19] = {0};
            Huff h;
            for (; i < nc; i++) cl[ORDER[i]] = (uint8_t)take(&s, 3);
            if (s.bad || nl > 286 || nd > 30 || huff_make(&h, cl, 19)) return -1;
            for (i = 0; i < nl + nd;) {
                int c = huff_get(&s, &h), rep, v = 0;
                if (c < 0) return -1;
                if (c < 16) { len[i++] = (uint8_t)c; continue; }
                if (c == 16) { if (!i) return -1; v = len[i - 1]; rep = 3 + take(&s, 2); }
                else rep = c == 17 ? 3 + take(&s, 3) : 11 + take(&s, 7);
                if (s.bad || i + rep > nl + nd) return -1;
                while (rep--) len[i++] = (uint8_t)v;
            }
            if (!len[256]) return -1;
        }
        if (huff_make(&lit, len, nl) < 0 || huff_make(&dist, len + nl, nd) < 0) return -1;
        if (inflate_codes(&s, &lit, &dist, out)) return -1;
    }
    return 0;
}

/* ---- bzip2 ---- */

typedef struct { const uint8_t *p, *end; uint64_t bits; int n, bad; } Bz;

static uint32_t bz(Bz *s, int n)
{
    while (s->n < n) {
        if (s->p == s->end) { s->bad = 1; return 0; }
        s->bits = s->bits << 8 | *s->p++;
        s->n += 8;
    }
    s->n -= n;
    return (uint32_t)(s->bits >> s->n) & (uint32_t)((1ull << n) - 1);
}

typedef struct { int32_t limit[22], base[22]; uint16_t perm[258]; int min, max; } BzTree;

static uint32_t bz_crc(uint32_t crc, uint8_t c)
{
    crc ^= (uint32_t)c << 24;
    for (int i = 0; i < 8; i++) crc = crc << 1 ^ (crc & 0x80000000u ? 0x04c11db7u : 0);
    return crc;
}

static int bz_block(Bz *s, uint32_t *tt, uint32_t cap, uint32_t crc_want, ApBuf *out)
{
    static uint32_t crct[256];
    if (!crct[1]) for (int i = 0; i < 256; i++) crct[i] = bz_crc(0, (uint8_t)i);
    if (bz(s, 1)) return -1;   /* the randomised blocks of bzip2 0.9 */
    uint32_t orig = bz(s, 24), used = bz(s, 16);
    uint8_t seq[256], mtf[256], *sel = NULL;
    int ns = 0, rc = -1;
    for (int i = 0; i < 16; i++) {
        if (!(used & 0x8000u >> i)) continue;
        uint32_t m = bz(s, 16);
        for (int j = 0; j < 16; j++) if (m & 0x8000u >> j) seq[ns++] = (uint8_t)(i * 16 + j);
    }
    int alpha = ns + 2, groups = (int)bz(s, 3), nsel = (int)bz(s, 15);
    if (s->bad || !ns || groups < 2 || groups > 6 || !nsel) return -1;
    BzTree *t = malloc(sizeof *t * 6);
    sel = malloc((size_t)nsel);
    if (!t || !sel) goto out;
    for (int i = 0; i < 6; i++) mtf[i] = (uint8_t)i;
    for (int i = 0; i < nsel; i++) {
        int j = 0;
        while (bz(s, 1)) if (++j >= groups) goto out;
        uint8_t v = mtf[j];
        for (; j; j--) mtf[j] = mtf[j - 1];
        sel[i] = mtf[0] = v;
    }
    for (int g = 0; g < groups; g++) {
        uint8_t len[258];
        int l = (int)bz(s, 5);
        for (int i = 0; i < alpha; i++) {
            for (;;) {
                if (l < 1 || l > 20 || s->bad) goto out;
                if (!bz(s, 1)) break;
                l += bz(s, 1) ? -1 : 1;
            }
            len[i] = (uint8_t)l;
        }
        BzTree *b = &t[g];
        int k = 0, count[22] = {0};
        b->min = 20; b->max = 1;
        for (int i = 0; i < alpha; i++) { if (len[i] < b->min) b->min = len[i]; if (len[i] > b->max) b->max = len[i]; count[len[i]]++; }
        for (int n = 1; n <= 20; n++) for (int i = 0; i < alpha; i++) if (len[i] == n) b->perm[k++] = (uint16_t)i;
        int code = 0, at = 0;
        for (int n = b->min; n <= b->max; n++) {
            b->base[n] = at - code;
            code += count[n]; at += count[n];
            b->limit[n] = code - 1;
            code <<= 1;
        }
    }
    uint32_t cnt[256] = {0}, n = 0, run = 0, runbit = 1;
    for (int i = 0; i < 256; i++) mtf[i] = (uint8_t)i;
    for (int at = 0, left = 0;;) {
        if (!left) { if (at >= nsel) goto out; left = 50; at++; }
        left--;
        const BzTree *b = &t[sel[at - 1]];
        int l = b->min, code = (int)bz(s, l);
        while (l <= b->max && code > b->limit[l]) { code = code << 1 | (int)bz(s, 1); l++; }
        if (s->bad || l > b->max || code + b->base[l] < 0 || code + b->base[l] >= alpha) goto out;
        int v = b->perm[code + b->base[l]];
        if (v <= 1) {
            if (runbit > cap) goto out;
            run += runbit << v; runbit <<= 1;
            continue;
        }
        if (run) {
            if (run > cap - n) goto out;
            uint8_t c = seq[mtf[0]];
            cnt[c] += run;
            while (run) { tt[n++] = c; run--; }
        }
        runbit = 1;
        if (v == alpha - 1) break;
        if (n >= cap) goto out;
        int j = v - 1;
        uint8_t m = mtf[j];
        for (; j; j--) mtf[j] = mtf[j - 1];
        mtf[0] = m;
        cnt[seq[m]]++;
        tt[n++] = seq[m];
    }
    if (orig >= n) goto out;
    for (uint32_t i = 0, sum = 0; i < 256; i++) { uint32_t c = cnt[i]; cnt[i] = sum; sum += c; }
    for (uint32_t i = 0; i < n; i++) tt[cnt[tt[i] & 0xff]++] |= i << 8;
    uint32_t pos = tt[orig] >> 8, crc = 0xffffffffu;
    int prev = -1, same = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t c = (uint8_t)tt[pos];
        pos = tt[pos] >> 8;
        size_t rep = 1;
        if (same == 4) { rep = c; c = (uint8_t)prev; same = 0; prev = -1; }
        else { same = c == prev ? same + 1 : 1; prev = c; }
        if (room(out, rep)) goto out;
        while (rep--) { out->p[out->n++] = c; crc = crc << 8 ^ crct[crc >> 24 ^ c]; }
    }
    rc = ~crc == crc_want ? 0 : -1;
out:
    free(t); free(sel);
    return rc;
}

int ap_bunzip2(const uint8_t *in, size_t n, ApBuf *out)
{
    if (n < 14 || memcmp(in, "BZh", 3) || in[3] < '1' || in[3] > '9') return -1;
    uint32_t cap = (uint32_t)(in[3] - '0') * 100000;
    uint32_t *tt = malloc(cap * sizeof *tt);
    if (!tt) return -1;
    Bz s = {in + 4, in + n, 0, 0, 0};
    int rc = -1;
    for (;;) {
        uint32_t a = bz(&s, 24), b = bz(&s, 24), crc = bz(&s, 32);
        if (s.bad) break;
        if (a == 0x177245 && b == 0x385090) { rc = 0; break; }
        if (a != 0x314159 || b != 0x265359 || bz_block(&s, tt, cap, crc, out)) break;
    }
    free(tt);
    return rc;
}

/* ---- zip ---- */

static uint32_t le(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }

int ap_unzip(const uint8_t *z, size_t n, const char *name, ApBuf *out)
{
    if (n < 22) return -1;
    size_t e = n - 22, low = n > 22 + 65535 ? n - 22 - 65535 : 0;
    while (le(z + e, 4) != 0x06054b50) if (e-- == low) return -1;
    size_t count = le(z + e + 10, 2), at = le(z + e + 16, 4), want = strlen(name);
    while (count--) {
        if (at > n || n - at < 46 || le(z + at, 4) != 0x02014b50) return -1;
        const uint8_t *c = z + at;
        size_t method = le(c + 10, 2), packed = le(c + 20, 4), size = le(c + 24, 4), nl = le(c + 28, 2), local = le(c + 42, 4);
        if (n - at - 46 < nl) return -1;
        if (nl != want || memcmp(c + 46, name, nl)) { at += 46 + nl + le(c + 30, 2) + le(c + 32, 2); continue; }
        if (le(c + 8, 2) & 1 || local > n || n - local < 30 || le(z + local, 4) != 0x04034b50) return -1;
        size_t data = local + 30 + le(z + local + 26, 2) + le(z + local + 28, 2), was = out->n;
        if (data > n || n - data < packed || size > out->max) return -1;
        if (method ? method != 8 || ap_inflate(z + data, packed, 0, out) : ap_buf_add(out, z + data, packed)) return -1;
        if (out->n - was != size) return -1;
        uint32_t crc = 0xffffffffu;
        for (size_t i = was; i < out->n; i++) {
            crc ^= out->p[i];
            for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (crc & 1 ? 0xedb88320u : 0);
        }
        return ~crc == le(c + 16, 4) ? 0 : -1;
    }
    return -2;
}

/* s into out: control characters and halves of a surrogate pair become '?', and it is cut at a whole character */
void ap_clean(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    for (const uint8_t *p = (const uint8_t *)s; *p;) {
        int k = *p < 0x80 ? 1 : *p < 0xe0 ? 2 : *p < 0xf0 ? 3 : 4, ok = *p >= 32 && *p != 127 && !(*p >= 0x80 && *p < 0xc2) && *p < 0xf5;
        for (int i = 1; i < k && ok; i++) ok = (p[i] & 0xc0) == 0x80;
        if (ok && *p == 0xed && p[1] >= 0xa0) { p += 3; if (n + 1 >= cap) break; out[n++] = '?'; continue; }
        if (!ok) k = 1;
        if (n + (size_t)k >= cap) break;
        if (ok) memcpy(out + n, p, (size_t)k); else out[n] = '?';
        n += (size_t)k; p += k;
    }
    out[n] = 0;
}
