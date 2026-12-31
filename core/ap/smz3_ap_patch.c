#include "smz3_ap_patch.h"
#include "smz3_ap_unpack.h"
#include "../gen/smz3_md5.h"
#include "smz3_json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROM_MAX (8u << 20)
#define WORK_MAX (128u << 20)
#define STEPS_MAX 16
#define FAIL(...) do { snprintf(err, errcap, __VA_ARGS__); return -1; } while (0)

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static int manifest(const uint8_t *z, size_t n, ApBuf *m, char *err, size_t errcap)
{
    int rc = ap_unzip(z, n, "archipelago.json", m);
    if (rc == -2 || n < 4 || memcmp(z, "PK", 2)) FAIL("This is not an Archipelago patch file");
    if (rc || ap_buf_add(m, "", 1)) FAIL("This patch file is damaged");
    return 0;
}

static int mode_of(const char *game)
{
    return !strcmp(game, "Super Metroid") ? SMZ_MODE_SM : !strcmp(game, "SMZ3") ? SMZ_MODE_SMZ3 : !strcmp(game, "A Link to the Past") ? SMZ_MODE_Z3 : -1;
}

static void tidy(char *s, size_t cap)
{
    char t[128];
    ap_clean(s, t, cap < sizeof t ? cap : sizeof t);
    snprintf(s, cap, "%s", t);
}

int ap_patch_info(const uint8_t *z, size_t n, ApPatchInfo *info, char *err, size_t errcap)
{
    ApBuf m = {.max = 256 << 10};
    char game[96];
    memset(info, 0, sizeof *info);
    if (manifest(z, n, &m, err, errcap)) { ap_buf_free(&m); return -1; }
    const char *j = (const char *)m.p + strspn((const char *)m.p, " \t\r\n");
    int ok = *j == '{' && sj_str(sj_get(j, "game"), game, sizeof game) > 0;
    long long ver = ok ? sj_int(sj_get(j, "compatible_version"), 0) : 0;
    info->mode = ok ? mode_of(game) : -1;
    if (ok) {
        info->slot = (int)sj_int(sj_get(j, "player"), 0);
        if (sj_str(sj_get(j, "player_name"), info->player, sizeof info->player) < 0) info->player[0] = 0;
        if (sj_str(sj_get(j, "server"), info->server, sizeof info->server) < 0) info->server[0] = 0;
    }
    ap_buf_free(&m);
    if (!ok) FAIL("This patch file is damaged");
    tidy(game, 61); tidy(info->player, sizeof info->player); tidy(info->server, sizeof info->server);
    if (info->mode < 0) FAIL("This patch is for %.60s, not for one of the games here", game);
    if (ver > 7) FAIL("This patch needs a newer version of SMZ3");
    return 0;
}

static int tokens(uint8_t *rom, size_t rn, const uint8_t *t, size_t n)
{
    if (n < 4) return -1;
    uint32_t count = le32(t);
    size_t at = 4, work = 0;   /* a hostile file could ask for hours of copies */
    while (count--) {
        if (n - at < 9) return -1;
        int type = t[at];
        size_t off = le32(t + at + 1), size = le32(t + at + 5);
        const uint8_t *d = t + at + 9;
        if (size > n - at - 9 || off > rn) return -1;
        at += 9 + size;
        if (type == 0) {
            if (size > rn - off) return -1;
            memcpy(rom + off, d, size);
        } else if (type == 1 || type == 2) {
            if (size != 8) return -1;
            size_t len = le32(d), v = le32(d + 4);
            if (len > rn - off || (work += len) > WORK_MAX || (type == 1 ? v > rn || len > rn - v : v > 255)) return -1;
            if (type == 1) memmove(rom + off, rom + v, len);
            else memset(rom + off, (int)v, len);
        } else if (type <= 5) {
            if (!size || off >= rn) return -1;
            rom[off] = type == 3 ? rom[off] & d[0] : type == 4 ? rom[off] | d[0] : rom[off] ^ d[0];
        } else return -1;
    }
    return 0;
}

static int64_t off64(const uint8_t *p)
{
    int64_t v = p[7] & 0x7f;
    for (int i = 6; i >= 0; i--) v = v << 8 | p[i];
    return p[7] & 0x80 ? -v : v;
}

