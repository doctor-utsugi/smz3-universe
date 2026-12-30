/* The live side of co-op past A Link to the Past alone (docs/coop/S5_SM_SMZ3_LIVE.md), for every frontend: the partners'
 * Samus, SMZ3's Link, and the enemies a partner killed. The host calls smz_live_frame after every frame, sends what
 * smz_live_out hands it, gives each relay message to smz_live_in and draws smz_live_partners' pieces. */
#ifndef SMZ3_COOP_LIVE_H
#define SMZ3_COOP_LIVE_H

#include <stddef.h>
#include <stdint.h>
#include "smz3_coop.h"
#include "smz3_coop_pose.h"
#include "smz3_coop_draw.h"

/* Message kinds after smz3_coop_pose.h's 1-5; an app without this code ignores them. */
enum { SMZ_FAST_DEAD = 6, SMZ_FAST_SAMUS = 7, SMZ_FAST_COLOURS = 8, SMZ_FAST_SHOTS = 9, SMZ_FAST_WANT = 10, SMZ_FAST_TILES = 11, SMZ_FAST_FX = 12, SMZ_FAST_POTS = 13 };

/* Dead enemies (kind 6): game (1 ALttP, 2 Super Metroid), place, which enemy list, how many, then each one's word. */
enum { SMZ_DEAD_GAME = 1, SMZ_DEAD_PLACE = 2, SMZ_DEAD_LIST = 4, SMZ_DEAD_COUNT = 6, SMZ_DEAD_IDS = 7, SMZ_DEAD_N = 56,
       SMZ_DEAD_MS = 500, SMZ_DEAD_STALE_MS = 1500 };
/* Samus (kind 7): x, y, room, shown, the hash of her tiles, the two tile sources (address, bytes for the first and the
 * second row / $20), the arm cannon's tile, how many entries, then each: dx, dy, tile, flags (bit 0 16 x 16, bits 1-2
 * priority, 6-7 flips). */
enum { SMZ_SAMUS_X = 1, SMZ_SAMUS_Y = 3, SMZ_SAMUS_ROOM = 5, SMZ_SAMUS_SHOWN = 7, SMZ_SAMUS_SKIN = 8, SMZ_SAMUS_SRC = 12,
       SMZ_SAMUS_GUN = 22, SMZ_SAMUS_COUNT = 25, SMZ_SAMUS_ENTRIES = 26, SMZ_SAMUS_N = 24, SMZ_SAMUS_MAX = SMZ_SAMUS_ENTRIES + 4 * SMZ_SAMUS_N };
/* Shots (kind 9): room, how many, then each: x, y, its spritemap in bank $93. */
enum { SMZ_SHOTS_ROOM = 1, SMZ_SHOTS_COUNT = 3, SMZ_SHOTS_LIST = 4, SMZ_SHOTS_N = 10 };
/* Effects (kind 12): room, which (bit 0 the grapple beam, bit 1 a power bomb's blast); the beam: from x, y, to x, y, the
 * tiles of its tip and its rope, their OAM attributes (rope, tip); the blast: x, y, radius, BGR555 colour. */
enum { SMZ_FX_ROOM = 1, SMZ_FX_ON = 3, SMZ_FX_BEAM = 4, SMZ_FX_TIP = 12, SMZ_FX_ROPE = 15, SMZ_FX_ATTR = 18, SMZ_FX_BLAST = 20,
       SMZ_FX_RADIUS = 24, SMZ_FX_COLOUR = 25, SMZ_FX_LEN = 27 };
/* Tiles wanted (kind 10): seat, how many, 3 byte sources. Tiles (kind 11): how many, then source and 32 bytes each. */
enum { SMZ_WANT_N = 39, SMZ_TILES_N = 3, SMZ_TILE_SLOTS = 4096, SMZ_TILE_QUEUE = 128, SMZ_TILES_HZ = 100 };

/* Pots gone (kind 13, ALttP indoors): room, a bit for each of the room's liftable things ($0500 + 2i) that is not there. */
enum { SMZ_POTS_ROOM = 1, SMZ_POTS_MASK = 3, SMZ_POTS_LEN = 5 };

typedef struct { uint32_t src; uint8_t px[32]; } SmzTile;   /* src 0: empty */
typedef struct { int x, y, rx, ry; uint32_t rgb; } SmzBlast;   /* a power bomb's blast: an ellipse on the SNES screen, its colour added to the picture */

