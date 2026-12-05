/* The graphics tour and the completion check of tools/qa/tour.py.
 *   qa_tour ROM KIND OUTDIR STEP...
 * KIND: smz3, z3, sm, mr (the generated ROMs), basesm, basez3 (the original games), z3coop (z3 with the co-op hooks).
 * It boots the ROM into play, takes a "hub" save state per game, then runs each STEP from its game's hub:
 *   sm:NAME:ROOM          a door transition into Super Metroid room ROOM ($8F address, hex)
 *   ze:NAME:ENTRANCE[:L]  ALttP: the underworld load of entrance ENTRANCE (hex); L: with the lamp
 *   zx:NAME:ROOM[:[cN][b|l]] ALttP: out of room ROOM (hex) to the overworld; cN: a cave's exit back to kept position N
 *                         (OW_CACHE); b: every bombable entrance bombed at the load, l: bombed after the load, while Link
 *                         stands there (what a co-op partner's bomb does)
 *   tozelda / tometroid   SMZ3: through a portal into the other game; the arrival is the other game's hub from then on
 *   endsm / endz3         drive the game's ending (the last hit and the trigger run in the game); in SMZ3 the first
 *                         one only marks its game done and the run goes on, the second one ends it
 *   hub:NAME              a picture of the hub
 *   mapz3                 list every ALttP entrance: room, lights out, exit area
 * Debugging: QA_TRACE=1 logs the door, hub, boss and ship steps on stderr; QA_SNAP=N saves a picture every N frames of
 * a boss fight (dbg_*.png).
 * Each place writes NAME.png (the picture), NAME.l1.png and NAME.l2.png (the same frame with background layer 1 or 2
 * alone, no sprites) and a line in OUTDIR/tour.tsv:
 *   name ok|FAIL why room counter_moved blank_fraction */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "libretro.h"
#include "smz3_state.h"
#include "smz3_rom.h"
#include "z3_rom.h"

enum { PAD_B = 1 << 0, PAD_Y = 1 << 1, PAD_SELECT = 1 << 2, PAD_START = 1 << 3, PAD_UP = 1 << 4, PAD_DOWN = 1 << 5,
       PAD_LEFT = 1 << 6, PAD_RIGHT = 1 << 7, PAD_A = 1 << 8, PAD_X = 1 << 9, PAD_L = 1 << 10, PAD_R = 1 << 11 };

/* ---- the emulator, with the sprite layer switchable (the core's snes9x_layer_5 option) ---- */
static uint32_t g_pic[512 * 480];
static int g_w, g_h, g_pad, g_noobj, g_dirty, g_565;
static bool env_cb(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
        enum retro_pixel_format f = *(enum retro_pixel_format *)data;
        g_565 = f == RETRO_PIXEL_FORMAT_RGB565;
        return f == RETRO_PIXEL_FORMAT_XRGB8888 || g_565;
    }
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)data = false; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = "."; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = data;
        if (v->key && !strncmp(v->key, "snes9x_layer_", 13) && v->key[13] >= '1' && v->key[13] <= '5' && !v->key[14]) {
            v->value = g_noobj >> (v->key[13] - '1') & 1 ? "disabled" : "enabled";   /* g_noobj: bit n = layer n+1 off */
            return true;
        }
        return false;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *)data = g_dirty; g_dirty = 0; return true;
    default: return false;
    }
}
static void video_cb(const void *data, unsigned w, unsigned h, size_t pitch)
{
    if (!data || w > 512 || h > 480) return;
    for (unsigned y = 0; y < h; y++) {
        if (!g_565) { memcpy(g_pic + y * w, (const uint8_t *)data + y * pitch, w * 4); continue; }
        const uint16_t *src = (const uint16_t *)((const uint8_t *)data + y * pitch);
        for (unsigned x = 0; x < w; x++) {
            uint32_t p = src[x], r = p >> 11 & 31, g = p >> 5 & 63, b = p & 31;
            g_pic[y * w + x] = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
        }
    }
    g_w = w; g_h = h;
}
static size_t audio_batch_cb(const int16_t *d, size_t n) { (void)d; return n; }
static void audio_cb(int16_t l, int16_t r) { (void)l; (void)r; }
static void poll_cb(void) {}
static int16_t input_cb(unsigned port, unsigned dev, unsigned idx, unsigned id)
{
    (void)idx;
    if (port || dev != RETRO_DEVICE_JOYPAD) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)g_pad;
    return id < 16 ? (g_pad >> id) & 1 : 0;
}

static uint8_t *W, *S;
static size_t SLEN;
static long g_frames;
static void frame(int pad) { g_pad = pad; retro_run(); g_frames++; }
static void frames(int n, int pad) { while (n-- > 0) frame(pad); }
static int r8(int a) { return W[a]; }
static int r16(int a) { return W[a] | W[a + 1] << 8; }
static void w8(int a, int v) { W[a] = (uint8_t)v; }
static void w16(int a, int v) { W[a] = (uint8_t)v; W[a + 1] = (uint8_t)(v >> 8); }

