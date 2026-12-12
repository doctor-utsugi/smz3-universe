/* From ShadowOne333's ALttP Redux, code/gfx/palettes.asm and palettes/Subtitle.asm; the US addresses moved to the JP ROM's. */
#include <string.h>
#include "z3_redux_colors.h"

static long lorom(int bank, int addr) { return (long)(bank & 0x7F) * 0x8000 + (addr & 0x7FFF); }
static long z3_file(int layout, int bank, int addr)
{
    return layout == 0 ? 0x400000L + (long)(bank & 0x3F) * 0x10000 + 0x8000 + (addr & 0x7FFF) : lorom(bank, addr);
}

/* Link's green, blue and red mail and the bunny, 15 colours each: only the hair changes. */
static const uint16_t LINK[4][15] = {
    {0x7FFF, 0x237E, 0x11B7, 0x369E, 0x14A5, 0x065E, 0x1078, 0x06FE, 0x3647, 0x3B68, 0x0A4A, 0x12EF, 0x2A5C, 0x1571, 0x7A18},
    {0x7FFF, 0x237E, 0x11B7, 0x369E, 0x14A5, 0x065E, 0x1078, 0x06FE, 0x6980, 0x7691, 0x26B8, 0x437F, 0x2A5C, 0x1199, 0x7A18},
    {0x7FFF, 0x237E, 0x11B7, 0x369E, 0x14A5, 0x065E, 0x1078, 0x06FE, 0x1057, 0x457E, 0x6DF3, 0x7EB9, 0x2A5C, 0x2227, 0x7A18},
    {0x7FFF, 0x237E, 0x11DA, 0x369E, 0x14A5, 0x01FF, 0x1078, 0x3D97, 0x3647, 0x3B68, 0x0A4A, 0x12EF, 0x567E, 0x1872, 0x7A18},
};
static const uint16_t AGAHNIM[7] = {0x7FFF, 0x06FD, 0x7272, 0x5D8D, 0x14A5, 0x219D, 0x08D7};

/* Writes n bytes at bank:addr when the ROM still has the original game's bytes there. */
static void put(uint8_t *rom, int layout, const uint8_t *base, int bank, int addr, const uint8_t *b, int n)
{
    long at = z3_file(layout, bank, addr);
    if (!memcmp(rom + at, base + lorom(bank, addr), (size_t)n)) memcpy(rom + at, b, (size_t)n);
}

static void words(uint8_t *out, const uint16_t *w, int n)
{
    for (int i = 0; i < n; i++) { out[2 * i] = (uint8_t)w[i]; out[2 * i + 1] = (uint8_t)(w[i] >> 8); }
}

int redux_z3_colors(uint8_t *rom, size_t len, int layout, const uint8_t *base)
{
    if (layout == 2) return 0;
    if ((layout != 0 && layout != 1) || len < (layout == 0 ? 0x600000u : 0x200000u)) return -1;
    uint8_t b[30];
    /* all four Link palettes or none, so a sprite that replaced some of them is never mixed with these */
    long at = z3_file(layout, 0x1B, 0xD308);
    if (!memcmp(rom + at, base + lorom(0x1B, 0xD308), 4 * 30))
        for (int k = 0; k < 4; k++) { words(b, LINK[k], 15); memcpy(rom + at + 30 * k, b, 30); }
    words(b, AGAHNIM, 7);
    put(rom, layout, base, 0x1B, 0xD5A4, b, 14);
    b[0] = 0x09;   /* the Lost Woods thief, $0D in the original */
    put(rom, layout, base, 0x0D, 0xB41D, b, 1);
    b[0] = 0x37;   /* the King's sprite palette, $3B in the original ($0E:9E90 in the US ROM) */
    put(rom, layout, base, 0x0E, 0xC8C0, b, 1);
    return 0;
}
