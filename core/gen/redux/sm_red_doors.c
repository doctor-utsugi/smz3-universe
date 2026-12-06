/* Idea from Super Metroid Redux: red doors take one missile. */
#include "sm_red_doors.h"

static long lorom(int bank, int addr) { return (long)(bank & 0x7F) * 0x8000 + (addr & 0x7FFF); }

/* SM LoROM file offset to the SM half of the combined SMZ3 ROM (same as smz3_rom.c sm_offset). */
static long smz3_sm(long o)
{
    int hi = o < 0x200000;
    long b = hi ? o : o - 0x200000;
    return b + (b / 0x8000 + (hi ? 1 : 0)) * 0x8000;
}

/* The four red door caps' instruction lists: "increment door hit counter, open at 5" ($84:8A91, db 5) becomes 1. */
static const int sites[] = { 0xC32A, 0xC38C, 0xC3EE, 0xC450 };

int redux_sm_red_doors(uint8_t *rom, size_t len, int layout)
{
    if (layout == 1) return 0;
    if (layout != 0 && layout != 2) return -1;
    if (len < (layout == 0 ? 0x600000u : 0x300000u)) return -1;
    long at[4];
    for (int k = 0; k < 4; k++) {
        long o = lorom(0x84, sites[k]);
        at[k] = layout == 0 ? smz3_sm(o) : o;
        if (rom[at[k]] != 0x91 || rom[at[k] + 1] != 0x8A || rom[at[k] + 2] != 0x05) return -1;
    }
    for (int k = 0; k < 4; k++) rom[at[k] + 2] = 0x01;
    return 0;
}
