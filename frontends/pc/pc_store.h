/* Where the PC frontend keeps its files, and the base ROMs the generator needs. */
#ifndef PC_STORE_H
#define PC_STORE_H

#include <stddef.h>
#include <stdint.h>
#include "smz3_run.h"
#include "smz3_ui.h"

/* Data folder: "<exe folder>/data" when a file named portable.txt sits beside the program, else ~/.local/share/smz3. */
const char *store_dir(void);
const char *store_exe_dir(void);
/* "<dir>/<rel>" in a static buffer, one per thread (the folders are created on demand). */
const char *store_path(const char *fmt, ...);
/* The game (SMZ_MODE_*) whose runs store_path's "runs/..." paths reach. */
void store_set_mode(int mode);
/* Binds the calling thread to one game's runs whatever store_set_mode says later (-1 follows it again); store_get_mode
 * answers the thread's game. The online requests started from the menu keep the game they were started in. Returns the
 * thread's binding before. */
int store_thread_mode(int mode);
int store_get_mode(void);

/* Paths of the two base ROMs, kept in config.txt. */
void store_roms_get(char sm[512], char z3[512]);
void store_roms_set(const char *sm, const char *z3);
/* Loads and checks the base ROMs (3 MB Super Metroid JU, 1 MB ALttP JP v1.0). Returns 0 or -1 with the reason in err. */
int store_load_base(uint8_t **sm, uint8_t **z3, char *err, size_t errcap);
/* Only the Super Metroid ROM, all a Super Metroid run needs. */
int store_load_sm(uint8_t **sm, char *err, size_t errcap);
/* Only the A Link to the Past ROM, all an A Link to the Past run needs. */
int store_load_z3(uint8_t **z3, char *err, size_t errcap);

uint8_t *store_read(const char *path, size_t *len);
/* Whole or not at all, but a power cut may lose it: settings and what can be made again. */
int store_write(const char *path, const void *data, size_t len);
/* On the disk when it returns: a run's files and what cannot be made again. */
int store_keep(const char *path, const void *data, size_t len);
/* store_keep on a thread of its own, in order, so play never waits for the disk. Reading the same path waits for it. */
int store_later(const char *path, const void *data, size_t len);
/* Waits for everything store_later was given; the app does not end before it. */
void store_settle(void);
/* store_keep for what is written only once (a finish, a paused race): one that fails waits in memory with those after it, in
 * order. store_must_again tries them again, 1 when the last one got written just now. Main thread only. */
int store_must(const char *path, const void *data, size_t len);
int store_must_again(void);
int store_must_waits(void);
void store_must_drop(const char *path);   /* its file is no longer wanted */
/* 1 once after a store_keep or store_later that failed: the player is told. */
int store_lost(void);

/* The embedded IPS patch the generator asks for. */
const uint8_t *store_ips(void *user, const char *name, size_t *len);

/* Fills the menu's slots from the run files. */
void store_fill_slots(SmzUi *u);
int store_run_load(int slot, SmzRun *r);
int store_run_save(int slot, const SmzRun *r);
int store_run_later(int slot, const SmzRun *r);   /* through store_later */
void store_run_delete(int slot);
/* First free slot or -1. */
int store_free_slot(void);

#endif