typedef struct { uint8_t *buf; size_t len; } State;
static State st_save(void) { State s; s.len = retro_serialize_size(); s.buf = malloc(s.len); retro_serialize(s.buf, s.len); return s; }
static void st_load(State s) { retro_unserialize(s.buf, s.len); }

/* ---- PNG ---- */
static void be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *type, const uint8_t *d, uint32_t n)
{
    uint8_t h[8]; be32(h, n); memcpy(h + 4, type, 4); fwrite(h, 1, 8, f);
    if (n) fwrite(d, 1, n, f);
    uint32_t c = crc32(0, (const uint8_t *)type, 4);
    if (n) c = crc32(c, d, n);   /* zlib resets the CRC when given NULL */
    be32(h, c); fwrite(h, 1, 4, f);
}
static void png_write(const char *path, const uint32_t *px, int w, int h)
{
    size_t raw_n = (size_t)h * (w * 3 + 1);
    uint8_t *raw = malloc(raw_n), *z;
    for (int y = 0; y < h; y++) {
        uint8_t *r = raw + (size_t)y * (w * 3 + 1);
        *r++ = 0;
        for (int x = 0; x < w; x++) { uint32_t p = px[y * w + x]; *r++ = p >> 16; *r++ = p >> 8; *r++ = p; }
    }
    uLongf zn = compressBound(raw_n);
    z = malloc(zn);
    compress2(z, &zn, raw, raw_n, 6);
    FILE *f = fopen(path, "wb");
    if (!f) { free(raw); free(z); return; }
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    uint8_t ih[13]; be32(ih, w); be32(ih + 4, h); ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;
    chunk(f, "IHDR", ih, 13); chunk(f, "IDAT", z, zn); chunk(f, "IEND", NULL, 0);
    fclose(f); free(raw); free(z);
}

/* ---- the ROM ---- */
static uint8_t *ROM;
static size_t ROMLEN;
static const char *KIND, *OUT;
static int is_smz3, is_sm, is_z3, is_mr;
static FILE *TSV;
static char g_info[256];

/* a Super Metroid LoROM address in the file (the SMZ3 layout moves the SM half, core/gen/smz3_rom.c) */
static const uint8_t *sm_rom(int bank, int addr)
{
    long o = (long)(bank & 0x7F) * 0x8000 + (addr & 0x7FFF);
    if (is_smz3) {
        int hi = o < 0x200000; long base = hi ? o : o - 0x200000; long i = base / 0x8000 + (hi ? 1 : 0);
        o = base + i * 0x8000;
    }
    return o >= 0 && (size_t)o + 16 <= ROMLEN ? ROM + o : NULL;
}

/* ---- which game runs ---- */
static int cur_game(void)   /* 1 ALttP, 2 SM */
{
    if (is_sm) return 2;
    if (is_z3) return 1;
    return S && SLEN > 0x33FE && S[0x33FE] == 0x00 ? 1 : 2;
}
static int sm_in_play(void) { return r16(0x998) == 8; }
static int z3_in_play(void) { return (r8(0x10) == 0x07 || r8(0x10) == 0x09) && r8(0x11) == 0; }
static int counter(void) { return cur_game() == 1 ? r8(0x1A) : r16(0x5B6); }

static int wait_until(int (*ok)(void), int max, int pad)
{
    for (int i = 0; i < max; i++) { if (ok()) return i; frame(pad); }
    return ok() ? max : -1;
}

/* ---- a place: settle, check, save both pictures ---- */
static uint32_t pic_full[512 * 480];
static double blank_fraction(const uint32_t *p, int n)
{
    /* the share of the most common colour */
    static uint32_t col[64]; static int cnt[64]; int k = 0, best = 0;
    for (int i = 0; i < n; i += 7) {
        int j; for (j = 0; j < k && col[j] != p[i]; j++) ;
        if (j == k) { if (k == 64) continue; col[k] = p[i]; cnt[k++] = 0; }
        if (++cnt[j] > best) best = cnt[j];
    }
    return (double)best / ((n + 6) / 7);
}
static void shoot(const char *name, const char *why_bad, int room)
{
    char path[1024];
    int c0 = counter(), moved = 0;
    for (int i = 0; i < 60; i++) { frame(0); if (counter() != c0) moved = 1; }
    /* the same frame three times from one state: the whole picture, background layer 1 alone, layer 2 alone */
    State s = st_save();
    frame(0);
    int w = g_w, h = g_h;
    memcpy(pic_full, g_pic, (size_t)w * h * 4);
    snprintf(path, sizeof path, "%s/%s.png", OUT, name); png_write(path, pic_full, w, h);
    for (int layer = 1; layer <= 2; layer++) {
        st_load(s);
        g_noobj = 0x1F & ~(1 << (layer - 1)); g_dirty = 1;
        frame(0);
        snprintf(path, sizeof path, "%s/%s.l%d.png", OUT, name, layer); png_write(path, g_pic, g_w, g_h);
    }
    g_noobj = 0; g_dirty = 1;
    st_load(s);
    free(s.buf);
    double bl = blank_fraction(pic_full, w * h);
    const char *why = why_bad ? why_bad : !moved ? "frame counter frozen" : bl > 0.985 ? "blank screen" : NULL;
    fprintf(TSV, "%s\t%s\t%s\t%x\t%d\t%.3f\t%s\n", name, why ? "FAIL" : "ok", why ? why : "", room, moved, bl, g_info);
    g_info[0] = 0;
    fflush(TSV);
    printf("%-28s %s %s\n", name, why ? "FAIL" : "ok", why ? why : "");
    fflush(stdout);
}

