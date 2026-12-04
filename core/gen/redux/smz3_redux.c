#include "smz3_redux.h"
#include "sm_pb_reveal.h"
#include "sm_screw_frozen.h"
#include "z3_flute_cancel.h"
#include "z3_mothula_sword.h"

int smz_redux_apply(uint8_t *rom, size_t len, int layout, int bits, const uint8_t *sm, const uint8_t *z3)
{
    int sm_half = layout != 1 && sm, z3_half = layout != 2 && z3;
    if ((bits & SMZ_REDUX_SCREW) && sm_half && redux_sm_screw_frozen(rom, len, layout, sm)) return -1;
    if ((bits & SMZ_REDUX_PBREVEAL) && sm_half && redux_sm_pb_reveal(rom, len, layout, sm)) return -1;
    if ((bits & SMZ_REDUX_FLUTE) && z3_half && redux_z3_flute_cancel(rom, len, layout, z3)) return -1;
    if ((bits & SMZ_REDUX_MOTHULA) && z3_half && redux_z3_mothula_sword(rom, len, layout, z3)) return -1;
    return 0;
}
