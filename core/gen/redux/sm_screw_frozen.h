/* Super Metroid: Screw Attack, speed boosting and shinesparking break a frozen enemy instead of landing on it. */
#ifndef REDUX_SM_SCREW_FROZEN_H
#define REDUX_SM_SCREW_FROZEN_H

#include <stddef.h>
#include <stdint.h>

/* layout 0 = SMZ3 (6 MB), 1 = ALttP alone (untouched), 2 = SM alone; base = original SM ROM (3 MB).
 * Returns 0, or -1 when a byte it would write differs from the original game. */
int redux_sm_screw_frozen(uint8_t *rom, size_t len, int layout, const uint8_t *base);

#endif
