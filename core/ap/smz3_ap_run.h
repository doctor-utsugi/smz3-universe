/* An Archipelago run in the app: made from a patch file, kept in a run slot like any other, and what its screens show. */
#ifndef SMZ3_AP_RUN_H
#define SMZ3_AP_RUN_H
#include "smz3_ap.h"
#include "smz3_ap_patch.h"
#include "smz3_run.h"

/* .apsm, .apsmz3 or .aplttp */
int smz_ap_patch_name(const char *file);
int smz_ap_run_is(const SmzRun *r);
/* The run and its ROM (malloc'd) from a patch and the base ROMs (ap_patch_rom); rom_path and the dates are the host's.
 * kept is the first text beside the run, with the room when the patch names one. NULL with the reason in err. */
uint8_t *smz_ap_run_make(const uint8_t *patch, size_t n, const uint8_t *sm, size_t sm_n, const uint8_t *z3, size_t z3_n,
                         SmzRun *run, size_t *rom_len, char **kept, char *err, size_t errcap);
/* A patch opened again after its room got another address: the kept text with the new one (malloc'd), NULL when it stays */
char *smz_ap_kept_moved(const char *kept, const char *fresh);
/* Lines a pad can send: chat, commands and a hint for each item that opens the way */
const char *const *smz_ap_phrases(int mode, int *n);
/* A log line in rows no wider than max, each keeping its colours; width measures plain text. Returns how many rows. */
int smz_ap_wrap(const char *line, float max, float (*width)(void *u, const char *s), void *u, char out[][AP_LINE], int rows);
#endif
