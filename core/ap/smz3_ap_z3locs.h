/* tools/ap/gen_alttp_locs.py: the checks of Archipelago's A Link to the Past in the save block at $7EF000. */
#ifndef SMZ3_AP_Z3LOCS_H
#define SMZ3_AP_Z3LOCS_H
#include <stdint.h>
/* off, mask: the 16-bit word and its bits; kind 1: a room's word (off / 2 is the room), 2: a shop counter, one byte;
 * no_collect: never marked for a check another player collected */
typedef struct { int32_t id; uint16_t off, mask; uint8_t kind, no_collect; } ApZ3Loc;
extern const ApZ3Loc AP_Z3_LOCS[];
extern const int AP_Z3_LOCS_N;
#endif
