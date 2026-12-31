#ifndef PC_AP_H
#define PC_AP_H
/* Archipelago on PC and in the browser (docs/PLAN_ARCHIPELAGO.md): patch files into runs, the join screen's session, and
 * the run's connection, notices and tracker tab in play. The session itself is core/ap/smz3_ap.h. */
#include <SDL.h>
#include <stddef.h>
#include <stdint.h>
#include "smz3_run.h"
#include "smz3_ui.h"

/* Takes a patch file: the menu goes to its game's join screen, on the run it makes (or the one it made before). Returns
 * what went wrong, "" when nothing did. */
const char *ap_take_patch(SmzUi *u, const char *path);
/* ACT_AP's AP_DO_* and the menu's turns while it connects: the slot to play (from 0), or -1. */
int ap_action(SmzUi *u, int what);
int ap_menu_tick(SmzUi *u);
void ap_slot_fill(SmzUi *u, int i, const SmzRun *r);   /* what the lists show of an Archipelago run */

void ap_begin(int slot, const SmzRun *r, const uint8_t *rom, size_t len);   /* the join screen's session goes on, or a new one */
int ap_on(void);
void ap_frame(uint8_t *wram, size_t wn, uint8_t *sram, size_t sn);   /* after every emulated frame */
void ap_end(void);

void ap_hud(float gx, float gw, int wh, float top, int over);   /* notices and the connection's mark; over: the tracker is open */
void ap_tab(float x, float y, float w, float bottom, float u, int touch);   /* touch: without the line to send, whose buttons the caller draws */
/* The tab's keys and buttons, as the CHAT tab's; 1 when it took the press. */
int ap_tab_key(SDL_Keycode k);
int ap_tab_pad(int b);
void ap_typed(const char *text);
const char *ap_phrase(void);   /* the line the pad and the touch screen would send */
void ap_phrase_step(int d);
void ap_phrase_send(void);
int ap_deathlink(void);        /* -1: this game has none */
void ap_deathlink_flip(void);
#endif
