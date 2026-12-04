/* Idea from Super Metroid Redux's PBRevealTiles bugfix (Power Bombs reveal hidden tiles). */
#include <string.h>
#include "sm_pb_reveal.h"

static long lorom(int bank, int addr) { return (long)(bank & 0x7F) * 0x8000 + (addr & 0x7FFF); }

/* SM LoROM file offset to the SM half of the combined SMZ3 ROM (same as smz3_rom.c sm_offset). */
static long smz3_sm(long o)
{
    int hi = o < 0x200000;
    long b = hi ? o : o - 0x200000;
    return b + (b / 0x8000 + (hi ? 1 : 0)) * 0x8000;
}

/* The Super Missile block ($84:CF67) and shot block ($84:CFA0) PLM setups only keep their reveal for a
 * bomb (projectile type $0500); both "CMP #$0500" become a call that counts a Power Bomb ($0300) as one. */
static const int hooks[] = { 0xCF70, 0xCFA9 };
static const uint8_t cmp_bomb[] = { 0xC9, 0x00, 0x05 };
#define CODE 0xFFB0
static const uint8_t code[] = {
    0xC9, 0x00, 0x03,       /* CMP #$0300  Power Bomb */
    0xD0, 0x03,             /* BNE + */
    0xA9, 0x00, 0x05,       /* LDA #$0500 */
    0xC9, 0x00, 0x05,       /* +: CMP #$0500 */
    0x60,                   /* RTS */
};

int redux_sm_pb_reveal(uint8_t *rom, size_t len, int layout, const uint8_t *base)
{
    if (layout == 1) return 0;
    if (layout != 0 && layout != 2) return -1;
    if (len < (layout == 0 ? 0x600000u : 0x300000u)) return -1;
    long c = lorom(0x84, CODE), cr = layout == 0 ? smz3_sm(c) : c;
    for (size_t i = 0; i < sizeof code; i++)
        if (base[c + i] != 0xFF || rom[cr + i] != 0xFF) return -1;
    long hr[2];
    for (int k = 0; k < 2; k++) {
        long h = lorom(0x84, hooks[k]);
        hr[k] = layout == 0 ? smz3_sm(h) : h;
        if (memcmp(base + h, cmp_bomb, 3) || memcmp(rom + hr[k], cmp_bomb, 3)) return -1;
    }
    for (int k = 0; k < 2; k++) {
        rom[hr[k]] = 0x20;  /* JSR $FFB0 */
        rom[hr[k] + 1] = CODE & 0xFF;
        rom[hr[k] + 2] = CODE >> 8;
    }
    memcpy(rom + cr, code, sizeof code);
    return 0;
}
