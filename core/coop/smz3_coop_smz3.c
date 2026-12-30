#include <string.h>
#include "smz3_coop_smz3.h"
#include "smz3_coop_sm.h"
#include "smz3_itemnames.h"

#define Q_BASE 0x4000        /* the combo's receive queue in save RAM: 4-byte entries {player, item}, read/write pointers */
#define Q_READ 0x4600
#define Q_WRITE 0x4602
#define Q_SEED 0x46A0        /* mw_init's copy of the ROM's seed data: the queue is set up once it matches */
#define ROM_SEED 0xFF50
#define SEED_LEN 0x50
#define Q_SHADOW 0x5000      /* each entry's location id, a word (S4 §1.4); the combo's save RAM is 32 KB */
#define Q_MAX 384            /* past this the entries would run into the pointers */
#define ITEM_TABLE 0x386000

static int rd16(const uint8_t *p, int a) { return p[a] | p[a + 1] << 8; }
static void wr16(uint8_t *p, int a, int v) { p[a] = (uint8_t)v; p[a + 1] = (uint8_t)(v >> 8); }

int smz_coop_smz3_item(const SmzCoop *c, int j)
{
    if ((unsigned)j >= smz_coop_smz3_map_count || !c->rom) return -1;
    size_t at = ITEM_TABLE + (size_t)smz_coop_smz3_loc_id[j] * 8 + 2;
    if (at >= c->rom_len) return -1;
    int item = c->rom[at], d = smz3_locations[j].game == SMZ3_GAME_ZELDA && (unsigned)j < smz_coop_z3_map_count ? smz_coop_z3_dungeon[j] : -1;
    if (item == 0x24 || (item >= 0xA0 && item <= 0xAF)) return -1;   /* small keys */
    if (d > 0 && d < 14) {   /* the patch writes a dungeon's own items as the generic ones */
        int k = item == 0x33 ? 0 : item == 0x25 ? 1 : item == 0x32 ? 2 : -1;
        if (k >= 0) return smz_coop_smz3_ditems[d][k] ? smz_coop_smz3_ditems[d][k] : -1;
    }
    return item;
}

const char *smz_coop_smz3_item_name(int item)
{
    static char name[48];
    name[0] = 0;
    for (size_t i = 0; i < sizeof SMZ_ITEM_NAMES / sizeof SMZ_ITEM_NAMES[0]; i++) if (SMZ_ITEM_NAMES[i].id == item) {
        const char *s = SMZ_ITEM_NAMES[i].name;   /* CamelCase into words */
        size_t n = 0;
        for (; *s && n + 2 < sizeof name; s++) {
            if (n && *s >= 'A' && *s <= 'Z' && name[n - 1] != ' ' && !(name[n - 1] >= 'A' && name[n - 1] <= 'Z')) name[n++] = ' ';   /* BigKeyIP: Big Key IP */
            name[n++] = *s;
        }
        name[n] = 0;
        break;
    }
    return name[0] ? name : "an item";
}

/* SMZ3's Super Metroid items ($B0-$C4) in the order the game alone numbers them */
const char *smz_coop_smz3_item_icon(int item)
{
    static const uint8_t SM_ID[21] = {16, 14, 12, 11, 19, 18, 13, 7, 17, 4, 8, 5, 6, 9, 10, 15, 0, 20, 1, 2, 3};
    return item >= 0xB0 && item < 0xB0 + 21 ? smz_coop_sm_item_icon(SM_ID[item - 0xB0]) : NULL;
}

static int queue_ready(const SmzCoop *c)
{
    return c->sram && c->sram_len >= Q_SHADOW + 2 * Q_MAX && c->rom && c->rom_len >= ROM_SEED + SEED_LEN
        && !memcmp(c->sram + Q_SEED, c->rom + ROM_SEED, SEED_LEN);
}

static int loc_of_id(int id)
{
    static int16_t of[512];
    static int ready;
    if (!ready) {
        memset(of, 0xFF, sizeof of);
        for (unsigned j = 0; j < smz_coop_smz3_map_count; j++)
            if (smz_coop_smz3_loc_id[j] >= 0 && smz_coop_smz3_loc_id[j] < 512) of[smz_coop_smz3_loc_id[j]] = (int16_t)j;
        ready = 1;
    }
    return id >= 0 && id < 512 ? of[id] : -1;
}

/* The ROM gave location j's item: its flag joins the ones written while its game runs */
static void given(SmzCoop *c, int j)
{
    int bit, o;
    if (j < 0) return;
    if ((o = smz_coop_z3_loc_flag(j, &bit)) >= 0 && o < SMZ_COOP_BLOCK) c->room[o] |= (uint8_t)bit;
    else if ((o = smz_coop_sm_loc_flag(j, &bit)) >= 0) c->sm_locs[o - 0xB0] |= (uint8_t)bit;
}

