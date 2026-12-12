/* Super Metroid: the X-ray scope's beam opens wider and faster (Super Metroid Redux). */
#ifndef REDUX_SM_XRAY_WIDE_H
#define REDUX_SM_XRAY_WIDE_H

#include <stddef.h>
#include <stdint.h>

/* layout 0 = SMZ3, 1 = ALttP alone (untouched), 2 = SM alone. Returns 0, or -1 when the bytes it changes are not the game's. */
int redux_sm_xray_wide(uint8_t *rom, size_t len, int layout);

#endif
