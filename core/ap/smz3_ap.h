/* An Archipelago session (docs/PLAN_ARCHIPELAGO.md): the room's protocol on a thread of its own, and each frame the game's
 * memory, where checks are read and items delivered. Every function may be called from any thread. Hosts open a session
 * before the game, call smz_ap_frame after each emulated frame and close it after. */
#ifndef SMZ3_AP_H
#define SMZ3_AP_H
#include <stddef.h>
#include <stdint.h>

typedef struct SmzAp SmzAp;

enum { AP_CONNECTING, AP_CONNECTED, AP_RETRYING, AP_REFUSED };   /* refused: it needs the player (password, address...) */
enum { AP_WHY_NONE, AP_WHY_ADDRESS, AP_WHY_PASSWORD, AP_WHY_OTHER };   /* the field of the join screen a refusal is about */

/* Colours inside log lines: a byte below 8 switches to it until the next one */
enum { AP_C_TEXT = 1, AP_C_ME, AP_C_PLAYER, AP_C_ITEM, AP_C_KEY_ITEM, AP_C_PLACE, AP_C_DIM };
#define AP_LINE 240
#define AP_LOG 128

/* What is kept beside a run, as text lines: where the room is, and the checks made, which outlive the game's own queues. */
typedef struct {
    char address[128], password[64];
    int deathlink;            /* -1: as the ROM says */
} ApSettings;
void smz_ap_settings_parse(const char *text, ApSettings *s);
/* How far the run was: its checks and the goal */
void smz_ap_progress(const char *text, int *found, int *total, int *goal);
/* text (the kept file, or NULL) with these settings in place of its own; malloc'd */
char *smz_ap_settings_text(const char *text, const ApSettings *s);

typedef struct {
    int mode;                 /* SMZ_MODE_* */
    const uint8_t *rom;       /* read while opening only */
    size_t rom_len;
    const char *kept;         /* the text beside the run, or NULL */
    int (*save)(void *u, const char *text, size_t n);   /* writes it again, from the session's thread; 0 when written */
    char *(*cache_read)(void *u, const char *key);      /* names of other games: malloc'd text or NULL; either may be NULL */
    void (*cache_write)(void *u, const char *key, const char *text, size_t n);
    void *u;
} ApOpen;

/* NULL when the ROM is not one Archipelago made for that game. */
SmzAp *smz_ap_open(const ApOpen *o);
void smz_ap_close(SmzAp *a);
/* The browser has no thread for it: call this about every frame, in the menu too. Elsewhere it does nothing. */
void smz_ap_pump(SmzAp *a);
/* After each emulated frame. */
void smz_ap_frame(SmzAp *a, uint8_t *wram, size_t wram_len, uint8_t *sram, size_t sram_len);

int smz_ap_state(SmzAp *a, char *why, size_t cap, int *field);   /* AP_*; why and field (AP_WHY_*) tell a refusal or the last failure */
void smz_ap_retry(SmzAp *a);                                      /* tries now instead of at the next turn */
void smz_ap_counts(SmzAp *a, int *found, int *total, int *hint_points, int *hint_cost);
typedef struct { char name[64], game[64]; int me, status; } ApPlayer;   /* status: 0 not seen, 5 connected, 10 ready, 20 playing, 30 goal */
int smz_ap_players(SmzAp *a, ApPlayer *out, int max);             /* the player first; returns how many there are */
/* Log line i counted back from the last one (0); 0 when there is none. seq goes up with each line added. */
int smz_ap_log(SmzAp *a, int i, char *out, size_t cap);
unsigned smz_ap_log_seq(SmzAp *a);
/* The next notice to show over the game: "Got Hookshot from Bob". kind 1 got, 2 sent, 3 other. 0 when none waits. */
int smz_ap_notice(SmzAp *a, char *out, size_t cap, int *kind);
void smz_ap_say(SmzAp *a, const char *text);
int smz_ap_deathlink(SmzAp *a);                                   /* -1: this game has none */
void smz_ap_set_deathlink(SmzAp *a, int on);
/* What Archipelago wrote in a ROM's name: 1 when it is one of its ROMs for mode. */
int smz_ap_rom(int mode, const uint8_t *rom, size_t len);
int smz_ap_rom_deathlink(int mode, const uint8_t *rom, size_t len);   /* the player's option, 0 or 1 */
#endif
