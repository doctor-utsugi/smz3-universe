/* Idea from Adam (n00btube)'s ScrewAttackFrozenEnemies patch (MIT), as shipped in Super Metroid Redux. */
#include <string.h>
#include "sm_screw_frozen.h"

static long lorom(int bank, int addr) { return (long)(bank & 0x7F) * 0x8000 + (addr & 0x7FFF); }

/* SM LoROM file offset to the SM half of the combined SMZ3 ROM (same as smz3_rom.c sm_offset). */
static long smz3_sm(long o)
{
    int hi = o < 0x200000;
    long b = hi ? o : o - 0x200000;
    return b + (b / 0x8000 + (hi ? 1 : 0)) * 0x8000;
}

/* $A0:AA24 hit a platform/frozen enemy: with a damaging contact (screw, speed, spark) that is not
 * a landing on top, unfreeze a non-platform enemy and take the "missed" path so normal contact applies. */
static const uint8_t hook[] = { 0x4C, 0xD0, 0xFF };              /* JMP $FFD0 over LDA $0B02 */
static const uint8_t code[] = {
    0xAD, 0x6E, 0x0A,       /* LDA $0A6E  contact damage type */
    0xF0, 0x1E,             /* BEQ keep */
    0xC9, 0x04, 0x00,       /* CMP #$0004 */
    0xB0, 0x19,             /* BCS keep */
    0xAD, 0x02, 0x0B,       /* LDA $0B02  collision direction */
    0xC9, 0x03, 0x00,       /* CMP #$0003 downwards: still land */
    0xF0, 0x14,             /* BEQ resume */
    0xAE, 0xA6, 0x18,       /* LDX $18A6  enemy index */
    0xBD, 0x86, 0x0F,       /* LDA $0F86,X */
    0x89, 0x00, 0x80,       /* BIT #$8000 real platform enemy */
    0xD0, 0x06,             /* BNE keep */
    0x9E, 0x9E, 0x0F,       /* STZ $0F9E,X  unfreeze */
    0x4C, 0xBF, 0xAA,       /* JMP $AABF  next enemy */
    0xAD, 0x02, 0x0B,       /* keep: LDA $0B02 */
    0x4C, 0x27, 0xAA,       /* resume: JMP $AA27 */
};

/* The original game's bytes at the hook ($A0:AA24) and at the code it returns to ($A0:AABF); the free space is all $FF.
 * Kept here rather than read from the base ROM, which the 3DS frees before the patches run. */
static const uint8_t orig_hook[] = { 0xAD, 0x02, 0x0B, 0x29, 0x03, 0x00 };
static const uint8_t orig_miss[] = { 0xEE, 0xAA, 0x17 };

int redux_sm_screw_frozen(uint8_t *rom, size_t len, int layout)
{
    if (layout == 1) return 0;
    if (layout != 0 && layout != 2) return -1;
    if (len < (layout == 0 ? 0x600000u : 0x300000u)) return -1;
    long h = lorom(0xA0, 0xAA24), c = lorom(0xA0, 0xFFD0), miss = lorom(0xA0, 0xAABF);
    long hr = layout == 0 ? smz3_sm(h) : h, cr = layout == 0 ? smz3_sm(c) : c;
    long mr = layout == 0 ? smz3_sm(miss) : miss;
    /* The hook, the code we jump back to and the free space must all still be the original game's. */
    if (memcmp(rom + hr, orig_hook, sizeof orig_hook) || memcmp(rom + mr, orig_miss, sizeof orig_miss)) return -1;
    for (size_t i = 0; i < sizeof code; i++)
        if (rom[cr + i] != 0xFF) return -1;
    memcpy(rom + hr, hook, sizeof hook);
    memcpy(rom + cr, code, sizeof code);
    return 0;
}
