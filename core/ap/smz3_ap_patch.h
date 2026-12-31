/* An Archipelago patch file (.apsm, .apsmz3, .aplttp): what it says of itself, and the ROM it makes from the player's own
 * ROMs (docs/PLAN_ARCHIPELAGO.md). The result is the one Archipelago makes, byte for byte. */
#ifndef SMZ3_AP_PATCH_H
#define SMZ3_AP_PATCH_H
#include <stddef.h>
#include <stdint.h>
#include "smz3_run.h"

#define AP_NAME 64

typedef struct {
    int mode;                 /* SMZ_MODE_* */
    int slot;                 /* the player's number in the multiworld */
    char player[AP_NAME];
    char server[128];         /* "" when the file names none */
} ApPatchInfo;

/* Reads the manifest. 0, or -1 with the reason in err. */
int ap_patch_info(const uint8_t *z, size_t n, ApPatchInfo *info, char *err, size_t errcap);
/* The player's ROM, malloc'd. sm and z3 are the base ROMs (3 MB Super Metroid JU, 1 MB A Link to the Past JP 1.0); the one
 * the game does not use may be NULL. NULL with the reason in err. */
uint8_t *ap_patch_rom(const uint8_t *z, size_t n, const uint8_t *sm, size_t sm_n, const uint8_t *z3, size_t z3_n, size_t *len, char *err, size_t errcap);

/* tools/ap/gen_ap_data_c.py: Archipelago's base patch for SMZ3 and the certificate authorities, both deflated */
extern const uint8_t ap_zsm_ips[], ap_ca_pem[];
extern const size_t ap_zsm_ips_len, ap_ca_pem_len;
#endif