typedef struct {
    const uint8_t *rom;
    size_t rom_len;
    int game;                                     /* the game of the last frame: 1 ALttP, 2 Super Metroid, 0 none */
    uint32_t skin;                                /* hash of this ROM's Samus tiles (0: no Super Metroid in it) */
    /* dead enemies */
    int place, list;                              /* where the list below is for, -1 for nowhere */
    uint8_t back_n[32], back_seen[4][32];   /* respawning enemies: deaths by slot, ours and the last known of each partner */
    uint32_t came_in;
    int boss_done;                                /* Super Metroid: this room's boss was told to die */
    uint16_t dead[SMZ_DEAD_N];
    int ndead, dead_new;
    uint8_t was_state[16];
    uint16_t was_id[32];                          /* ALttP: the 16 slots' identities; Super Metroid: the 32 slots' headers */
    int was_kills;
    uint32_t killing;                             /* Super Metroid: the slots whose death was asked for, a bit each */
    uint16_t asked[16];                           /* ALttP: frames before a slot's death is asked for again */
    uint8_t asked_hp[16];
    uint8_t in_dead[4][SMZ_FAST_MAX];
    uint32_t in_dead_at[4], dead_sent;
    /* pots */
    int pots_room, pots_new;                      /* the room of the masks below, -1 for none */
    uint16_t pots_kept, pots_here, pots_gone;     /* over a key, a switch or a hole: each player's own; there now; lifted */
    uint8_t in_pots[4][SMZ_POTS_LEN];
    uint32_t in_pots_at[4], pots_sent;
    /* Samus */
    uint8_t samus[SMZ_SAMUS_MAX], shots[SMZ_FAST_MAX], colours[33], link[SMZ_POSE_MAX];
    int samus_len, shots_len, link_len, shots_had, colours_new, fx_had;
    uint8_t fx[SMZ_FX_LEN];                       /* fx[0] 0: not in play */
    uint32_t gun, tip, rope;                      /* where the game last took the cannon's and the grapple beam's tiles from */
    int cam[2][2], have_cam;
    uint8_t of[4][SMZ_SAMUS_MAX], in_shots[4][SMZ_FAST_MAX];
    uint8_t in_fx[4][SMZ_FX_LEN], was_radius[4];
    uint32_t fx_at[4];
    uint16_t in_colours[4][16];
    uint32_t at[4], pat[4], shots_at[4], colours_at[4];
    int px[4], py[4];
    uint32_t sent, colours_sent, want_sent, load_at;
    int load;                                     /* messages sent lately, in thousandths, going down SMZ_TILES_HZ a second */
    int step;                                     /* the messages of a send still to hand out, a bit each */
    /* tiles between players whose Samus differ */
    SmzTile *tiles[4];                            /* made when a partner needs it, SMZ_TILE_SLOTS each */
    uint32_t tiles_of[4];                         /* the skin they are of */
    uint8_t whole[4][SMZ_SAMUS_MAX];              /* the last pose with all its tiles here, drawn while a newer one lacks some */
    uint32_t want[4][SMZ_WANT_N];
    int nwant[4];
    uint32_t queue[SMZ_TILE_QUEUE];               /* sources a partner asked for */
    int nqueue;
} SmzLive;

/* A run starts: its ROM, kept by the host until smz_live_end or the next reset. */
void smz_live_reset(SmzLive *v, const uint8_t *rom, size_t rom_len);
void smz_live_end(SmzLive *v);
/* After every emulated frame, after smz_coop_frame. ALttP alone: only the enemies; the host does the rest as before. seen
 * is the work RAM the picture was made from when the host keeps one (3DS), else the same as wram. */
void smz_live_frame(SmzLive *v, const SmzCoop *c, uint8_t *wram, const uint8_t *seen, size_t wram_len,
                    const uint8_t *sram, size_t sram_len, uint32_t now_ms);
/* The next message to send now, its length, 0 when there is none; the host calls it until it says 0. */
int smz_live_out(SmzLive *v, const SmzCoop *c, uint8_t out[SMZ_FAST_MAX], uint32_t now_ms);
/* A relay message (seat byte first). 1 when it was one of these kinds, 0 for smz_fast_in. */
int smz_live_in(SmzLive *v, const SmzCoop *c, const uint8_t *msg, int len, uint32_t now_ms);
/* The pieces of the partners near this player in the game that runs, as smz_draw_partners returns them. */
int smz_live_partners(SmzLive *v, SmzDraw *d, const SmzCoop *c, const SmzPoses *ps, const uint8_t *wram, size_t wram_len,
                      const uint8_t *vram, const uint16_t *cgram, int back, int show_names, uint32_t now_ms, SmzPiece *out, int max);
/* The partners' power bomb blasts on this player's screen, for the picture of `back` frames ago; how many. */
int smz_live_blasts(const SmzLive *v, const SmzCoop *c, const uint8_t *wram, size_t wram_len, int back, uint32_t now_ms, SmzBlast out[4]);
/* The blast's pixels on line y, x0 to x1 - 1; 0 when it does not reach the line. */
int smz_blast_line(const SmzBlast *b, int y, int *x0, int *x1);

#endif
