#include "smz3_redux.h"
#include "sm_pb_reveal.h"
#include "sm_red_doors.h"
#include "sm_refill_station.h"
#include "sm_fast_doors.h"
#include "sm_screw_frozen.h"
#include "z3_flute_cancel.h"
#include "z3_mothula_sword.h"
#include "z3_redux_colors.h"
#include "sm_xray_wide.h"
#include "z3_max_consumables.h"

int smz_redux_apply(uint8_t *rom, size_t len, int layout, int bits, const uint8_t *z3)
{
    int sm_half = layout != 1, z3_half = layout != 2 && z3;
    if ((bits & SMZ_REDUX_SCREW) && sm_half && redux_sm_screw_frozen(rom, len, layout)) return -1;
    if ((bits & SMZ_REDUX_PBREVEAL) && sm_half && redux_sm_pb_reveal(rom, len, layout)) return -1;
    if ((bits & SMZ_REDUX_REDDOOR) && sm_half && redux_sm_red_doors(rom, len, layout)) return -1;
    if ((bits & SMZ_REDUX_REFILL) && sm_half && redux_sm_refill_station(rom, len, layout)) return -1;
    if ((bits & SMZ_REDUX_FASTDOOR) && sm_half && redux_sm_fast_doors(rom, len, layout)) return -1;
    if ((bits & SMZ_REDUX_XRAY) && sm_half && redux_sm_xray_wide(rom, len, layout)) return -1;
    if ((bits & SMZ_REDUX_FLUTE) && z3_half && redux_z3_flute_cancel(rom, len, layout, z3)) return -1;
    if ((bits & SMZ_REDUX_MOTHULA) && z3_half && redux_z3_mothula_sword(rom, len, layout, z3)) return -1;
    if ((bits & SMZ_REDUX_COLORS) && z3_half && redux_z3_colors(rom, len, layout, z3)) return -1;
    if ((bits & SMZ_REDUX_CONSUMABLES) && z3_half && redux_z3_max_consumables(rom, len, layout)) return -1;
    return 0;
}
