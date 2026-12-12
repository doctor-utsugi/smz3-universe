/* The idea is ALttP Redux's (gameplay/max_consumables.asm); the bytes are the randomizer's, whose capacity is the
 * upgrades in $7EF370/$7EF371 plus a starting value. The start becomes 60 bombs and 99 arrows and the capacity
 * upgrades add nothing, so they only refill and the shop never sells past the cap. */
#include <string.h>
#include "z3_max_consumables.h"

/* The "LDA $7EF37x : CLC : ADC #n : STA $7EF37x" of each capacity upgrade; write sets its n to 0. Returns how many. */
static int upgrades(uint8_t *rom, size_t len, int write)
{
    int found = 0;
    for (size_t i = 0; i + 11 <= len; i++) {
        const uint8_t *p = rom + i;
        if (p[0] == 0xAF && (p[1] == 0x70 || p[1] == 0x71) && p[2] == 0xF3 && p[3] == 0x7E && p[4] == 0x18 && p[5] == 0x69 &&
            (p[6] == 0x05 || p[6] == 0x0A) && p[7] == 0x8F && p[8] == p[1] && p[9] == 0xF3 && p[10] == 0x7E) {
            if (write) rom[i + 6] = 0;
            found++;
        }
    }
    return found;
}

int redux_z3_max_consumables(uint8_t *rom, size_t len, int layout)
{
    if (layout == 0) {
        if (len < 0x600000u || rom[0x400034] != 10 || rom[0x400035] != 30) return -1;
        if (upgrades(rom, len, 0) != 4) return -1;
        upgrades(rom, len, 1);
        rom[0x400034] = 60; rom[0x400035] = 99;   /* StartingMaxBombs, StartingMaxArrows */
        return 0;
    }
    if (layout == 1) {
        if (len < 0x200000u) return -1;
        if (upgrades(rom, len, 0) != 4) return -1;
        upgrades(rom, len, 1);
        uint8_t *bombs = rom + 0x183370, *arrows = rom + 0x183371;   /* the starting equipment's capacities */
        if (*bombs < 60) *bombs = 60;
        if (*arrows < 99) *arrows = 99;
        return 0;
    }
    return -1;
}