static void png_snap(const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.png", OUT, name);
    png_write(path, g_pic, g_w, g_h);
}

/* ---- Super Metroid ---- */
static State hub_sm, hub_z3;
static int have_sm, have_z3;

static void sm_equip(void)
{
    w16(0x9A2, 0xF32F); w16(0x9A4, 0xF32F);   /* every item */
    w16(0x9A6, 0x100B); w16(0x9A8, 0x100F);   /* wave, ice, plasma, charge (spazer collected) */
    w16(0x9C2, 1499); w16(0x9C4, 1499); w16(0x9C6, 230); w16(0x9C8, 230); w16(0x9CA, 50); w16(0x9CC, 50);
    w16(0x9CE, 50); w16(0x9D0, 50);
    for (int a = 0xD820; a < 0xD830; a++) w8(a, 0);
    w8(0xD820, 0x01);                          /* Zebes awake */
}

/* door entries (12 bytes in bank $83) that lead into the room: room pointer, flags, direction, cap x/y, screen x/y,
 * distance, door ASM */
static int sm_doors_into(int room, int *out, int max)
{
    int n = 0, el[64], ne = 0;
    for (int a = 0x8000; a < 0xFFF4 && n < max; a++) {
        const uint8_t *d = sm_rom(0x83, a);
        if (!d || (d[0] | d[1] << 8) != room) continue;
        int asmp = d[10] | d[11] << 8;
        if ((d[3] & 0x7F) > 7 || (asmp && asmp < 0x8000)) continue;
        if (d[2] & 0x80) { if (ne < 64) el[ne++] = a; }   /* elevators last */
        else out[n++] = a;
    }
    for (int i = 0; i < ne && n < max; i++) out[n++] = el[i];
    return n;
}

static int sm_door(int door)
{
    /* as the door block code at $94:93B5 does; state 9 runs $099C, the door transition's first step $82:E17D */
    w16(0x78D, door);
    w16(0x99C, 0xE17D);
    w16(0xE16, 0);
    w16(0x998, 9);
    for (int i = 0; i < 900; i++) {
        frame(0);
        if (getenv("QA_TRACE") && i % 4 == 0) fprintf(stderr, "door %04X i=%d state %04X room %04X\n", door, i, r16(0x998), r16(0x79B));
        if (r16(0x998) == 8 && i > 10) return 0;
        if (cur_game() != 2) return 1;   /* a portal */
    }
    return -1;
}

static int sm_goto(int room, char *why, size_t whylen)
{
    int doors[32], n = sm_doors_into(room, doors, 32);
    if (!n) { snprintf(why, whylen, "no door into room %04X", room); return -1; }
    for (int i = 0; i < n; i++) {
        st_load(hub_sm);
        if (sm_door(doors[i]) == 0 && r16(0x79B) == room) return 0;
    }
    snprintf(why, whylen, "no door of %d reached room %04X (state %04X room %04X)", n, room, r16(0x998), r16(0x79B));
    return -1;
}

/* ---- ALttP ---- */
static void z3_equip(void)
{
    static const struct { int a, v; } it[] = {
        {0xF340, 3}, {0xF341, 1}, {0xF342, 1}, {0xF343, 10}, {0xF344, 1}, {0xF345, 1}, {0xF346, 1}, {0xF347, 1},
        {0xF348, 1}, {0xF349, 1}, {0xF34A, 0}, {0xF34B, 1}, {0xF34C, 2}, {0xF34D, 1}, {0xF34E, 1}, {0xF350, 1},
        {0xF351, 1}, {0xF352, 1}, {0xF353, 2}, {0xF354, 2}, {0xF355, 1}, {0xF356, 1}, {0xF357, 1}, {0xF359, 2},
        {0xF35A, 1}, {0xF35B, 0}, {0xF36C, 0xA0}, {0xF36D, 0xA0}, {0xF36E, 0x80}, {0xF377, 30}, {0xF3C5, 3},
    };
    for (unsigned i = 0; i < sizeof it / sizeof it[0]; i++) w8(it[i].a, it[i].v);
}

static int z3_wait_play(int max)
{
    for (int i = 0; i < max; i++) {
        frame(0);
        if (cur_game() != 1) return 1;
        if (z3_in_play() && i > 20) return 0;
    }
    return -1;
}

static int z3_enter(int entrance)
{
    w16(0x10E, entrance);
    /* as the overworld does at a door: the spotlight closes, then the underworld load (module 06) of $010E */
    w8(0x10C, 0x06); w8(0x10, 0x0F); w8(0x11, 0); w8(0xB0, 0);
    return z3_wait_play(900);
}

