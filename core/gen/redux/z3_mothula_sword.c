/* Idea from Conn's mothula_l4 fix (ALttP Redux / Zeldix "original ALttP bug fixes"). */
#include <string.h>
#include "z3_mothula_sword.h"

static long lorom(int bank, int addr) { return (long)(bank & 0x7F) * 0x8000 + (addr & 0x7FFF); }
static long z3_file(int layout, int bank, int addr)
{
    return layout == 0 ? 0x400000L + (long)(bank & 0x3F) * 0x10000 + 0x8000 + (addr & 0x7FFF) : lorom(bank, addr);
}

/* Mothula's damage groups for weapon classes 4 and 5 (L3/L4 spin, L4 swing) are 0. alttpr and SMZ3 already treat the Golden
 * Sword as the Tempered one against her, so only the spin attack is still blocked. Group 1 gives her the normal sword damage. */
#define SPIKE_AT 0xE843   /* $06: LDA #$04 : JSL $06ECE6, spike floor damage to a recoiling sprite (class 4) */
#define TABLE_AT 0xEDB5   /* $06: LDA $7F6000,X, the unpacked group table (SMZ3) */
#define CODE 0xFFD0       /* free padding at the end of bank $1B, the same in the base ROM and every seed */
#define SPIKE_LEN 17
#define TABLE_LEN 17

static const uint8_t spike_orig[] = { 0xA9, 0x04, 0x22, 0xE6, 0xEC, 0x06 };
static const uint8_t table_orig[] = { 0xBF, 0x00, 0x60, 0x7F };

/* alttpr reads a packed copy of the group table from $B1:C800 (hook at $06:EDB5 -> $A0:AE10). */
static const uint8_t alttpr_hook[] = { 0x22, 0x10, 0xAE, 0xA0 };
static const uint8_t alttpr_read[] = { 0xBF, 0x00, 0xC8, 0xB1 };
#define ALTTPR_GROUP 0x442   /* Mothula ($88) classes 4 and 5: ($88 * 16 + 4) / 2 */

static void build(uint8_t *c, int hb)
{
    static const uint8_t t[SPIKE_LEN + TABLE_LEN] = {
        /* Spikes stay harmless to Mothula: class 6, also group 0 for her and 0 damage. */
        0xBD, 0x20, 0x0E,           /* LDA $0E20,X */
        0xC9, 0x88,                 /* CMP #$88 */
        0xD0, 0x04,                 /* BNE + */
        0xA9, 0x06,                 /* LDA #$06 */
        0x80, 0x02,                 /* BRA ++ */
        0xA9, 0x04,                 /* + LDA #$04 */
        0x5C, 0xE6, 0xEC, 0x06,     /* ++ JML $06ECE6 */
        /* X = sprite type * 16 + class, X 16-bit. */
        0xBF, 0x00, 0x60, 0x7F,     /* LDA $7F6000,X */
        0xE0, 0x84, 0x08,           /* CPX #$0884 */
        0xF0, 0x05,                 /* BEQ one */
        0xE0, 0x85, 0x08,           /* CPX #$0885 */
        0xD0, 0x02,                 /* BNE done */
        0xA9, 0x01,                 /* one: LDA #$01 */
        0x6B,                       /* done: RTL */
    };
    memcpy(c, t, sizeof t);
    c[16] |= hb;
}

/* Matches the original bytes; alttpr runs ALttP in the FastROM banks, so a long address's bank byte may carry $80. */
static int same(const uint8_t *p, const uint8_t *orig, int n, int bank_at)
{
    for (int i = 0; i < n; i++)
        if (p[i] != orig[i] && !(i == bank_at && p[i] == (orig[i] | 0x80))) return 0;
    return 1;
}

int redux_z3_mothula_sword(uint8_t *rom, size_t len, int layout, const uint8_t *base)
{
    if (layout == 2) return 0;
    if (layout != 0 && layout != 1) return -1;
    if (len < (layout == 0 ? 0x600000u : 0x200000u)) return -1;
    int hb = layout == 1 ? 0x80 : 0x00;
    int n = layout == 0 ? SPIKE_LEN + TABLE_LEN : SPIKE_LEN;
    uint8_t code[SPIKE_LEN + TABLE_LEN];
    uint8_t spike[6] = { 0x22, CODE & 0xFF, CODE >> 8, 0x1B | hb, 0xEA, 0xEA };
    uint8_t table[4] = { 0x22, (CODE + SPIKE_LEN) & 0xFF, (CODE + SPIKE_LEN) >> 8, 0x1B };
    build(code, hb);
    long cb = lorom(0x1B, CODE), sb = lorom(0x06, SPIKE_AT), tb = lorom(0x06, TABLE_AT);
    long cr = z3_file(layout, 0x1B, CODE), sr = z3_file(layout, 0x06, SPIKE_AT), tr = z3_file(layout, 0x06, TABLE_AT);
    long gr = lorom(0x31, 0xC800 + ALTTPR_GROUP);

    if (!memcmp(rom + cr, code, n) && !memcmp(rom + sr, spike, 6) &&
        (layout == 0 ? !memcmp(rom + tr, table, 4) : rom[gr] == 0x11))
        return 0;
    for (int i = 0; i < n; i++)
        if (base[cb + i] != 0xFF || rom[cr + i] != 0xFF) return -1;
    if (!same(base + sb, spike_orig, 6, -1) || !same(rom + sr, spike_orig, 6, 5)) return -1;
    if (layout == 0) {
        if (memcmp(base + tb, table_orig, 4) || memcmp(rom + tr, table_orig, 4)) return -1;
    } else {
        if (memcmp(rom + tr, alttpr_hook, 4) || memcmp(rom + lorom(0x20, 0xAE23), alttpr_read, 4) ||
            memcmp(rom + lorom(0x20, 0xAE2D), alttpr_read, 4) || rom[gr] != 0x00)
            return -1;
    }
    memcpy(rom + cr, code, n);
    memcpy(rom + sr, spike, 6);
    if (layout == 0) memcpy(rom + tr, table, 4);
    else rom[gr] = 0x11;
    return 0;
}