/* The $0402 bit of location j's chest when it is in the room the player stands in and the ROM can open it there */
static int chest_here(const SmzCoop *c, const uint8_t *w, smz3_game game, int j)
{
    int bit, o = game == SMZ3_GAME_ZELDA && smz_coop_z3_live(c) && w[0x10] == 0x07 && !w[0x11] && w[0x1B] ? smz_coop_z3_loc_flag(j, &bit) : -1;
    if (o < 0 || o >= 0x250 || rd16(w, 0xA0) != o / 2) return 0;
    int m = bit << (o & 1 ? 12 : 4);
    return m >= 0x100 && m < 0x100 << w[0x498] / 2 && !(rd16(w, 0x402) & m) ? m : 0;
}

/* Location j's item still lies where the player is: taking it would give it twice */
static int held(const uint8_t *w, smz3_game game, int j)
{
    int bit, o;
    if (game == SMZ3_GAME_METROID) return smz_coop_sm_loc_flag(j, &bit) >= 0 && smz_coop_sm_plm_live(w, smz_coop_smz3_loc_id[j]);
    if (game != SMZ3_GAME_ZELDA || (o = smz_coop_z3_loc_flag(j, &bit)) < 0) return 0;
    if (o < 0x250) return w[0x1B] && (w[0xA0] | w[0xA1] << 8) == o / 2;
    return o >= 0x280 && o < 0x300 && !w[0x1B] && w[0x8A] == o - 0x280;
}

static int queued(const SmzCoop *c, int id, int wptr)
{
    for (int k = 0; k < wptr && k < Q_MAX; k++) if (rd16(c->sram, Q_SHADOW + 2 * k) == id) return 1;
    return 0;
}

#define CHEST_ROOM 0x17744    /* $7F7744/46: a room and its chests to draw opened (live_open.asm) */
#define CHEST_BITS 0x17746

/* The player opened the chest in the frame between its item being queued and the ROM drawing it: the queued one goes. The
 * ROM clears the bit it drew, so one still set there and set in $0402 is the player's. */
static int chest_taken(SmzCoop *c, uint8_t *w, smz3_game game, int rptr, int wptr)
{
    int bit = c->chest_wait;
    if (!bit) return wptr;
    if (game != SMZ3_GAME_ZELDA || rd16(w, 0xA0) != c->chest_room || rd16(w, CHEST_ROOM) != c->chest_room || !(rd16(w, CHEST_BITS) & bit)) c->chest_wait = 0;
    else if (rd16(w, 0x402) & bit) {
        c->chest_wait = 0;
        wr16(w, CHEST_BITS, rd16(w, CHEST_BITS) & ~bit);
        if (wptr > rptr) wr16(c->sram, Q_WRITE, --wptr);
    }
    return wptr;
}

void smz_coop_smz3_queue(SmzCoop *c, uint8_t *w, size_t wl, smz3_game game)
{
    if ((game != SMZ3_GAME_ZELDA && game != SMZ3_GAME_METROID) || !queue_ready(c)) return;
    int rptr = rd16(c->sram, Q_READ), wptr = rd16(c->sram, Q_WRITE), items = 0;
    if (wptr > Q_MAX) return;
    wptr = chest_taken(c, w, game, rptr, wptr);
    if (c->chest_wait) return;
    for (int k = 0; k < rptr && k < wptr; k++) given(c, loc_of_id(rd16(c->sram, Q_SHADOW + 2 * k)));
    for (int i = 0; i < c->ngive;) {
        int j = c->give_loc[i], id = smz_coop_smz3_loc_id[j];
        int drop = smz3_location_cleared(&smz3_locations[j], game, w, wl, c->sram, c->sram_len) > 0 || queued(c, id, wptr);
        int chest = drop ? 0 : chest_here(c, w, game, j);
        if (!drop && !chest && held(w, game, j)) { i++; continue; }
        if (!drop) {
            if (wptr >= Q_MAX) break;
            wr16(c->sram, Q_BASE + 4 * wptr, c->give_seat[i] + 1);
            wr16(c->sram, Q_BASE + 4 * wptr + 2, c->give[i]);
            wr16(c->sram, Q_SHADOW + 2 * wptr, id);
            wr16(c->sram, Q_WRITE, ++wptr);
            items++;
            if (chest) {
                wr16(w, CHEST_BITS, (rd16(w, CHEST_ROOM) == rd16(w, 0xA0) ? rd16(w, CHEST_BITS) : 0) | chest);
                wr16(w, CHEST_ROOM, rd16(w, 0xA0));
                c->chest_wait = chest;   /* the rest wait until this one is settled, so its entry stays the last */
                c->chest_room = rd16(w, 0xA0);
            }
        }
        c->ngive--;
        memmove(c->give + i, c->give + i + 1, sizeof c->give[0] * (size_t)(c->ngive - i));
        memmove(c->give_loc + i, c->give_loc + i + 1, sizeof c->give_loc[0] * (size_t)(c->ngive - i));
        memmove(c->give_seat + i, c->give_seat + i + 1, sizeof c->give_seat[0] * (size_t)(c->ngive - i));
        if (c->chest_wait) break;
    }
    smz_coop_note_items(c, items);
}