static int bsdiff(uint8_t **rom, size_t *rn, const uint8_t *d, size_t n)
{
    if (n < 32 || memcmp(d, "BSDIFF40", 8)) return -1;
    int64_t cl = off64(d + 8), dl = off64(d + 16), size = off64(d + 24);
    if (cl < 0 || dl < 0 || size <= 0 || size > ROM_MAX || (uint64_t)cl > n - 32 || (uint64_t)dl > n - 32 - (uint64_t)cl) return -1;
    ApBuf c = {.max = 16u << 20}, diff = {.max = ROM_MAX}, extra = {.max = ROM_MAX};
    uint8_t *out = malloc((size_t)size);
    int rc = -1;
    if (!out || ap_bunzip2(d + 32, (size_t)cl, &c) || ap_bunzip2(d + 32 + cl, (size_t)dl, &diff) ||
        ap_bunzip2(d + 32 + cl + dl, n - 32 - (size_t)cl - (size_t)dl, &extra)) goto out;
    int64_t np = 0, op = 0;
    size_t dp = 0, ep = 0;
    for (size_t i = 0; i + 24 <= c.n && np < size; i += 24) {
        int64_t x = off64(c.p + i), y = off64(c.p + i + 8), s = off64(c.p + i + 16);
        if (x < 0 || y < 0 || x > size - np || (uint64_t)x > diff.n - dp) goto out;
        for (int64_t k = 0; k < x; k++, op++) out[np++] = diff.p[dp++] + (op >= 0 && (uint64_t)op < *rn ? (*rom)[op] : 0);
        if (y > size - np || (uint64_t)y > extra.n - ep) goto out;
        if (y) memcpy(out + np, extra.p + ep, (size_t)y);
        np += y; ep += (size_t)y;
        if (s > ROM_MAX || s < -(int64_t)ROM_MAX) goto out;
        op += s;
        if (op > (int64_t)ROM_MAX * 4 || op < -(int64_t)ROM_MAX * 4) goto out;
    }
    if (np != size) goto out;
    free(*rom);
    *rom = out; *rn = (size_t)size;
    out = NULL;
    rc = 0;
out:
    free(out);
    ap_buf_free(&c); ap_buf_free(&diff); ap_buf_free(&extra);
    return rc;
}

static int ips(uint8_t *rom, size_t rn, const uint8_t *p, size_t n)
{
    size_t at = 5;
    if (n < 8 || memcmp(p, "PATCH", 5)) return -1;
    while (n - at >= 3 && memcmp(p + at, "EOF", 3)) {
        if (n - at < 5) return -1;
        size_t off = p[at] << 16 | p[at + 1] << 8 | p[at + 2], len = p[at + 3] << 8 | p[at + 4];
        at += 5;
        if (len) {
            if (len > n - at || off + len > rn) return -1;
            memcpy(rom + off, p + at, len);
            at += len;
        } else {
            if (n - at < 3) return -1;
            len = p[at] << 8 | p[at + 1];
            if (off + len > rn) return -1;
            memset(rom + off, p[at + 2], len);
            at += 3;
        }
    }
    return n - at >= 3 ? 0 : -1;
}

/* Both games in one 6 MB ROM, as Archipelago's combine_smz3_rom lays them out */
static uint8_t *join(const uint8_t *sm, const uint8_t *z3)
{
    uint8_t *r = calloc(1, 0x600000);
    if (!r) return NULL;
    for (size_t i = 0; i < 0x40; i++) memcpy(r + i * 0x10000 + 0x8000, sm + i * 0x8000, 0x8000);
    for (size_t i = 0; i < 0x20; i++) memcpy(r + i * 0x10000, sm + 0x200000 + i * 0x8000, 0x8000);
    for (size_t i = 0; i < 0x20; i++) memcpy(r + 0x400000 + i * 0x10000 + 0x8000, z3 + i * 0x8000, 0x8000);
    return r;
}

/* write_crc: the mirrored sum of the 3 MB ROM, its old checksum included */
static void sm_checksum(uint8_t *r)
{
    uint32_t s = 0;
    for (size_t i = 0; i < 0x300000; i++) s += i < 0x200000 ? r[i] : 2u * r[i];
    r[0x7fdc] = (uint8_t)~s; r[0x7fdd] = (uint8_t)(~s >> 8);
    r[0x7fde] = (uint8_t)s; r[0x7fdf] = (uint8_t)(s >> 8);
}

