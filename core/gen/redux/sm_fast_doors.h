/* Super Metroid alone: faster door transitions and elevators (SMZ3 has its own). */
#ifndef SM_FAST_DOORS_H
#define SM_FAST_DOORS_H
#include <stddef.h>
#include <stdint.h>
int redux_sm_fast_doors(uint8_t *rom, size_t len, int layout);
#endif
