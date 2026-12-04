/* A Link to the Past: the Tempered and Golden Swords' spin attack hurts Mothula (the damage table made it immune). */
#ifndef REDUX_Z3_MOTHULA_SWORD_H
#define REDUX_Z3_MOTHULA_SWORD_H

#include <stddef.h>
#include <stdint.h>

/* layout 0 = SMZ3 (6 MB), 1 = ALttP alone (2 MB LoROM), 2 = SM alone (untouched); base = original ALttP JP 1.0 (1 MB).
 * Returns 0, or -1 when a byte it would write differs from what the game has there. */
int redux_z3_mothula_sword(uint8_t *rom, size_t len, int layout, const uint8_t *base);

#endif
