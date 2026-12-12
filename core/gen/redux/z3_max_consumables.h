/* ALttP Redux's max consumables (60 bombs, 99 arrows), done on the randomizer's own capacity code. */
#ifndef Z3_MAX_CONSUMABLES_H
#define Z3_MAX_CONSUMABLES_H

#include <stddef.h>
#include <stdint.h>

/* layout 0 = SMZ3, 1 = A Link to the Past alone. -1 when the capacity code is not where it should be. */
int redux_z3_max_consumables(uint8_t *rom, size_t len, int layout);

#endif