static int base_ok(const uint8_t *rom, size_t n, size_t want, const char *md5)
{
    char hex[33];
    if (!rom || n != want) return 0;
    smz_md5_hex(rom, n, hex);
    return !strcmp(hex, md5);
}

static int entry(const uint8_t *z, size_t n, const char *step, ApBuf *b)
{
    char name[96];
    const char *args = sj_next(sj_first(step));
    return sj_str(sj_first(args), name, sizeof name) <= 0 || ap_unzip(z, n, name, b) ? -1 : 0;
}

/* One step of the manifest's procedure on the ROM */
static int run_step(const uint8_t *z, size_t n, const char *step, uint8_t **rom, size_t *rn, char *err, size_t errcap)
{
    char what[48];
    ApBuf b = {.max = 16u << 20};
    int rc = -1;
    if (sj_str(sj_first(step), what, sizeof what) <= 0) FAIL("This patch file is damaged");
    if (!strcmp(what, "apply_tokens")) rc = entry(z, n, step, &b) || tokens(*rom, *rn, b.p, b.n);
    else if (!strcmp(what, "apply_bsdiff4")) rc = entry(z, n, step, &b) || bsdiff(rom, rn, b.p, b.n);
    else if (!strcmp(what, "apply_basepatch")) rc = *rn != 0x600000 || ap_inflate(ap_zsm_ips, ap_zsm_ips_len, 0, &b) || ips(*rom, *rn, b.p, b.n);
    else if (!strcmp(what, "write_crc")) { if (*rn == 0x300000) { sm_checksum(*rom); rc = 0; } }
    else FAIL("This patch needs a newer version of SMZ3");
    ap_buf_free(&b);
    if (rc) FAIL("This patch file is damaged");
    return 0;
}

uint8_t *ap_patch_rom(const uint8_t *z, size_t n, const uint8_t *sm, size_t sm_n, const uint8_t *z3, size_t z3_n, size_t *len, char *err, size_t errcap)
{
    ApPatchInfo in;
    if (ap_patch_info(z, n, &in, err, errcap)) return NULL;
    int need_sm = in.mode != SMZ_MODE_Z3, need_z3 = in.mode != SMZ_MODE_SM;
    if (need_sm && !base_ok(sm, sm_n, 0x300000, SMZ_MD5_SM)) { snprintf(err, errcap, "The Super Metroid (JU) ROM is needed first"); return NULL; }
    if (need_z3 && !base_ok(z3, z3_n, 0x100000, SMZ_MD5_Z3)) { snprintf(err, errcap, "The A Link to the Past (Japan 1.0) ROM is needed first"); return NULL; }
    size_t rn = in.mode == SMZ_MODE_SMZ3 ? 0x600000 : need_sm ? sm_n : z3_n;
    uint8_t *rom = in.mode == SMZ_MODE_SMZ3 ? join(sm, z3) : malloc(rn);
    ApBuf m = {.max = 256 << 10};
    if (!rom || manifest(z, n, &m, err, errcap)) { if (!rom) snprintf(err, errcap, "Not enough memory"); goto bad; }
    if (in.mode != SMZ_MODE_SMZ3) memcpy(rom, need_sm ? sm : z3, rn);
    const char *steps = sj_get((const char *)m.p + strspn((const char *)m.p, " \t\r\n"), "procedure");
    if (!steps) {   /* from before the manifest listed the steps */
        ApBuf d = {.max = 16u << 20};
        int rc = ap_unzip(z, n, "delta.bsdiff4", &d) || bsdiff(&rom, &rn, d.p, d.n);
        ap_buf_free(&d);
        if (rc) { snprintf(err, errcap, "This patch file is damaged"); goto bad; }
    }
    int left = STEPS_MAX;
    for (const char *s = steps ? sj_first(steps) : NULL; s; s = sj_next(s)) {
        if (!left--) { snprintf(err, errcap, "This patch file is damaged"); goto bad; }
        if (run_step(z, n, s, &rom, &rn, err, errcap)) goto bad;
    }
    if (rn != (in.mode == SMZ_MODE_SMZ3 ? 0x600000u : in.mode == SMZ_MODE_SM ? 0x300000u : 0x400000u) && !(in.mode == SMZ_MODE_Z3 && rn == 0x200000)) {
        snprintf(err, errcap, "This patch file is damaged");
        goto bad;
    }
    ap_buf_free(&m);
    *len = rn;
    return rom;
bad:
    ap_buf_free(&m);
    free(rom);
    return NULL;
}