static int z3_exit(int room)
{
    /* as the combo's ending hook sends Link out of a room: the spotlight closes, then the overworld load of $A0's exit */
    w16(0xA0, room);
    w8(0x10C, 0x08); w8(0x10, 0x0F); w8(0x11, 0); w8(0xB0, 0);
    return z3_wait_play(1200);
}

/* the overworld position a cave's exit goes back to ($7EC140, kept at the cave's entrance), taken from the combo's
 * portal table (vendor/SMZ3Randomizer/.../src/sm/teleport.asm): 0 the fortune teller by Lake Hylia (area $35), 1 the
 * Misery Mire fairy (area $70) */
static const uint8_t OW_CACHE[2][0x32] = {
    {0x35, 0x00, 0x16, 0x00, 0x6a, 0x0c, 0x00, 0x0a, 0xc8, 0x0c, 0x58, 0x0a, 0x35, 0x00, 0x80, 0x03,
     0xd7, 0x0c, 0x7d, 0x0a, 0x00, 0x0c, 0x1e, 0x0f, 0x00, 0x0a, 0x00, 0x0d, 0x20, 0x0b, 0x00, 0x10,
     0x00, 0x09, 0x00, 0x0e, 0x00, 0x20, 0x27, 0x04, 0x00, 0x00, 0x06, 0x00, 0xfa, 0xff, 0x00, 0x00, 0x00, 0x00},
    {0x70, 0x00, 0x16, 0x01, 0x64, 0x0c, 0x36, 0x01, 0xc7, 0x0c, 0xb8, 0x01, 0x70, 0x00, 0x26, 0x03,
     0xd3, 0x0c, 0xc1, 0x01, 0x00, 0x0c, 0x1e, 0x0f, 0x00, 0x00, 0x00, 0x03, 0x20, 0x0b, 0x00, 0x10,
     0x00, 0xff, 0x00, 0x04, 0x00, 0x21, 0x42, 0x16, 0x00, 0x00, 0x0a, 0x00, 0xf6, 0xff, 0xfa, 0xff, 0x06, 0x00},
};

/* the areas with a bombable entrance: kSecondaryOverlayPerOw, $02:EB29 of the JP ROM (alttpr LoROM, or bank $42 in SMZ3) */
static int z3_bomb_pos(int area)
{
    long o = is_smz3 ? 0x400000 + 0x02 * 0x10000 + 0x8000 + 0x6B29 + area * 2 : 0x10000 + 0x6B29 + area * 2;
    return area < 0x80 && (size_t)o + 2 <= ROMLEN ? ROM[o] | ROM[o + 1] << 8 : 0;
}
static void z3_bomb_all(int on)
{
    for (int area = 0; area < 0x80; area++)
        if (z3_bomb_pos(area)) { if (on) W[0xF280 + area] |= 2; else W[0xF280 + area] &= ~2; }
}
/* the map16 tiles at the area's bombable entrance ($7E2000 + its position): $0DAE $0DAF once bombed (the JP ROM's door) */
static void z3_bomb_info(void)
{
    int area = r8(0x8A), pos = z3_bomb_pos(area);
    if (pos) snprintf(g_info, sizeof g_info, "area %02X bomb door map16 %04X %04X", area, r16(0x2000 + pos), r16(0x2000 + pos + 2));
}

/* ---- boot ---- */
static int boot(void)
{
    int zelda = is_z3;
    for (int i = 0; i < 40000; i++) {
        if (zelda ? z3_in_play() : (cur_game() == 2 ? sm_in_play() : z3_in_play())) return 0;
        frame((i / 8) % 4 == 0 ? PAD_START : (i / 8) % 4 == 2 ? PAD_A : 0);
    }
    return -1;
}

static void hub_from_here(void)
{
    if (cur_game() == 2) {
        frames(30, 0);
        if (getenv("QA_TRACE")) fprintf(stderr, "hub: room %04X state %04X pose %04X movement %02X\n", r16(0x79B), r16(0x998), r16(0xA1C), r8(0xA1F));
        if (r16(0x79F) == 6) {
            /* the original game starts in Ceres: load the game again at the ship (area 0, load station 0), as a file */
            w16(0x93F, 0); w16(0x79F, 0); w16(0x78B, 0); w16(0xD914, 5); w16(0xD916, 0); w16(0xD918, 0); w16(0x998, 6);
            for (int i = 0; i < 2000 && !(sm_in_play() && i > 30); i++) {
                frame(0);
                if (getenv("QA_TRACE") && i % 10 == 0) fprintf(stderr, "reload i=%d state %04X room %04X\n", i, r16(0x998), r16(0x79B));
            }
            if (getenv("QA_TRACE")) fprintf(stderr, "hub again: room %04X area %d state %04X\n", r16(0x79B), r16(0x79F), r16(0x998));
        }
        /* out of the pose Samus starts in (facing forward), which takes no door and no input for a while */
        for (int i = 0; i < 600 && (r16(0xA1C) == 0 || i < 20); i++) frame(i % 40 < 20 ? PAD_LEFT : PAD_RIGHT);
        frames(40, 0);
        sm_equip();
        frames(10, 0);
        if (have_sm) free(hub_sm.buf);
        hub_sm = st_save(); have_sm = 1;
    } else {
        /* past the texts of the start (Zelda's call in Link's house): in play for 120 frames in a row */
        for (int i = 0, calm = 0; i < 6000 && calm < 120; i++) { frame(i % 16 < 2 ? PAD_A : 0); calm = z3_in_play() ? calm + 1 : 0; }
        z3_equip();
        frames(10, 0);
        if (have_z3) free(hub_z3.buf);
        hub_z3 = st_save(); have_z3 = 1;
    }
}

