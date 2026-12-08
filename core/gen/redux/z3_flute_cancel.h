/* A Link to the Past: B on the flute's bird travel map cancels the trip; the bird drops Link back where he played. */
#ifndef REDUX_Z3_FLUTE_CANCEL_H
#define REDUX_Z3_FLUTE_CANCEL_H

#include <stddef.h>
#include <stdint.h>

/* layout 0 = SMZ3 (6 MB), 1 = ALttP alone (2 MB LoROM), 2 = SM alone (untouched); base = original ALttP JP 1.0 (1 MB).
 * Returns 0, or -1 when a byte it would write differs from the original game. */
int redux_z3_flute_cancel(uint8_t *rom, size_t len, int layout, const uint8_t *base);

/* A ROM made with the old code, whose cancel also skipped the bird's drop after Agahnim 2, gets the fixed one.
 * Returns 0 when it rewrote it (the caller fixes the checksum), -1 when there was nothing to fix. */
int redux_z3_flute_cancel_fix(uint8_t *rom, size_t len, int layout);

#endif
