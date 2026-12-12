/* A Link to the Past: ALttP Redux's colours (Link's hair as in the official artwork, the King of Hyrule in red, Agahnim in red
 * and blue, and the Lost Woods thief to go with it). */
#ifndef REDUX_Z3_REDUX_COLORS_H
#define REDUX_Z3_REDUX_COLORS_H

#include <stddef.h>
#include <stdint.h>

/* layout 0 = SMZ3, 1 = ALttP alone, 2 = SM alone (untouched); base = original ALttP JP 1.0. Each colour is written only where
 * the game still has the original one, so a custom Link sprite keeps its own palettes. Returns 0, or -1 for a short ROM. */
int redux_z3_colors(uint8_t *rom, size_t len, int layout, const uint8_t *base);

#endif