/* ---- the ALttP entrance list ---- */
static void map_z3(void)
{
    for (int e = 0; e < 0x85; e++) {
        st_load(hub_z3);
        int r = z3_enter(e);
        int room = r16(0xA0), dark = r8(0x458), mod = r8(0x10);
        int r2 = r == 0 ? z3_exit(room) : -9;
        printf("entrance %02X room %03X lightsout %d module %02X -> exit %d area %02X module %02X\n", e, room, dark, mod, r2,
               r8(0x8A), r8(0x10));
        fflush(stdout);
    }
}

/* ---- the endings ---- */
static int finished(void)
{
    size_t wl = 0x20000;
    return smz3_run_finished(W, wl, S, SLEN);
}
static void end_report(const char *what, int ok, const char *detail)
{
    fprintf(TSV, "%s\t%s\t%s\t0\t1\t0\t\n", what, ok ? "ok" : "FAIL", detail);
    fflush(TSV);
    printf("%-28s %s %s\n", what, ok ? "ok" : "FAIL", detail);
    fflush(stdout);
}

/* SMZ3: the combo's portals (src/sm/teleport.asm, src/z3/teleport.asm): Super Metroid's door $8976 (Crateria map station)
 * goes to the fortune teller; ALttP's exit of cave $122 kept at area $35 goes to the Parlor */
