/* From ShadowOne333's Super Metroid Redux, code/misc.asm ("X-ray changes"). */
#include <string.h>
#include "sm_xray_wide.h"

static long lorom(int bank, int addr) { return (long)(bank & 0x7F) * 0x8000 + (addr & 0x7FFF); }

/* SM LoROM file offset to the SM half of the combined SMZ3 ROM (same as smz3_rom.c sm_offset). */
static long smz3_sm(long o)
{
    int hi = o < 0x200000;
    long b = hi ? o : o - 0x200000;
    return b + (b / 0x8000 + (hi ? 1 : 0)) * 0x8000;
}

/* Bank $88: the beam's width comes from $0084 instead of $0A84, its opening width is $1A instead of $0A, and it widens and
 * narrows by 2 a frame instead of 1. */
static const struct { int addr; uint8_t was[3], put[3]; } X[] = {
    {0x8788, {0xAD, 0x84, 0x0A}, {0xAD, 0x84, 0x00}},   /* LDA $0A84 -> LDA $0084 */
    {0x8799, {0xA9, 0x0A, 0x00}, {0xA9, 0x1A, 0x00}},   /* LDA #$000A -> LDA #$001A */
    {0x87F7, {0xE9, 0x01, 0x00}, {0xE9, 0x02, 0x00}},   /* SBC #$0001 -> SBC #$0002 */
    {0x8819, {0x69, 0x01, 0x00}, {0x69, 0x02, 0x00}},   /* ADC #$0001 -> ADC #$0002 */
    {0x884F, {0x69, 0x01, 0x00}, {0x69, 0x02, 0x00}},
    {0x887A, {0xE9, 0x01, 0x00}, {0xE9, 0x02, 0x00}},
};

int redux_sm_xray_wide(uint8_t *rom, size_t len, int layout)
{
    if (layout == 1) return 0;
    if ((layout != 0 && layout != 2) || len < (layout == 0 ? 0x600000u : 0x300000u)) return -1;
    int n = (int)(sizeof X / sizeof X[0]);
    for (int k = 0; k < n; k++) {
        long at = layout == 0 ? smz3_sm(lorom(0x88, X[k].addr)) : lorom(0x88, X[k].addr);
        if (memcmp(rom + at, X[k].was, 3) && memcmp(rom + at, X[k].put, 3)) return -1;
    }
    for (int k = 0; k < n; k++) memcpy(rom + (layout == 0 ? smz3_sm(lorom(0x88, X[k].addr)) : lorom(0x88, X[k].addr)), X[k].put, 3);
    return 0;
}
