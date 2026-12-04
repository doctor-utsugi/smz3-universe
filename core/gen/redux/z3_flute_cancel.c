/* Idea from Conn's flute_fix (ALttP Redux / Zeldix "cancel flute transport"). */
#include <string.h>
#include "z3_flute_cancel.h"

static long lorom(int bank, int addr) { return (long)(bank & 0x7F) * 0x8000 + (addr & 0x7FFF); }
static long z3_file(int layout, int bank, int addr)
{
    return layout == 0 ? 0x400000L + (long)(bank & 0x3F) * 0x10000 + 0x8000 + (addr & 0x7FFF) : lorom(bank, addr);
}

/* $0A:B7AF, the bird map's confirm test (LDA $F2 : ORA $F0 : AND #$C0), and $02:E99D, the start of the routine that moves
 * Link to the chosen spot (PHB : PHK : PLB : REP #$20); it is only called from $0A:B90D. */
static const uint8_t sel_orig[] = { 0xA5, 0xF2, 0x05, 0xF0, 0x29, 0xC0 };
static const uint8_t move_orig[] = { 0x8B, 0x4B, 0xAB, 0xC2, 0x20 };

/* Free padding at the end of bank $0F, the same in the base ROM and every alttpr/SMZ3 seed. */
#define CODE 0xFFD0
#define MOVE (CODE + 13)
#define LEN 31

/* $C8 is 0 whenever a choice is confirmed; B leaves $80 in it and the move routine is skipped (the screen reloads where
 * Link stands). alttpr runs ALttP in the FastROM banks ($80+), SMZ3 in the low ones. */
static void build(uint8_t *c, int hb)
{
    static const uint8_t t[LEN] = {
        0xA5, 0xF0, 0x29, 0x80, 0x85, 0xC8,     /* LDA $F0 : AND #$80 : STA $C8   B held */
        0xA5, 0xF2, 0x05, 0xF0, 0x29, 0xC0,     /* the replaced confirm test */
        0x6B,                                   /* RTL */
        0xA5, 0xC8, 0x30, 0x0B,                 /* LDA $C8 : BMI cancel */
        0x8B, 0xA9, 0x02, 0x48, 0xAB,           /* PHB : LDA #$02 : PHA : PLB */
        0xC2, 0x20,                             /* REP #$20 */
        0x5C, 0xA2, 0xE9, 0x02,                 /* JML $02E9A2 */
        0x64, 0xC8, 0x6B,                       /* cancel: STZ $C8 : RTL */
    };
    memcpy(c, t, LEN);
    c[19] |= hb;
    c[27] |= hb;
}

int redux_z3_flute_cancel(uint8_t *rom, size_t len, int layout, const uint8_t *base)
{
    if (layout == 2) return 0;
    if (layout != 0 && layout != 1) return -1;
    if (len < (layout == 0 ? 0x600000u : 0x200000u)) return -1;
    int hb = layout == 1 ? 0x80 : 0x00;
    uint8_t code[LEN], sel[6] = { 0x22, CODE & 0xFF, CODE >> 8, 0x0F | hb, 0xEA, 0xEA };
    uint8_t move[5] = { 0x5C, MOVE & 0xFF, MOVE >> 8, 0x0F | hb, 0xEA };
    build(code, hb);
    long cb = lorom(0x0F, CODE), sb = lorom(0x0A, 0xB7AF), mb = lorom(0x02, 0xE99D);
    long cr = z3_file(layout, 0x0F, CODE), sr = z3_file(layout, 0x0A, 0xB7AF), mr = z3_file(layout, 0x02, 0xE99D);
    if (!memcmp(rom + cr, code, LEN) && !memcmp(rom + sr, sel, 6) && !memcmp(rom + mr, move, 5)) return 0;
    for (int i = 0; i < LEN; i++)
        if (base[cb + i] != 0xFF || rom[cr + i] != 0xFF) return -1;
    if (memcmp(base + sb, sel_orig, 6) || memcmp(rom + sr, sel_orig, 6)) return -1;
    if (memcmp(base + mb, move_orig, 5) || memcmp(rom + mr, move_orig, 5)) return -1;
    memcpy(rom + cr, code, LEN);
    memcpy(rom + sr, sel, 6);
    memcpy(rom + mr, move, 5);
    return 0;
}