static int wait_game(int g, int max)
{
    for (int i = 0, calm = 0; i < max; i++) {
        frame(0);
        calm = cur_game() == g && (g == 1 ? z3_in_play() : sm_in_play()) ? calm + 1 : 0;
        if (calm > 60) return 0;
    }
    return -1;
}
static void run_cross(int to_zelda, const char *name)
{
    char why[200] = "";
    int r;
    if (to_zelda) {
        st_load(hub_sm);
        sm_door(0x8976);
        r = wait_game(1, 3000);
    } else {
        /* out to the fortune teller's door (area $35, through a cave exit given that kept position), then into the cave
         * ($122): the overworld keeps the area at the door ($7EC140) and the combo's $02:D70F hook, seeing cave $122
         * entered from area $35, sends Link to Super Metroid's Parlor */
        st_load(hub_z3);
        r = z3_enter(0x02);
        memcpy(W + 0xC140, OW_CACHE[0], 0x32);
        w8(0xF3CA, 0);
        if (!r) r = z3_exit(0x123);
        if (r16(0x8A) == 0x35) z3_enter(0x65);
        r = wait_game(2, 3000);
    }
    if (r) snprintf(why, sizeof why, "not in %s after the portal (game byte %02X, sm state %04X, z3 module %02X)",
                    to_zelda ? "ALttP" : "Super Metroid", SLEN > 0x33FE ? S[0x33FE] : 0, r16(0x998), r8(0x10));
    else hub_from_here();
    shoot(name, r ? why : NULL, to_zelda ? r16(0xA0) : r16(0x79B));
}
static void sm_enemies(const char *tag)
{
    fprintf(stderr, "%s: samus x %04X y %04X pose %04X hp %d | ", tag, r16(0xAF6), r16(0xAFA), r16(0xA1C), r16(0x9C2));
    for (int i = 0; i < 6; i++) {
        int b = 0xF78 + i * 0x40;
        if (r16(b)) fprintf(stderr, "[%d id %04X x %04X y %04X hp %d ai %04X] ", i, r16(b), r16(b + 2), r16(b + 6), r16(b + 0x14), r16(b + 0x30));
    }
    fprintf(stderr, " ev %02X %02X\n", r8(0xD820), r8(0xD821));
}
static void end_sm(const char *name)
{
    char why[200];
    if (sm_goto(0xDD58, why, sizeof why)) { end_report(name, 0, why); return; }
    /* the first phase as done: the glass broken (event 2) and the brain's health at 0, Samus left of x $EC, which is what
     * $A9:87E1 checks to start the second phase */
    w8(0xD820, r8(0xD820) | 4);
    if (is_mr) {
        /* Map Rando's objectives (vendor/maprando/patches/src/mb_barrier_clear.asm): count at $82:FFFC, then 20 addresses
         * in bank $7E at $8F:EBC0 and their bit masks after them; all of them done */
        const uint8_t *nb = sm_rom(0x82, 0xFFFC), *ad = sm_rom(0x8F, 0xEBC0);
        int n = nb ? (nb[0] | nb[1] << 8) & 0x7FFF : 0;
        for (int i = 0; i < n && i < 20 && ad; i++) {
            int a = ad[i * 2] | ad[i * 2 + 1] << 8, m = ad[40 + i * 2] | ad[40 + i * 2 + 1] << 8;
            w16(a, r16(a) | m);
        }
    }
    w16(0xAF6, 0xC0);
    w16(0xFCC, 0);
    int last = -1, phase2 = 0;
    for (int k = 0; k < 60 * 60 * 8; k++) {
        /* energy kept up until the second phase is down: the rainbow beam must drain Samus for the baby to come */
        if (r16(0xFCC) > 0 && k > 300) phase2 = 1;
        if (phase2 == 1 && r16(0xFCC) == 0) phase2 = 2;
        if (phase2 < 2 && r16(0x9C2) < 300) w16(0x9C2, 1499);
        w16(0x9C6, 230); w16(0x9CA, 50);
        w16(0x9D2, r16(0xA76) ? 0 : 1);   /* missiles, then the hyper beam ($0A76) once the baby gave it */
        /* low health from the second phase on (18000, then 36000 in the last): the hits that end each phase are the game's */
        if (k > 120) for (int e = 0; e < 2; e++) if (r16(0xF8C + e * 0x40) > 50) w16(0xF8C + e * 0x40, 50);
        int fire = (k % 8) < 2 ? (PAD_X | PAD_Y) : 0;
        frame(k < 10 ? PAD_LEFT : PAD_R | fire);   /* facing her, aimed up-left */
        int sig = (r16(0xFCC) > 0) ^ r16(0x998) << 2 ^ (r16(0xA76) != 0) << 1;
        if (getenv("QA_TRACE") && (sig != last || k % 1800 == 0)) { fprintf(stderr, "k=%d st %04X ", k, r16(0x998)); sm_enemies("mb"); }
        last = sig;
        if (getenv("QA_SNAP") && k % atoi(getenv("QA_SNAP")) == 0) { char n[64]; snprintf(n, sizeof n, "dbg_%06d", k); png_snap(n); }
        if (r8(0xD821) & 0x40) break;
    }
    int dead = (r8(0xD821) & 0x40) || (is_smz3 && S[0x3402]);
    if (!dead) { end_report(name, 0, "boss=0 Mother Brain not dead after 8 minutes"); return; }
    frames(300, 0);
    png_snap(name);
    int fin_boss = finished();
    char d[300];
    if (!(r8(0xD821) & 0x40)) {
        /* SMZ3 with ALttP not beaten: no escape ($F7:FD00 sm_check_ending_mb), the run goes on */
        frames(600, 0);
        snprintf(d, sizeof d, "boss=1 escape=0 done_flag=%d fin_boss=%d fin_end=%d credits=%d", S[0x3402], fin_boss, finished(),
                 S[0x33FE] == 0x11);
        hub_from_here();
        end_report(name, 1, d);
        return;
    }
    /* the escape: a door into the Landing Site, then onto the ship */
    int doors[32], n = sm_doors_into(0x91F8, doors, 32), ok = 0;
    State esc = st_save();
    for (int i = 0; i < n && !ok; i++) { st_load(esc); if (sm_door(doors[i]) == 0 && r16(0x79B) == 0x91F8) ok = 1; }
    free(esc.buf);
    if (!ok) { end_report(name, 0, "boss=1 escape=0 no door into the Landing Site"); return; }
    frames(60, 0);
    /* Samus over the ship's hatch (the ship is enemy 0, $0F7A/$0F7E); she lands on it and Down is pressed ($A2:A9BD) */
    w16(0xAF6, r16(0xF7A)); w16(0xAFA, r16(0xF7E) - 0x40);
    w16(0x915, r16(0xF7E) - 0x90);   /* the camera over the ship: the game runs an enemy's AI only while it is on screen */
    int fin_ship = 0, credits = 0, k;
    for (k = 0; k < 60 * 60 * 3 && !credits; k++) {
        frame(k > 60 && k < 600 && k % 20 < 10 ? PAD_DOWN : 0);
        if (!fin_ship && finished()) { fin_ship = 1; png_snap("endsm_ship"); }
        credits = is_smz3 ? S[0x33FE] == 0x11 : r16(0x998) == 0x26 || r16(0x998) == 0x27;
    }
    if (credits) { frames(120, 0); png_snap("endsm_credits"); }
    snprintf(d, sizeof d, "boss=1 escape=1 done_flag=%d fin_boss=%d fin_end=%d credits=%d (ship AI %04X, state %04X, game byte %02X)",
             is_smz3 ? S[0x3402] : 1, fin_boss, fin_ship, credits, r16(0xFB2), r16(0x998), SLEN > 0x33FE ? S[0x33FE] : 0);
    end_report(name, fin_ship && credits && !fin_boss, d);
}
static void z3_sprites(const char *tag)
{
    fprintf(stderr, "%s: mod %02X/%02X room %03X link %04X,%04X hp %02X | ", tag, r8(0x10), r8(0x11), r16(0xA0), r16(0x22), r16(0x20), r8(0xF36D));
    for (int i = 0; i < 16; i++)
        if (r8(0xDD0 + i)) fprintf(stderr, "[%d t %02X st %02X hp %02X x %04X y %04X a %02X b %02X] ", i, r8(0xE20 + i), r8(0xDD0 + i), r8(0xE50 + i),
                                   r8(0xD10 + i) | r8(0xD30 + i) << 8, r8(0xD00 + i) | r8(0xD20 + i) << 8, r8(0xD80 + i), r8(0xEF0 + i));
    fprintf(stderr, "\n");
}
static int gan_alive(void)
{
    for (int i = 0; i < 16; i++) if (r8(0xDD0 + i) >= 9 && (r8(0xE20 + i) == 0xD6 || r8(0xE20 + i) == 0xD7)) return 1;
    return 0;
}
static void end_z3(const char *name)
{
    st_load(hub_z3);
    w8(0xF37A, 0x7F); w8(0xF374, 0x07); w8(0xF340, 4); w8(0xF377, 50); w8(0xF359, 4);
    if (z3_enter(0x7B)) { end_report(name, 0, "never in Ganon's room"); return; }
    int last = -1, seen = 0;
    for (int k = 0; k < 60 * 60 * 8; k++) {
        int g = -1;
        for (int i = 0; i < 16; i++) if (r8(0xDD0 + i) && (r8(0xE20 + i) == 0xD6 || r8(0xE20 + i) == 0xD7)) { g = i; break; }
        int pad = 0;
        if (r8(0x10) == 0x0E) pad = k % 8 < 2 ? PAD_A : 0;
        else if (g >= 0 && z3_in_play()) {
            if (r8(0xE50 + g) > 8) w8(0xE50 + g, 8);   /* low health; the sword's hit is the game's */
            if (r8(0xF36D) < 0x40) w8(0xF36D, 0xA0);
            if (k % 120 == 0) { int gx = r8(0xD10 + g) | r8(0xD30 + g) << 8, gy = r8(0xD00 + g) | r8(0xD20 + g) << 8; w16(0x22, gx); w16(0x20, gy + 0x20); }
            pad = PAD_UP | (k % 16 < 2 ? PAD_B : 0);
            seen = 1;
        } else if (seen && z3_in_play()) pad = PAD_UP;   /* up the stairs that open once Ganon is gone */
        frame(pad);
        int sig = g < 0 ? -1 : r8(0xE50 + g) ^ r8(0xD80 + g) << 8 ^ r8(0x10) << 16;
        if (getenv("QA_TRACE") && (sig != last || k % 1800 == 0)) { fprintf(stderr, "k=%d ", k); z3_sprites("ganon"); }
        last = sig;
        if (getenv("QA_SNAP") && k % atoi(getenv("QA_SNAP")) == 0) { char n[64]; snprintf(n, sizeof n, "dbg_%06d", k); png_snap(n); }
        if (r8(0x10) == 0x19 || r8(0x10) == 0x1A) break;
        if (is_smz3 && S[0x3506] && r8(0x10) == 0x09) break;   /* sent back out: Super Metroid not beaten yet */
    }
    char d[300];
    int boss = seen && !gan_alive();
    if (!boss) { end_report(name, 0, "boss=0 Ganon not dead after 8 minutes"); return; }
    png_snap(name);
    int fin_tri = finished(), tri = r8(0x10) == 0x19 || r8(0x10) == 0x1A, credits = 0;
    if (tri) {
        for (int k = 0; k < 60 * 60 * 15 && !credits; k++) {
            if (getenv("QA_TRACE") && k % 1800 == 0) fprintf(stderr, "tri k=%d mod %02X/%02X game %02X\n", k, r8(0x10), r8(0x11), S[0x33FE]);
            frame(k % 30 < 2 ? PAD_A : 0);
            fin_tri |= finished();
            credits = is_smz3 ? S[0x33FE] == 0x11 : r8(0x10) == 0x1A;
        }
        if (credits) { frames(120, 0); png_snap("endz3_credits"); }
        snprintf(d, sizeof d, "boss=1 triforce=1 done_flag=%d fin_end=%d credits=%d (module %02X, game byte %02X)",
                 is_smz3 ? S[0x3506] : 1, fin_tri, credits, r8(0x10), SLEN > 0x33FE ? S[0x33FE] : 0);
        end_report(name, fin_tri && credits, d);
    } else {
        frames(300, 0);
        snprintf(d, sizeof d, "boss=1 triforce=0 done_flag=%d fin_end=%d credits=%d (back in the overworld, area %02X)",
                 S[0x3506], finished(), S[0x33FE] == 0x11, r8(0x8A));
        hub_from_here();
        end_report(name, 1, d);
    }
}

