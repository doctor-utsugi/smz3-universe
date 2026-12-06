/* Super Metroid: a missile station refills missiles, Super Missiles and Power Bombs. */
#ifndef SM_REFILL_STATION_H
#define SM_REFILL_STATION_H
#include <stddef.h>
#include <stdint.h>
int redux_sm_refill_station(uint8_t *rom, size_t len, int layout);
#endif
