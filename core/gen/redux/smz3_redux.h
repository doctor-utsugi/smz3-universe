/* The small changes taken from ShadowOne333's Redux hacks (each in its own file here), applied by bit. */
#ifndef SMZ3_REDUX_H
#define SMZ3_REDUX_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SMZ_REDUX_SCREW = 1, SMZ_REDUX_PBREVEAL = 2, SMZ_REDUX_FLUTE = 4, SMZ_REDUX_MOTHULA = 8, SMZ_REDUX_REDDOOR = 16, SMZ_REDUX_REFILL = 32, SMZ_REDUX_FASTDOOR = 64,
       SMZ_REDUX_COLORS = 128, SMZ_REDUX_XRAY = 256, SMZ_REDUX_CONSUMABLES = 512 };
/* COLORS only changes how A Link to the Past looks, so ranked runs allow it (ui_opt_cosmetic). */

/* layout 0 = SMZ3, 1 = A Link to the Past alone, 2 = Super Metroid alone; z3 is the original ALttP ROM (NULL when the layout
 * has no ALttP half). -1 when a chosen patch does not fit (its bytes were changed by the randomizer). */
int smz_redux_apply(uint8_t *rom, size_t len, int layout, int bits, const uint8_t *z3);

#ifdef __cplusplus
}
#endif

#endif