int main(int argc, char **argv)
{
    if (argc < 4) { fputs("usage: qa_tour ROM KIND OUTDIR STEP...\n", stderr); return 2; }
    KIND = argv[2]; OUT = argv[3];
    is_smz3 = !strcmp(KIND, "smz3");
    is_mr = !strcmp(KIND, "mr");
    is_sm = is_mr || !strcmp(KIND, "sm") || !strcmp(KIND, "basesm");
    is_z3 = !strcmp(KIND, "z3") || !strcmp(KIND, "basez3") || !strncmp(KIND, "z3coop", 6);
    FILE *f = fopen(argv[1], "rb");
    if (!f) { printf("FAIL cannot open %s\n", argv[1]); return 1; }
    fseek(f, 0, SEEK_END); ROMLEN = ftell(f); rewind(f);
    ROM = malloc(ROMLEN);
    if (fread(ROM, 1, ROMLEN, f) != ROMLEN) return 1;
    fclose(f);
    if (!strncmp(KIND, "z3coop", 6) && z3_rom_coop_hooks(ROM)) { printf("FAIL z3_rom_coop_hooks refused the ROM\n"); return 1; }
    if (!strcmp(KIND, "z3coopold")) {
        /* the co-op hooks as before 81096cd (issue #4): LiveOverworld's US door tiles $0DB4/$0DB5, to show the tour sees it */
        int n = 0;
        for (size_t i = 0x1C0000; i + 3 < ROMLEN; i++)
            if ((ROM[i] == 0xC9 || ROM[i] == 0xA9) && ROM[i + 2] == 0x0D && (ROM[i + 1] == 0xAE || ROM[i + 1] == 0xAF)
                && (ROM[i + 3] == 0xF0 || ROM[i + 3] == 0x20)) { ROM[i + 1] += 6; n++; }
        if (n != 3) { printf("FAIL z3coopold: %d sites\n", n); return 1; }
    }
    smz3_set_mode(is_smz3 ? 0 : is_z3 ? 1 : 2 | (is_mr ? SMZ3_MAPRANDO : 0));
    char path[1024];
    snprintf(path, sizeof path, "%s/tour.tsv", OUT);
    TSV = fopen(path, "a");
    if (!TSV) { printf("FAIL cannot write %s\n", path); return 1; }

    retro_set_environment(env_cb);
    retro_init();
    retro_set_video_refresh(video_cb);
    retro_set_audio_sample(audio_cb);
    retro_set_audio_sample_batch(audio_batch_cb);
    retro_set_input_poll(poll_cb);
    retro_set_input_state(input_cb);
    struct retro_game_info gi = {"qa.sfc", ROM, ROMLEN, NULL};
    if (!retro_load_game(&gi)) { printf("FAIL emulator refused the ROM\n"); return 1; }
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    W = retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
    S = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    SLEN = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);

    if (boot()) { end_report("boot", 0, "never in play"); return 1; }
    hub_from_here();
    for (int i = 4; i < argc; i++) {
        char a[256], *name = NULL, *arg = NULL, *opt = NULL, why[256] = "";
        snprintf(a, sizeof a, "%s", argv[i]);
        char *k = strtok(a, ":"); name = strtok(NULL, ":"); arg = strtok(NULL, ":"); opt = strtok(NULL, ":");
        if (!strcmp(k, "sm")) {
            if (!have_sm) { end_report(name, 0, "no Super Metroid hub"); continue; }
            int room = (int)strtol(arg, NULL, 16);
            int r = sm_goto(room, why, sizeof why);
            shoot(name, r ? why : NULL, r16(0x79B));
        } else if (!strcmp(k, "ze") || !strcmp(k, "zx")) {
            if (!have_z3) { end_report(name, 0, "no ALttP hub"); continue; }
            int v = (int)strtol(arg, NULL, 16), r;
            st_load(hub_z3);
            if (k[1] == 'e') { if (opt && *opt == 'L') w8(0xF34A, 1); r = z3_enter(v); }   /* L: with the lamp */
            else {
                /* in through the Sanctuary, so the exit runs from the underworld as in the game; a cave (room $100 and
                 * up) goes back to the kept overworld position, given by c0/c1 after the room */
                r = z3_enter(0x02);
                if (opt && opt[0] == 'c') {
                    int c = opt[1] - '0';
                    memcpy(W + 0xC140, OW_CACHE[c], 0x32);
                    w8(0xF3CA, OW_CACHE[c][0] & 0x40);
                    opt += 2;
                }
                if (opt && *opt == 'b') z3_bomb_all(1); else z3_bomb_all(0);
                if (!r) r = z3_exit(v);
                if (!r && opt && *opt == 'l') { frames(30, 0); z3_bomb_all(1); frames(90, 0); }
                if (!r) z3_bomb_info();
            }
            if (r) snprintf(why, sizeof why, "%s (module %02X sub %02X room %03X)", r > 0 ? "left the game" : "never in play",
                            r8(0x10), r8(0x11), r16(0xA0));
            shoot(name, r ? why : NULL, k[1] == 'e' ? r16(0xA0) : r8(0x8A));
        } else if (!strcmp(k, "tozelda") || !strcmp(k, "tometroid")) {
            run_cross(k[2] == 'z', name ? name : k);
        } else if (!strcmp(k, "endsm")) {
            end_sm(name ? name : "endsm");
        } else if (!strcmp(k, "endz3")) {
            end_z3(name ? name : "endz3");
        } else if (!strcmp(k, "mapz3")) {
            map_z3();
        } else if (!strcmp(k, "hub")) {
            st_load(cur_game() == 1 ? hub_z3 : hub_sm);
            shoot(name, NULL, 0);
        } else if (!strcmp(k, "save")) {
            /* keep the current state as the hubs (after a cross) */
            hub_from_here();
        }
    }
    return 0;
}
