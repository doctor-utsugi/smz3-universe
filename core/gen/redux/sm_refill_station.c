/* Idea from Super Metroid Redux: missile stations refill every kind of ammo. */
#include <string.h>
#include "sm_refill_station.h"

static long lorom(int bank, int addr) { return (long)(bank & 0x7F) * 0x8000 + (addr & 0x7FFF); }

/* SM LoROM file offset to the SM half of the combined SMZ3 ROM (same as smz3_rom.c sm_offset). */
static long smz3_sm(long o)
{
    int hi = o < 0x200000;
    long b = hi ? o : o - 0x200000;
    return b + (b / 0x8000 + (hi ? 1 : 0)) * 0x8000;
}

/* The station's "missiles full?" tests (each followed by BEQ) call FULL instead, so it also works with only
 * Super Missiles or Power Bombs missing; its refill ($84:8CE1) calls FILL. */
static const struct { int at; uint8_t was[6]; } tests[] = {
    { 0x8CD2, {0xAD, 0xC8, 0x09, 0xCD, 0xC6, 0x09} },
    { 0xAEBF, {0xAD, 0xC8, 0x09, 0xCD, 0xC6, 0x09} },
    { 0xB2E8, {0xAD, 0xC6, 0x09, 0xCD, 0xC8, 0x09} },
    { 0xB31B, {0xAD, 0xC6, 0x09, 0xCD, 0xC8, 0x09} },
};
static const uint8_t refill_was[6] = {0xAD, 0xC8, 0x09, 0x8D, 0xC6, 0x09};
#define FULL 0xFFC0
#define FILL 0xFFE0
static const uint8_t full[] = {
    0xAD, 0xC8, 0x09, 0xCD, 0xC6, 0x09, 0xD0, 0x0E,   /* missiles max = missiles, else out (Z clear) */
    0xAD, 0xCC, 0x09, 0xCD, 0xCA, 0x09, 0xD0, 0x06,   /* Super Missiles */
    0xAD, 0xD0, 0x09, 0xCD, 0xCE, 0x09,               /* Power Bombs */
    0x60,
};
static const uint8_t fill[] = {
    0xAD, 0xC8, 0x09, 0x8D, 0xC6, 0x09,
    0xAD, 0xCC, 0x09, 0x8D, 0xCA, 0x09,
    0xAD, 0xD0, 0x09, 0x8D, 0xCE, 0x09,
    0x60,
};

static long off(int addr, int layout) { long o = lorom(0x84, addr); return layout == 0 ? smz3_sm(o) : o; }

static void call(uint8_t *p, int to) { p[0] = 0x20; p[1] = to & 0xFF; p[2] = to >> 8; p[3] = p[4] = p[5] = 0xEA; }

int redux_sm_refill_station(uint8_t *rom, size_t len, int layout)
{
    if (layout == 1) return 0;
    if (layout != 0 && layout != 2) return -1;
    if (len < (layout == 0 ? 0x600000u : 0x300000u)) return -1;
    long fu = off(FULL, layout), fi = off(FILL, layout), re = off(0x8CE1, layout);
    for (size_t i = 0; i < sizeof full; i++) if (rom[fu + i] != 0xFF) return -1;
    for (size_t i = 0; i < sizeof fill; i++) if (rom[fi + i] != 0xFF) return -1;
    for (int k = 0; k < 4; k++) if (memcmp(rom + off(tests[k].at, layout), tests[k].was, 6)) return -1;
    if (memcmp(rom + re, refill_was, 6)) return -1;
    memcpy(rom + fu, full, sizeof full);
    memcpy(rom + fi, fill, sizeof fill);
    for (int k = 0; k < 4; k++) call(rom + off(tests[k].at, layout), FULL);
    call(rom + re, FILL);
    return 0;
}
