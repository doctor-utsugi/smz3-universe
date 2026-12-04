/* Super Metroid: a Power Bomb explosion reveals the hidden shot and Super Missile blocks it touches, as a bomb does. */
#ifndef REDUX_SM_PB_REVEAL_H
#define REDUX_SM_PB_REVEAL_H

#include <stddef.h>
#include <stdint.h>

/* layout 0 = SMZ3 (6 MB), 1 = ALttP alone (untouched), 2 = SM alone; base = original SM ROM (3 MB).
 * Returns 0, or -1 when a byte it would write differs from the original game. */
int redux_sm_pb_reveal(uint8_t *rom, size_t len, int layout, const uint8_t *base);

#endif
