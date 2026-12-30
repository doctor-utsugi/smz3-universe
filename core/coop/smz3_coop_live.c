#include <stdlib.h>
#include <string.h>
#include "smz3_coop_live.h"
#include "smz3_coop_font.h"
#include "smz3_state.h"

static int rd16(const uint8_t *w, int a) { return w[a] | w[a + 1] << 8; }
static void wr16(uint8_t *w, int a, int v) { w[a] = (uint8_t)v; w[a + 1] = (uint8_t)(v >> 8); }
static uint32_t rd24(const uint8_t *p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16; }
static void wr24(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); }

/* ---- the Super Metroid half of the ROM ---- */
/* n bytes at a Super Metroid address, NULL when the ROM has none there. SMZ3 keeps each of its banks in the upper half of
 * a 64 KB one (the first 2 MB in odd banks, the rest in even ones) and Samus's tiles in banks $44-$5A, read as they are. */
static const uint8_t *sm_at(const SmzLive *v, uint32_t a, size_t n)
{
    size_t bank = a >> 16 & 0xFF, low = a & 0xFFFF, o;
    int combo = v->rom_len > 0x500000;
    if (combo && bank >= 0x40 && bank < 0x7E) o = a;
    else {
        if (low < 0x8000) return NULL;
        bank &= 0x7F;
        o = !combo ? bank * 0x8000 + (low - 0x8000) : bank < 0x40 ? (bank << 16) + low : ((bank - 0x40) << 16) + (low - 0x8000);
    }
    return o + n <= v->rom_len ? v->rom + o : NULL;
}

static int samus_bank(const SmzLive *v, uint32_t src)
{
    int b = (int)(src >> 16);
    return v->rom_len > 0x500000 ? (b >= 0x44 && b <= 0x4B) || (b >= 0x54 && b <= 0x5A) : (b >= 0x9C && b <= 0x9F) || b >= 0xF5;
}

static uint32_t skin_hash(const SmzLive *v)
{
    uint32_t h = 2166136261u;
    for (int b = 0; b < 256; b++) {
        if (!samus_bank(v, (uint32_t)b << 16)) continue;
        const uint8_t *p = sm_at(v, (uint32_t)b << 16 | (v->rom_len > 0x500000 ? 0 : 0x8000), 0x8000);
        for (int i = 0; p && i < 0x8000; i++) h = (h ^ p[i]) * 16777619u;
    }
    return h ? h : 1;
}

void smz_live_end(SmzLive *v)
{
    for (int s = 0; s < 4; s++) { free(v->tiles[s]); v->tiles[s] = NULL; }
    v->rom = NULL; v->rom_len = 0; v->game = 0;
}

void smz_live_reset(SmzLive *v, const uint8_t *rom, size_t rom_len)
{
    smz_live_end(v);
    memset(v, 0, sizeof *v);
    v->rom = rom; v->rom_len = rom ? rom_len : 0;
    v->place = v->pots_room = -1;
    if (rom && !smz3_z3_alone()) v->skin = skin_hash(v);
}

/* ---- dead enemies ---- */
/* ALttP's plain enemies: a bit per sprite type. Bosses and their parts, NPCs, objects, traps and drops are not here. */
static int z3_enemy(int type)
{
    static const uint8_t T[] = {
        0x00, 0x01, 0x08, 0x0A, 0x0D, 0x0E, 0x0F, 0x11, 0x12, 0x13, 0x17, 0x18, 0x19, 0x20, 0x22, 0x23, 0x24, 0x26, 0x3E, 0x41,
        0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F, 0x56, 0x58, 0x64, 0x6A, 0x6B, 0x6D,
        0x6E, 0x6F, 0x71, 0x7C, 0x81, 0x83, 0x84, 0x8B, 0x8E, 0x8F, 0x90, 0x91, 0x94, 0x99, 0x9B, 0x9C, 0x9D, 0xA1, 0xA5, 0xA6,
        0xA7, 0xA8, 0xA9, 0xAA, 0xC7, 0xC9, 0xCF, 0xD0};
    return memchr(T, type, sizeof T) != NULL;
}

enum { ARMOS = 0x53, LANMOLA = 0x54, MOLDORM = 0x09, HELMASAUR = 0x92, ARRGHUS = 0x8C, MOTHULA = 0x88, BLIND = 0xCE,
       KHOLDSTARE = 0xA2, KHOLDSTARE_SHELL = 0xA3, VITREOUS = 0xBD, TRINEXX = 0xCB, TRINEXX_FIRE = 0xCC, TRINEXX_ICE = 0xCD };

/* The boss a sprite type is or belongs to, 0 for none. Agahnim and Ganon are not here: beating them takes the player away */
static int z3_boss(int type)
{
    static const uint8_t T[] = {ARMOS, LANMOLA, MOLDORM, HELMASAUR, ARRGHUS, MOTHULA, BLIND, KHOLDSTARE, VITREOUS, TRINEXX};
    if (type == KHOLDSTARE_SHELL) return KHOLDSTARE;
    if (type == TRINEXX_ICE || type == TRINEXX_FIRE) return TRINEXX;
    return memchr(T, type, sizeof T) ? type : 0;
}

#define SPR_STATE 0xDD0
#define SPR_A 0xD90
#define SPR_HP 0xE50
#define BLIND_ID 0x10       /* Blind is made by the game, not by the room's list (0-15) */
#define KHOLDSTARE_ID 0x11  /* out of its shell it splits in three the game makes: beaten when the last one is */
#define BOSS_WAIT 600       /* frames: asked for again sooner, its explosion starts over */
#define ENEMY_WAIT 60
#define SPR_TYPE 0xE20
#define SPR_N 0xBC0
#define SPR_DAMAGE 0xCE2
#define SPR_HIT 0xEF0
#define ROOM_DEAD 0x1DF80   /* $7FDF80: a word a room, a bit per enemy of its list, kept while the room is remembered */

static int z3_playing(const uint8_t *w) { return (w[0x10] == 0x07 || w[0x10] == 0x09) && !w[0x11]; }

/* Slot k's enemy as the ROM's lists name it, -1 for one made by the game */
static int z3_id(const uint8_t *w, int k)
{
    if (w[SPR_TYPE + k] == KHOLDSTARE) return KHOLDSTARE_ID;
    if (w[0x1B]) return w[SPR_N + k] < 16 ? w[SPR_N + k] : -1;
    int n = rd16(w, SPR_N + 2 * k);
    return n < 0x1000 ? n : -1;
}

static int listed(const uint8_t *ids, int n, int id)
{
    for (int i = 0; i < n; i++) if (rd16(ids, 2 * i) == id) return 1;
    return 0;
}

static void add_dead(SmzLive *v, int id)
{
    for (int i = 0; i < v->ndead; i++) if (v->dead[i] == id) return;
    if (v->ndead < SMZ_DEAD_N) { v->dead[v->ndead++] = (uint16_t)id; v->dead_new = 1; }
}

static int z3_alive(const uint8_t *w, int type)
{
    for (int k = 0; k < 16; k++) if (w[SPR_TYPE + k] == type && w[SPR_STATE + k] >= 9) return 1;
    return 0;
}

static int go_to(SmzLive *v, int place, int list)
{
    if (v->place == place && v->list == list) return 0;
    v->place = place; v->list = list;
    v->ndead = v->dead_new = 0;
    memset(v->was_state, 0, sizeof v->was_state);
    memset(v->was_id, 0, sizeof v->was_id);
    memset(v->asked, 0, sizeof v->asked);
    v->was_kills = 0xFFFF;
    v->killing = 0;
    v->boss_done = 0;
    return 1;
}

/* A partner's fresh list for the place this player is in, NULL for none */
static const uint8_t *dead_here(const SmzLive *v, const SmzCoop *c, int s, uint32_t now)
{
    const uint8_t *m = v->in_dead[s];
    return s != c->seat && v->in_dead_at[s] && now - v->in_dead_at[s] < SMZ_DEAD_STALE_MS && m[SMZ_DEAD_GAME] == v->game
        && rd16(m, SMZ_DEAD_PLACE) == v->place && rd16(m, SMZ_DEAD_LIST) == v->list ? m : NULL;
}

static void z3_dead(SmzLive *v, const SmzCoop *c, uint8_t *w, uint32_t now)
{
    if (!z3_playing(w)) return;   /* between rooms the slots hold a mix of both */
    int in = w[0x1B] != 0, prog = w[0xF3C5];
    go_to(v, in ? 0x8000 | rd16(w, 0xA0) : w[0x8A], in ? 0 : prog < 2 ? 1 : prog < 3 ? 2 : 3);   /* outdoors the progress picks one of 3 lists */
    if (in) {
        int mask = rd16(w, ROOM_DEAD + 2 * (rd16(w, 0xA0) & 0x1FF));
        for (int i = 0; i < 16; i++) if (mask >> i & 1) add_dead(v, i);
    }
    for (int k = 0; k < 16; k++) {
        int st = w[SPR_STATE + k], was = v->was_state[k], type = w[SPR_TYPE + k], boss = z3_boss(type);
        if (was >= 9 && st && st < 8 && (st != 4 || boss) && (type != KHOLDSTARE || !z3_alive(w, type))) add_dead(v, v->was_id[k]);   /* an enemy that scrolls away goes to 0 */
        int id = st >= 9 && st <= 11 && (z3_enemy(type) || boss == type) ? z3_id(w, k) : -1;
        if (type == BLIND) id = in && st == 9 && !w[SPR_A + k] ? BLIND_ID : -1;   /* else a head of his or a laser */
        if (id >= 0 && type == 0x4A && w[0xDB0 + k] >= 2) id = -1;   /* the bomb guard's bomb */
        v->was_state[k] = (uint8_t)(id >= 0 ? st : 0);
        v->was_id[k] = (uint16_t)id;
        int parts = 0;   /* a boss's shell and heads go first and it waits for them, or the fight never ends */
        for (int j = 0; boss && j < 16; j++) {
            if (w[SPR_STATE + j] != 9 || z3_boss(w[SPR_TYPE + j]) != boss) continue;
            if (type != boss && w[SPR_TYPE + j] == boss) id = z3_id(w, j);
            if (type == boss && w[SPR_TYPE + j] != boss) parts = 1;
        }
        if (v->asked[k]) v->asked[k]--;
        if (boss && v->asked[k] == BOSS_WAIT - ENEMY_WAIT && w[SPR_HP + k] == v->asked_hp[k]) v->asked[k] = 0;   /* it took no notice */
        if (id < 0 || st < 9 || st == 10 || parts || v->asked[k]) continue;   /* 10: in Link's hands */
        for (int s = 0; s < 4; s++) {
            const uint8_t *m = dead_here(v, c, s, now);
            if (!m || !listed(m + SMZ_DEAD_IDS, m[SMZ_DEAD_COUNT], id)) continue;
            w[SPR_DAMAGE + k] = 0xFA;   /* the game's own damage routine runs when the timer is at $18 and kills it */
            w[SPR_HIT + k] = 0x18;
            v->asked[k] = boss ? BOSS_WAIT : ENEMY_WAIT;
            v->asked_hp[k] = w[SPR_HP + k];
            break;
        }
    }
}

/* ---- pots and other things lifted or hammered indoors ---- */
#define POT_KIND 0x500
#define POT_POS 0x540
#define POT_ASK 0x17AF2     /* $7F7AF2 the room, $7F7AF4 the mask: LivePots (live_open.asm) */
#define POT_SECRETS 0xDB67  /* $01:DB67: a pointer a room to (position, content) triplets, FFFF at the end */

static int pot_kind(const uint8_t *w, int i)
{
    int k = rd16(w, POT_KIND + 2 * i) & 0xF0F0;
    return k == 0x1010 || k == 0x2020 || k == 0x4040 ? k : 0;   /* a pot or a bush's size, a quarter of a big one, a peg */
}

/* The room's pots that hide a key, a switch or a hole */
static uint16_t pots_kept(const SmzLive *v, const uint8_t *w, int room)
{
    size_t bank = v->rom_len > 0x500000 ? 0x410000 : 0;   /* so that bank + a is $01:a */
    uint16_t kept = 0;
    if (room >= 320 || bank + 0x10000 > v->rom_len) return 0xFFFF;
    const uint8_t *b = v->rom + bank;
    for (int a = rd16(b, POT_SECRETS + 2 * room); a >= 0x8000 && a < 0xFFFD && rd16(b, a) != 0xFFFF; a += 3) {
        if (b[a + 2] != 0x08 && b[a + 2] < 0x80) continue;
        for (int i = 0; i < 16; i++) {
            if ((rd16(w, POT_POS + 2 * i) & 0x3FFF) != (rd16(b, a) & 0x3FFF) || !pot_kind(w, i)) continue;
            kept |= (uint16_t)((pot_kind(w, i) == 0x2020 ? 0xF : 1) << i);
        }
    }
    return kept;
}

static void z3_pots(SmzLive *v, const SmzCoop *c, uint8_t *w, uint32_t now)
{
    if (!z3_playing(w)) return;
    int room = w[0x1B] ? rd16(w, 0xA0) : -1, n = rd16(w, 0x478) / 2;
    uint16_t here = 0, want = 0;
    for (int i = 0; room >= 0 && i < 16 && i < n; i++)
        if (pot_kind(w, i) && w[0x12000 + (rd16(w, POT_POS + 2 * i) & 0x3FFF) / 2] == (0x70 | i)) here |= (uint16_t)(1 << i);
    if (room != v->pots_room) {
        v->pots_room = room; v->pots_gone = 0; v->pots_new = 0; v->pots_here = here;
        v->pots_kept = room < 0 ? 0 : pots_kept(v, w, room);
        wr16(w, POT_ASK + 2, 0);
    }
    if (room < 0) return;
    uint16_t gone = (uint16_t)((v->pots_gone | (v->pots_here & ~here)) & ~here & ~v->pots_kept);
    if (gone != v->pots_gone) { v->pots_gone = gone; v->pots_new = 1; }
    v->pots_here = here;
    for (int s = 0; s < 4; s++)
        if (s != c->seat && v->in_pots_at[s] && now - v->in_pots_at[s] < SMZ_DEAD_STALE_MS && rd16(v->in_pots[s], SMZ_POTS_ROOM) == room)
            want |= (uint16_t)rd16(v->in_pots[s], SMZ_POTS_MASK);
    want &= here & ~v->pots_kept;
    if (want) { wr16(w, POT_ASK, room); wr16(w, POT_ASK + 2, want); }
}

#define EN(s) (0xF78 + 0x40 * (s))
enum { EN_PROPS = 0x0E, EN_EXTRA = 0x10, EN_AI = 0x12, EN_FLASH = 0x24, EN_FROZEN = 0x26, EN_INVINCIBLE = 0x28 };

/* Super Metroid's enemies that do not die for others: bosses, scenery, animals, those of several parts (the header says
 * how many at +$14) and those with a death of their own (the Fireflea's darkens the room) */
static int sm_enemy(const SmzLive *v, int id)
{
    static const uint16_t NO[] = {
        0xCF3F, 0xCF7F, 0xD07F, 0xD0BF, 0xD23F, 0xD2BF, 0xD2FF, 0xD33F, 0xD37F, 0xD3FF, 0xD43F, 0xD47F, 0xD4BF, 0xD4FF, 0xD53F,
        0xD57F, 0xD5BF, 0xD5FF, 0xD6BF, 0xD73F, 0xD7FF, 0xD83F, 0xDAFF, 0xDB3F, 0xDBFF, 0xDD7F, 0xDFFF, 0xE03F, 0xE07F, 0xE0BF, 0xE0FF,
        0xE1FF, 0xE23F, 0xE27F, 0xE5BF, 0xE5FF, 0xE63F, 0xE6BF, 0xE6FF, 0xE73F, 0xE7BF, 0xE7FF, 0xE83F, 0xE8BF, 0xE8FF, 0xE93F,
        0xEA3F, 0xEA7F, 0xEABF, 0xEB3F, 0xEBBF, 0xF07F, 0xF0BF, 0xF0FF, 0xF213, 0xF293, 0xF2D3, 0xF313, 0xF593};
    static const uint16_t NO_RANGE[][2] = {   /* Kraid to Mother Brain, the statues and the corpses */
        {0xDDBF, 0xDDFF}, {0xDE3F, 0xDF7F}, {0xE13F, 0xE1BF}, {0xE2BF, 0xE57F}, {0xEC3F, 0xEFBF}, {0xEFFF, 0xF03F}};
    if (id < 0xCEBF || id > 0xF7D3) return 0;
    for (unsigned i = 0; i < sizeof NO / sizeof NO[0]; i++) if (NO[i] == id) return 0;
    for (unsigned i = 0; i < sizeof NO_RANGE / sizeof NO_RANGE[0]; i++) if (id >= NO_RANGE[i][0] && id <= NO_RANGE[i][1]) return 0;
    const uint8_t *h = sm_at(v, 0xA00000u | (uint32_t)id, 0x40);
    return h && rd16(h, 0x14) <= 1;
}

/* A respawning enemy ($4000) goes in the list as BACK | deaths so far << 8 | slot: each new count is one more death */
#define BACK 0x8000
#define BACK_NONE 0xFF
#define SM_RESPAWNING 0xDAFF   /* what holds the slot until the enemy is back */
#define SM_MOTHER_BRAIN 0xDD58
#define SM_RINKA 0xD23F
#define SM_GAMET 0xF213

static int sm_back(const SmzLive *v, int id)
{
    if (id == SM_RINKA) return v->place != SM_MOTHER_BRAIN;   /* there they are part of the fight */
    return id == SM_GAMET || sm_enemy(v, id);
}

static int back_count(const uint8_t *m, int slot)
{
    for (int i = 0; m && i < m[SMZ_DEAD_COUNT]; i++) {
        int id = rd16(m + SMZ_DEAD_IDS, 2 * i);
        if (id & BACK && (id & 0x1F) == slot) return id >> 8 & 0x7F;
    }
    return BACK_NONE;
}

static void add_back(SmzLive *v, int slot)
{
    int i = 0, n = v->back_n[slot] = (uint8_t)((v->back_n[slot] + 1) & 0x7F);
    while (i < v->ndead && !(v->dead[i] & BACK && (v->dead[i] & 0x1F) == slot)) i++;
    if (i >= SMZ_DEAD_N) return;
    if (i == v->ndead) v->ndead++;
    v->dead[i] = (uint16_t)(BACK | n << 8 | slot); v->dead_new = 1;
}

/* ---- Super Metroid's bosses ---- */
/* A boss (always slot 0) dies when its own code sees no health at the next hit: these write what that code writes, so its
 * own death runs whole. Mother Brain ends the game: each player beats their own. */
enum { KRAID = 0xE2BF, PHANTOON = 0xE4BF, DRAYGON = 0xDE3F, RIDLEY = 0xE17F, SPORE_SPAWN = 0xDF3F, BOTWOON = 0xF293,
       BOMB_TORIZO = 0xEEFF, GOLDEN_TORIZO = 0xEF7F, CROCOMIRE = 0xDDBF };
#define SM_BOSS 0x4000
#define B_PROPS 0xF86
#define B_HP 0xF8C
#define B_LIST 0xF92         /* instruction list, and its timer at +2 */
#define B_AI 0xFA8
#define FN_LET_GO 0xC8C5   /* the grapple beam lets go */
#define KRAID_DYING 0xC360   /* his functions from here on are the death's and the entrance's */

static void or16(uint8_t *w, int a, int v) { wr16(w, a, rd16(w, a) | v); }
static void run_list(uint8_t *w, int list) { wr16(w, B_LIST, list); wr16(w, B_LIST + 2, 1); }

static void spore_spawn_dies(const SmzLive *v, uint8_t *w)
{
    enum { PLM = 0xB78F, PLM_X = 0x07, PLM_Y = 0x1E };   /* opens the ceiling */
    const uint8_t *plm = sm_at(v, 0x840000u | PLM, 4), *pal = sm_at(v, 0xA5E379, 32);
    int at = 0x4E;
    while (at >= 0 && rd16(w, 0x1C37 + at)) at -= 2;
    if (!plm || !pal || at < 0) return;
    wr16(w, 0x781C, 0);
    wr16(w, 0xFA0, 0); wr16(w, 0xF9C, 0); wr16(w, 0xF8A, 0);
    or16(w, B_PROPS, 0x0400);
    memset(w + 0x1997, 0, 28);   /* its spores */
    run_list(w, 0xE77D);
    or16(w, 0xD828 + (rd16(w, 0x79F) & 7), 2);
    wr16(w, 0x7E9, 0);
    wr16(w, 0x1C87 + at, 2 * (PLM_Y * w[0x7A5] + PLM_X));
    wr16(w, 0x1C37 + at, PLM); wr16(w, 0x1D27 + at, rd16(plm, 2)); wr16(w, 0x1CD7 + at, 0x8469);
    wr16(w, 0x1DC7 + at, 0); wr16(w, 0x1D77 + at, 0); wr16(w, 0xDF0C + at, 0); wr16(w, 0xDE1C + at, 1);
    memcpy(w + 0xC120, pal, 32);
    wr16(w, B_HP, 0);
}

static void phantoon_dies(uint8_t *w)
{
    int f = rd16(w, 0xFB2);
    wr16(w, 0x1036, 1);
    or16(w, B_PROPS, 0x0400);
    wr16(w, 0xFB2, f == 0xD678 || f == 0xD6B9 ? 0xD92E : 0xD948);
    wr16(w, 0xFEC, 0); wr16(w, 0xFF2, 0);
    wr16(w, 0xFD2, 0xCCBF); wr16(w, 0xFD4, 1);   /* the eye */
    for (int i = 0; i < 0x200; i += 2) wr16(w, 0x9100 + i, rd16(w, 0xB5));
    or16(w, 0x1988, 0x4000);
    wr16(w, 0x1076, 1);
    wr16(w, B_HP, 0);
}

static int draygon_dies(uint8_t *w)
{
    int pose = w[0xA1C], right = rd16(w, 0x8000), held = (pose >= 0xBA && pose <= 0xBE) || (pose >= 0xEC && pose <= 0xF0);
    if (!held) {   /* holding Samus, he looks at his health at the end and lets her go */
        if (rd16(w, EN(0) + 2) >= 0x200 || rd16(w, EN(0) + 6) >= 0x200) return 0;
        wr16(w, 0xD32, FN_LET_GO);
        run_list(w, right ? 0x9C5A : 0x9867);
        wr16(w, 0xFD2, right ? 0x9D1C : 0x997A); wr16(w, 0xFD4, 1);   /* the eye */
        wr16(w, 0xFE8, 0x804B);
        wr16(w, B_AI, 0x9185);
    }
    wr16(w, B_HP, 0);
    return 1;
}

/* 1 once the boss has been told to die, 0 while it cannot be hit yet (asleep, out of sight, coming in) */
static int sm_boss_dies(const SmzLive *v, uint8_t *w, int id)
{
    int hidden = rd16(w, B_PROPS) & 0x0500;
    switch (id) {
    case CROCOMIRE:   /* no health: he is walked back until the bridge gives way ($0600-$0630) and his fall begins */
        if (rd16(w, B_AI)) return 1;
        if (rd16(w, EN(0) + 2) < 0x640) wr16(w, EN(0) + 2, rd16(w, EN(0) + 2) + 2);
        return 0;
    case RIDLEY: wr16(w, B_HP, 0); return 1;   /* he looks at it every frame */
    case DRAYGON: return draygon_dies(w);
    case KRAID:
        if (rd16(w, B_AI) < 0x8000 || rd16(w, B_AI) >= KRAID_DYING) return 0;
        wr16(w, B_AI, KRAID_DYING);   /* the health stays: with none he would grow first, and never die */
        wr16(w, 0x780A, 0);
        for (int k = 0; k < 6; k++) or16(w, B_PROPS + 0x40 * k, 0x0400);
        return 1;
    case BOMB_TORIZO: case GOLDEN_TORIZO:
        if (hidden) return 0;
        if (id == BOMB_TORIZO) wr16(w, 0xFB0, 0xC6AB);
        run_list(w, 0xB1C8);
        or16(w, 0xFB6, 0xC000);
        or16(w, B_PROPS, 0x0400);
        wr16(w, B_HP, 0);
        return 1;
    case BOTWOON:
        if (hidden) return 0;
        wr16(w, 0x801E, 1);
        or16(w, B_PROPS, 0x0400);
        wr16(w, B_HP, 0);
        return 1;
    case PHANTOON: if (hidden) return 0; phantoon_dies(w); return 1;
    case SPORE_SPAWN: if (hidden) return 0; spore_spawn_dies(v, w); return 1;
    }
    return 0;
}

static void sm_boss(SmzLive *v, const SmzCoop *c, uint8_t *w, uint32_t now)
{
    static const uint16_t T[] = {KRAID, PHANTOON, DRAYGON, RIDLEY, SPORE_SPAWN, BOTWOON, BOMB_TORIZO, GOLDEN_TORIZO, CROCOMIRE};
    int id = rd16(w, EN(0)), known = 0;
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) known |= T[i] == id;
    if (!known) return;
    if (id == CROCOMIRE ? rd16(w, B_AI) != 0 : !rd16(w, B_HP)) { add_dead(v, SM_BOSS); return; }
    for (int s = 0; s < 4 && !v->boss_done; s++) {
        const uint8_t *m = dead_here(v, c, s, now);
        if (!m || !listed(m + SMZ_DEAD_IDS, m[SMZ_DEAD_COUNT], SM_BOSS)) continue;
        v->boss_done = sm_boss_dies(v, w, id);
        break;
    }
}

static void sm_dead(SmzLive *v, const SmzCoop *c, uint8_t *w, uint32_t now)
{
    int list = rd16(w, 0x7CF), kills = rd16(w, 0xE50);
    if (go_to(v, rd16(w, 0x79B), list)) { v->came_in = now; memset(v->back_seen, BACK_NONE, sizeof v->back_seen); }
    sm_boss(v, c, w, now);
    const uint8_t *room = sm_at(v, 0xA10000u | (uint32_t)list, 32 * 16);   /* the room's enemies, 16 bytes each, in slot order */
    if (!room) return;
    int counted = v->was_kills != 0xFFFF && kills > v->was_kills;
    v->was_kills = kills;
    for (int k = 0; k < 32; k++) {
        if (rd16(room, 16 * k) == 0xFFFF) { memset(v->was_id + k, 0, sizeof v->was_id[0] * (size_t)(32 - k)); break; }
        uint8_t *e = w + EN(k);
        int id = rd16(e, 0), props = rd16(e, EN_PROPS), was = v->was_id[k];
        if (was && !id && counted) add_dead(v, k);
        if (was && id == SM_RESPAWNING && counted && !(v->killing >> k & 1)) add_back(v, k);   /* one asked for is the partner's */
        int back = props & 0x4000, ours = id == rd16(room, 16 * k) && (back ? sm_back(v, id) : sm_enemy(v, id));
        v->was_id[k] = (uint16_t)(ours ? id : 0);
        if (!ours) { v->killing &= ~(1u << k); continue; }
        for (int s = 0; s < 4; s++) {
            const uint8_t *m = dead_here(v, c, s, now);
            if (!back && m && listed(m + SMZ_DEAD_IDS, m[SMZ_DEAD_COUNT], k)) v->killing |= 1u << k;
            int n = back ? back_count(m, k) : BACK_NONE;
            if (n == BACK_NONE || n == v->back_seen[s][k]) continue;
            v->back_seen[s][k] = (uint8_t)n;
            /* not for one still hidden in its pipe, nor for the deaths from before this player came in */
            if (!(props & 0x0500) && now - v->came_in > SMZ_DEAD_STALE_MS) v->killing |= 1u << k;
        }
        if (!(v->killing >> k & 1)) continue;   /* once begun it goes on to the end, or the enemy would stay paralysed */
        /* what $A0:90C6 looks for before it runs the death: paralysed, with the flash about to end */
        wr16(e, EN_AI, 0); wr16(e, EN_INVINCIBLE, 0); wr16(e, EN_FLASH, 1);
        wr16(e, EN_EXTRA, rd16(e, EN_EXTRA) | 1);
        wr16(e, EN_PROPS, props | 0x0800);   /* also off the screen */
    }
}

/* ---- Samus, as this player's game drew her ---- */
#define SAMUS_COLOURS 0xC180

static int cam_x(const uint8_t *w) { return rd16(w, 0x911); }
static int cam_y(const uint8_t *w) { return rd16(w, 0x915); }

#define GUN_TILE 0xDF
#define FN_NO_GRAPPLE 0xC4F0

/* The tiles the game asks V-blank for ($D0, 7 bytes each: size, source, VRAM word): the cannon's and the grapple beam's */
static void vram_queue(SmzLive *v, const uint8_t *w)
{
    int tail = rd16(w, 0x330), end = tail && tail < 0xF0 ? 0xD0 + tail : 0x1C0;   /* past the tail: an older frame's, until the NMI ends the list */
    for (int i = 0xD0; i < end && rd16(w, i); i += 7) {
        int to = rd16(w, i + 5);
        uint32_t from = rd24(w + i + 2);
        if (to == 0x6DF0) v->gun = from;
        else if (to == 0x6200 && rd16(w, i) == 0x20) v->tip = from;
        else if (to == 0x6210 && rd16(w, i) == 0x80) v->rope = from;
    }
}

static void fx_mine(SmzLive *v, const uint8_t *w)
{
    uint8_t *m = v->fx;
    memset(m, 0, sizeof v->fx);
    m[0] = SMZ_FAST_FX;
    wr16(m, SMZ_FX_ROOM, rd16(w, 0x79B));
    for (int e = 0; e < 128 && rd16(w, 0xD32) != FN_NO_GRAPPLE && v->rope; e++) {   /* how it is turned, from what the game drew */
        const uint8_t *o = w + 0x370 + 4 * e;
        if (o[1] >= 0xE0 || (o[3] & 0x0F) != 0x0A || o[2] < 0x20 || o[2] > 0x24) continue;
        m[SMZ_FX_ATTR + (o[2] == 0x20)] = o[3];
        m[SMZ_FX_ON] |= 1;
    }
    if (m[SMZ_FX_ON]) {
        wr16(m, SMZ_FX_BEAM, rd16(w, 0xD1A)); wr16(m, SMZ_FX_BEAM + 2, rd16(w, 0xD1C));
        wr16(m, SMZ_FX_BEAM + 4, rd16(w, 0xD08)); wr16(m, SMZ_FX_BEAM + 6, rd16(w, 0xD0C));
        wr24(m + SMZ_FX_TIP, v->tip); wr24(m + SMZ_FX_ROPE, v->rope);
    }
    if (rd16(w, 0x592) & 0x8000 && w[0xCEB]) {
        m[SMZ_FX_ON] |= 2;
        wr16(m, SMZ_FX_BLAST, rd16(w, 0xCE2)); wr16(m, SMZ_FX_BLAST + 2, rd16(w, 0xCE4));
        m[SMZ_FX_RADIUS] = w[0xCEB];
        wr16(m, SMZ_FX_COLOUR, (w[0x74] & 31) | (w[0x75] & 31) << 5 | (w[0x76] & 31) << 10);
    }
}

static void samus_mine(SmzLive *v, const uint8_t *w)
{
    vram_queue(v, w);
    fx_mine(v, w);
    uint8_t *m = v->samus;
    int x = rd16(w, 0xAF6), y = rd16(w, 0xAFA), n = 0;
    m[0] = SMZ_FAST_SAMUS;
    wr16(m, SMZ_SAMUS_X, x); wr16(m, SMZ_SAMUS_Y, y); wr16(m, SMZ_SAMUS_ROOM, rd16(w, 0x79B));
    m[SMZ_SAMUS_SHOWN] = 1;
    wr16(m, SMZ_SAMUS_SKIN, (int)(v->skin & 0xFFFF)); wr16(m, SMZ_SAMUS_SKIN + 2, (int)(v->skin >> 16));
    for (int i = 0; i < 2; i++) {   /* the upper and the lower body's tiles */
        const uint8_t *t = sm_at(v, 0x920000u | (uint32_t)rd16(w, 0x71F + 2 * i), 7);
        uint8_t *g = m + SMZ_SAMUS_SRC + 5 * i;
        memset(g, 0, 5);
        if (!t) continue;
        memcpy(g, t, 3);
        g[3] = (uint8_t)(rd16(t, 3) / 32 > 16 ? 16 : rd16(t, 3) / 32);
        g[4] = (uint8_t)(rd16(t, 5) / 32 > 16 ? 16 : rd16(t, 5) / 32);
    }
    wr24(m + SMZ_SAMUS_GUN, v->gun);
    int sx = x - cam_x(w), sy = y - cam_y(w);
    for (int e = 0; e < 128 && n < SMZ_SAMUS_N; e++) {
        const uint8_t *o = w + 0x370 + 4 * e;
        int hi = w[0x570 + e / 4] >> (e % 4 * 2) & 3;
        if (o[1] >= 0xE0 && o[1] < 0xF1) continue;                 /* off the screen */
        if ((o[2] >= 0x20 && o[2] != GUN_TILE) || (o[3] & 0x0F) != 0x08) continue;   /* only hers: her tiles, table 0, palette 4 */
        int ex = o[0] - (hi & 1 ? 256 : 0), ey = o[1] >= 0xF1 ? o[1] - 256 : o[1], dx = ex - sx, dy = ey - sy;
        if (dx < -128 || dx > 127 || dy < -128 || dy > 127) continue;
        uint8_t *g = m + SMZ_SAMUS_ENTRIES + 4 * n++;
        g[0] = (uint8_t)dx; g[1] = (uint8_t)dy; g[2] = o[2];
        g[3] = (uint8_t)((hi >> 1 & 1) | (o[3] >> 4 & 3) << 1 | (o[3] & 0xC0));
    }
    m[SMZ_SAMUS_COUNT] = (uint8_t)n;
    v->samus_len = SMZ_SAMUS_ENTRIES + 4 * n;
    if (memcmp(v->colours + 1, w + SAMUS_COLOURS, 32)) { v->colours[0] = SMZ_FAST_COLOURS; memcpy(v->colours + 1, w + SAMUS_COLOURS, 32); v->colours_new = 1; }

    uint8_t *q = v->shots;
    n = 0;
    q[0] = SMZ_FAST_SHOTS;
    wr16(q, SMZ_SHOTS_ROOM, rd16(w, 0x79B));
    for (int i = 0; i < 20; i += 2) {
        int map = rd16(w, 0xCB8 + i);
        if (!rd16(w, 0xC18 + i) || map < 0x8000) continue;
        uint8_t *g = q + SMZ_SHOTS_LIST + 6 * n++;
        wr16(g, 0, rd16(w, 0xB64 + i)); wr16(g, 2, rd16(w, 0xB78 + i)); wr16(g, 4, map);
    }
    q[SMZ_SHOTS_COUNT] = (uint8_t)n;
    v->shots_len = SMZ_SHOTS_LIST + 6 * n;
}

/* The file goes on: play, pauses, doors and messages, not the title, a load, a death or a quit */
static int in_file(const uint8_t *w, int game)
{
    int m = game == 2 ? rd16(w, 0x998) : w[0x10];
    return game == 2 ? m >= 8 && m <= 0x12 : m >= 6 && m != 0x12 && m != 0x14 && m != 0x17;
}

void smz_live_frame(SmzLive *v, const SmzCoop *c, uint8_t *w, const uint8_t *seen, size_t wl, const uint8_t *s, size_t sl, uint32_t now)
{
    v->samus_len = v->shots_len = v->link_len = v->fx[0] = 0;
    if (!v->rom || wl < 0x20000) return;
    smz3_game g = smz3_current_game(s, sl);
    int game = g == SMZ3_GAME_ZELDA ? 1 : g == SMZ3_GAME_METROID ? 2 : 0;
    if (game != v->game) { v->game = game; v->place = v->pots_room = -1; v->ndead = 0; v->have_cam = 0; v->nqueue = 0; }
    if (!in_file(w, game)) { v->place = v->pots_room = -1; v->ndead = 0; }   /* a death or a load brings the enemies back */
    if (game == 1) {
        if (!c->share_none) { z3_dead(v, c, w, now); z3_pots(v, c, w, now); }
        if (!smz_coop_z3_live(c)) v->link_len = smz_pose_mine(seen, wl, v->link);
    } else if (game == 2) {
        memcpy(v->cam[1], v->cam[0], sizeof v->cam[0]);
        v->cam[0][0] = cam_x(seen); v->cam[0][1] = cam_y(seen);
        if (!v->have_cam) memcpy(v->cam[1], v->cam[0], sizeof v->cam[0]);
        v->have_cam = 1;
        if (rd16(w, 0x998) != 8) return;   /* only in play: not in doors, menus, or dying */
        if (!c->share_none) sm_dead(v, c, w, now);
        if (rd16(seen, 0x998) == 8) samus_mine(v, seen);
    }
}

/* ---- the channel ---- */
enum { STEP_BODY = 1, STEP_SHOTS = 2, STEP_COLOURS = 4, STEP_FX = 8 };

static int tiles_out(SmzLive *v, uint8_t *out)
{
    int n = 0;
    while (v->nqueue && n < SMZ_TILES_N) {
        uint32_t src = v->queue[--v->nqueue];
        const uint8_t *t = samus_bank(v, src) ? sm_at(v, src, 32) : NULL;
        if (!t) continue;
        wr24(out + 2 + 35 * n, src);
        memcpy(out + 5 + 35 * n++, t, 32);
    }
    out[0] = SMZ_FAST_TILES; out[1] = (uint8_t)n;
    return n ? 2 + 35 * n : 0;
}

static int next_out(SmzLive *v, const SmzCoop *c, uint8_t *out, uint32_t now)
{
    if (!v->rom || !v->game) return 0;
    if (v->place >= 0 && v->ndead && !c->share_none && now - v->dead_sent >= (v->dead_new ? SMZ_POSE_MS : SMZ_DEAD_MS)) {
        v->dead_sent = now; v->dead_new = 0;
        out[0] = SMZ_FAST_DEAD; out[SMZ_DEAD_GAME] = (uint8_t)v->game;
        wr16(out, SMZ_DEAD_PLACE, v->place); wr16(out, SMZ_DEAD_LIST, v->list);
        out[SMZ_DEAD_COUNT] = (uint8_t)v->ndead;
        for (int i = 0; i < v->ndead; i++) wr16(out, SMZ_DEAD_IDS + 2 * i, v->dead[i]);
        return SMZ_DEAD_IDS + 2 * v->ndead;
    }
    if (v->pots_room >= 0 && v->pots_gone && !c->share_none && now - v->pots_sent >= (v->pots_new ? SMZ_POSE_MS : SMZ_DEAD_MS)) {
        v->pots_sent = now; v->pots_new = 0;
        out[0] = SMZ_FAST_POTS; wr16(out, SMZ_POTS_ROOM, v->pots_room); wr16(out, SMZ_POTS_MASK, v->pots_gone);
        return SMZ_POTS_LEN;
    }
    if (now - v->sent >= SMZ_POSE_MS) { v->sent = now; v->step = STEP_BODY | STEP_SHOTS | STEP_COLOURS | STEP_FX; }
    if (v->step & STEP_BODY) {
        v->step &= ~STEP_BODY;
        int n = v->game == 2 ? v->samus_len : v->link_len;
        if (n) { memcpy(out, v->game == 2 ? v->samus : v->link, (size_t)n); return n; }
    }
    if (v->step & STEP_SHOTS) {
        v->step &= ~STEP_SHOTS;
        int some = v->shots_len > SMZ_SHOTS_LIST;
        if (v->shots_len && (some || v->shots_had)) { v->shots_had = some; memcpy(out, v->shots, (size_t)v->shots_len); return v->shots_len; }
    }
    if (v->step & STEP_FX) {
        v->step &= ~STEP_FX;
        int some = v->fx[0] && v->fx[SMZ_FX_ON];
        if (v->fx[0] && (some || v->fx_had)) { v->fx_had = some; memcpy(out, v->fx, SMZ_FX_LEN); return SMZ_FX_LEN; }
    }
    if (v->step & STEP_COLOURS) {
        v->step &= ~STEP_COLOURS;
        if (v->samus_len && (v->colours_new || now - v->colours_sent >= 1000)) {
            v->colours_new = 0; v->colours_sent = now;
            memcpy(out, v->colours, sizeof v->colours);
            return sizeof v->colours;
        }
    }
    if (v->nqueue && v->game == 2 && v->load < 10000) {   /* what the others leave of the relay's 120 a second, past which it drops them */
        int n = tiles_out(v, out);
        if (n) return n;
    }
    if (now - v->want_sent >= 2 * SMZ_POSE_MS)
        for (int s = 0; s < 4; s++) {
            if (!v->nwant[s]) continue;
            v->want_sent = now;
            out[0] = SMZ_FAST_WANT; out[1] = (uint8_t)s; out[2] = (uint8_t)v->nwant[s];
            for (int i = 0; i < v->nwant[s]; i++) wr24(out + 3 + 3 * i, v->want[s][i]);
            int n = 3 + 3 * v->nwant[s];
            v->nwant[s] = 0;
            return n;
        }
    return 0;
}

int smz_live_out(SmzLive *v, const SmzCoop *c, uint8_t out[SMZ_FAST_MAX], uint32_t now)
{
    uint32_t ms = now - v->load_at;
    v->load_at = now;
    v->load -= ms > 1000 ? v->load : (int)ms * SMZ_TILES_HZ;
    if (v->load < 0) v->load = 0;
    int n = next_out(v, c, out, now);
    if (n) v->load += 1000;
    return n;
}

static SmzTile *tile_slot(SmzLive *v, int s, uint32_t src) { return v->tiles[s] + (src >> 5 ^ src >> 16) % SMZ_TILE_SLOTS; }

static int samus_in(SmzLive *v, int s, const uint8_t *m, int n, uint32_t now)
{
    if (n < SMZ_SAMUS_ENTRIES || m[SMZ_SAMUS_COUNT] > SMZ_SAMUS_N || n < SMZ_SAMUS_ENTRIES + 4 * m[SMZ_SAMUS_COUNT]) return 1;
    const uint8_t *was = v->of[s];
    int x = rd16(m, SMZ_SAMUS_X), y = rd16(m, SMZ_SAMUS_Y), dx = x - rd16(was, SMZ_SAMUS_X), dy = y - rd16(was, SMZ_SAMUS_Y);
    int glide = v->at[s] && rd16(was, SMZ_SAMUS_ROOM) == rd16(m, SMZ_SAMUS_ROOM) && dx > -128 && dx < 128 && dy > -128 && dy < 128;
    v->px[s] = glide ? rd16(was, SMZ_SAMUS_X) : x; v->py[s] = glide ? rd16(was, SMZ_SAMUS_Y) : y;
    v->pat[s] = v->at[s];
    memcpy(v->of[s], m, (size_t)(SMZ_SAMUS_ENTRIES + 4 * m[SMZ_SAMUS_COUNT]));
    v->at[s] = now ? now : 1;
    return 1;
}

int smz_live_in(SmzLive *v, const SmzCoop *c, const uint8_t *in, int len, uint32_t now)
{
    if (len < 3 || len > SMZ_FAST_MAX + 1 || in[0] >= 4 || in[1] < SMZ_FAST_DEAD || in[1] > SMZ_FAST_POTS) return 0;
    int s = in[0], n = len - 1;
    const uint8_t *m = in + 1;
    if (!v->rom || (m[0] >= SMZ_FAST_WANT && m[0] <= SMZ_FAST_FX && !v->skin)) return 1;   /* A Link to the Past alone has no Samus to send */
    switch (m[0]) {
    case SMZ_FAST_DEAD:
        if (n >= SMZ_DEAD_IDS && m[SMZ_DEAD_COUNT] <= SMZ_DEAD_N && n >= SMZ_DEAD_IDS + 2 * m[SMZ_DEAD_COUNT]) { memcpy(v->in_dead[s], m, (size_t)n); v->in_dead_at[s] = now ? now : 1; }
        break;
    case SMZ_FAST_POTS:
        if (n >= SMZ_POTS_LEN) { memcpy(v->in_pots[s], m, SMZ_POTS_LEN); v->in_pots_at[s] = now ? now : 1; }
        break;
    case SMZ_FAST_SAMUS: return samus_in(v, s, m, n, now);
    case SMZ_FAST_COLOURS:
        if (n >= 33) { for (int i = 0; i < 16; i++) v->in_colours[s][i] = (uint16_t)rd16(m, 1 + 2 * i); v->colours_at[s] = now ? now : 1; }
        break;
    case SMZ_FAST_SHOTS:
        if (n >= SMZ_SHOTS_LIST && m[SMZ_SHOTS_COUNT] <= SMZ_SHOTS_N && n >= SMZ_SHOTS_LIST + 6 * m[SMZ_SHOTS_COUNT]) { memcpy(v->in_shots[s], m, (size_t)n); v->shots_at[s] = now ? now : 1; }
        break;
    case SMZ_FAST_FX:
        if (n < SMZ_FX_LEN) break;
        v->was_radius[s] = m[SMZ_FX_RADIUS] > v->in_fx[s][SMZ_FX_RADIUS] ? v->in_fx[s][SMZ_FX_RADIUS] : m[SMZ_FX_RADIUS];
        memcpy(v->in_fx[s], m, SMZ_FX_LEN);
        v->fx_at[s] = now ? now : 1;
        break;
    case SMZ_FAST_WANT:
        if (n >= 3 && m[1] == c->seat && m[2] <= SMZ_WANT_N && n >= 3 + 3 * m[2])
            for (int i = 0; i < m[2] && v->nqueue < SMZ_TILE_QUEUE; i++) {
                uint32_t src = rd24(m + 3 + 3 * i);
                int had = 0;
                for (int k = 0; k < v->nqueue; k++) had |= v->queue[k] == src;
                if (!had && samus_bank(v, src)) v->queue[v->nqueue++] = src;
            }
        break;
    case SMZ_FAST_TILES:
        if (!v->tiles[s] || n < 2 || m[1] > SMZ_TILES_N || n < 2 + 35 * m[1]) break;
        for (int i = 0; i < m[1]; i++) {
            uint32_t src = rd24(m + 2 + 35 * i);
            SmzTile *t = tile_slot(v, s, src);
            t->src = src;
            memcpy(t->px, m + 5 + 35 * i, 32);
        }
        break;
    }
    return 1;
}

/* ---- drawing ---- */
/* The source of tile ch (0-$1F) of a partner's Samus, 0 for one her game did not load this frame. The lower body goes in
 * last (dma.asm swaps the two), so it covers what the upper one put there. */
static uint32_t tile_src(const uint8_t *p, int ch)
{
    if (ch == GUN_TILE) return rd24(p + SMZ_SAMUS_GUN);
    int row = ch >> 4, col = ch & 15;
    if (ch > 0x1F) return 0;
    const uint8_t *up = p + SMZ_SAMUS_SRC, *lo = up + 5;
    if (col >= 8 && col - 8 < lo[3 + row]) return rd24(lo) + 32u * (uint32_t)((row ? lo[3] : 0) + col - 8);
    if (col < up[3 + row]) return rd24(up) + 32u * (uint32_t)((row ? up[3] : 0) + col);
    return 0;
}

/* Whether partner s's tiles are kept apart from this ROM's: a skin of their own */
static int own_skin(SmzLive *v, int s, uint32_t skin)
{
    if (skin == v->skin || (!v->tiles[s] && !(v->tiles[s] = calloc(SMZ_TILE_SLOTS, sizeof(SmzTile))))) return 0;
    if (v->tiles_of[s] != skin) { memset(v->tiles[s], 0, SMZ_TILE_SLOTS * sizeof(SmzTile)); v->tiles_of[s] = skin; v->whole[s][0] = 0; }
    return 1;
}

/* Partner s's own tile, NULL (and asked for) while it is not here */
static const uint8_t *own_tile(SmzLive *v, int s, uint32_t src)
{
    SmzTile *t = tile_slot(v, s, src);
    if (t->src == src) return t->px;
    int had = 0;
    for (int i = 0; i < v->nwant[s]; i++) had |= v->want[s][i] == src;
    if (!had && v->nwant[s] < SMZ_WANT_N) v->want[s][v->nwant[s]++] = src;
    return NULL;
}

static uint32_t part_src(const uint8_t *p, const uint8_t *g, int k) { return tile_src(p, g[2] == GUN_TILE ? GUN_TILE : (g[2] + (k & 1) + (k >> 1) * 16) & 0x1F); }

/* Pose p can be drawn whole in partner s's own tiles; asks for the ones missing */
static int pose_whole(SmzLive *v, int s, const uint8_t *p)
{
    int whole = 1;
    for (int e = 0; e < p[SMZ_SAMUS_COUNT]; e++) {
        const uint8_t *g = p + SMZ_SAMUS_ENTRIES + 4 * e;
        for (int k = 0; k < (g[3] & 1 ? 4 : 1); k++) {
            uint32_t src = part_src(p, g, k);
            if (src && samus_bank(v, src) && !own_tile(v, s, src)) whole = 0;
        }
    }
    return whole;
}

#define HUD_LINES 31   /* the top of the screen, where the game shows no sprites */

static void clip_hud(SmzPiece *pc)
{
    for (int y = 0; y < pc->h && pc->y + y < HUD_LINES; y++) memset(pc->px + 16 * y, 0, 16 * sizeof pc->px[0]);
}

static SmzPiece *piece(SmzPiece *out, int *made, int max, int x, int y, int size, int prio)
{
    if (*made >= max || x <= -size || x >= 256 || y + size <= HUD_LINES || y >= 224) return NULL;
    SmzPiece *pc = out + (*made)++;
    memset(pc, 0, sizeof *pc);
    pc->x = (int16_t)x; pc->y = (int16_t)y; pc->w = pc->h = (uint8_t)size; pc->prio = (uint8_t)prio;
    return pc;
}

static int isqrt(int n)
{
    int r = 0;
    for (int b = 1 << 14; b; b >>= 1) if ((r | b) * (r | b) <= n) r |= b;
    return r;
}

#define BEAM_COLOUR 0x7F91

/* A partner's grapple beam: a rope tile every 8 pixels from the cannon, the tip at its end */
static void beam_pieces(const SmzLive *v, const uint8_t *f, const int cam[2], const uint16_t *cgram, uint32_t now, SmzPiece *out, int *made, int max)
{
    int x = rd16(f, SMZ_FX_BEAM), y = rd16(f, SMZ_FX_BEAM + 2), dx = rd16(f, SMZ_FX_BEAM + 4) - x, dy = rd16(f, SMZ_FX_BEAM + 6) - y;
    if (dx < -256 || dx > 256 || dy < -256 || dy > 256) return;
    int len = isqrt(dx * dx + dy * dy), n = len / 8;
    uint16_t pal[16];   /* the game sets the beam's colour only in the shooter's palette */
    memcpy(pal, cgram + 128 + 5 * 16, sizeof pal);
    pal[15] = BEAM_COLOUR;
    for (int i = 0; i <= n; i++) {
        int tip = i == n, attr = f[SMZ_FX_ATTR + tip], at = tip ? len : 8 * i;
        const uint8_t *px = sm_at(v, rd24(f + (tip ? SMZ_FX_TIP : SMZ_FX_ROPE)) + (tip ? 0 : 32u * ((uint32_t)(n - i) + now / 64 & 3)), 32);
        SmzPiece *pc = px ? piece(out, made, max, x + (len ? dx * at / len : 0) - 4 - cam[0], y + (len ? dy * at / len : 0) - 4 - cam[1], 8, attr >> 4 & 3) : NULL;
        if (!pc) continue;
        smz_draw_tile(pc, 0, 0, px, pal, attr & 0x40, attr & 0x80, 8);
        clip_hud(pc);
    }
}

int smz_live_blasts(const SmzLive *v, const SmzCoop *c, const uint8_t *w, size_t wl, int back, uint32_t now, SmzBlast out[4])
{
    int n = 0;
    if (!v->rom || v->game != 2 || !v->have_cam || wl < 0x20000 || rd16(w, 0x998) != 8) return 0;
    for (int s = 0; s < 4; s++) {
        const uint8_t *f = v->in_fx[s];
        uint32_t t = now - v->fx_at[s];
        if (s == c->seat || !v->fx_at[s] || t >= SMZ_OBJS_STALE_MS || !(f[SMZ_FX_ON] & 2) || rd16(f, SMZ_FX_ROOM) != rd16(w, 0x79B)) continue;
        int r = f[SMZ_FX_RADIUS], rgb = rd16(f, SMZ_FX_COLOUR);
        if (t < SMZ_POSE_MS) r = v->was_radius[s] + (r - v->was_radius[s]) * (int)t / SMZ_POSE_MS;
        out[n++] = (SmzBlast){rd16(f, SMZ_FX_BLAST) - v->cam[back ? 1 : 0][0], rd16(f, SMZ_FX_BLAST + 2) - v->cam[back ? 1 : 0][1], r, r * 3 / 4,
                              (uint32_t)(rgb & 31) << 19 | (uint32_t)(rgb >> 5 & 31) << 11 | (uint32_t)(rgb >> 10 & 31) << 3};
    }
    return n;
}

int smz_blast_line(const SmzBlast *b, int y, int *x0, int *x1)
{
    int dy = y - b->y;
    if (y <= HUD_LINES || b->ry <= 0 || dy < -b->ry || dy > b->ry) return 0;
    int half = b->rx * isqrt(b->ry * b->ry - dy * dy) / b->ry;
    *x0 = b->x - half < 0 ? 0 : b->x - half;
    *x1 = b->x + half > 256 ? 256 : b->x + half;
    return *x0 < *x1;
}

static int samus_here(const SmzLive *v, const SmzCoop *c, int s, int room, uint32_t now)
{
    return s != c->seat && v->at[s] && now - v->at[s] <= SMZ_POSE_STALE_MS && rd16(v->of[s], SMZ_SAMUS_ROOM) == room;
}

/* The most pieces partner s's body and name take */
static int samus_needs(const SmzLive *v, const SmzCoop *c, int s, int names)
{
    int body = v->of[s][SMZ_SAMUS_COUNT], kept = v->whole[s][SMZ_SAMUS_COUNT], len = names && c->label[s] ? (int)strlen(c->names[s]) : 0;
    return (body > kept ? body : kept) + (len ? ((len < 16 ? len : 16) * SMZ_COOP_FONT_W + 2 + 15) / 16 : 0);
}

static int samus_pieces(SmzLive *v, const SmzCoop *c, const uint8_t *w, const uint8_t *vram, const uint16_t *cgram,
                        int back, int names, uint32_t now, SmzPiece *out, int max)
{
    if (!v->have_cam || rd16(w, 0x998) != 8) return 0;
    const int *cam = v->cam[back ? 1 : 0];
    int room = rd16(w, 0x79B), made = 0, placed = 0, lab[4][3], left = max;
    for (int s = 0; s < 4; s++)   /* left for the shots: the bodies and names go first */
        if (samus_here(v, c, s, room, now)) left -= samus_needs(v, c, s, names);
    for (int s = 0; s < 4; s++) {
        const uint8_t *p = v->of[s];
        if (!samus_here(v, c, s, room, now)) continue;
        const uint8_t *q = v->in_shots[s];
        int before = made, shots_max = made + left;
        if (v->shots_at[s] && now - v->shots_at[s] < SMZ_OBJS_STALE_MS && rd16(q, SMZ_SHOTS_ROOM) == room && vram && cgram)
            for (int i = 0; i < q[SMZ_SHOTS_COUNT]; i++) {   /* the shots, from this player's own video memory */
                const uint8_t *g = q + SMZ_SHOTS_LIST + 6 * i, *map = rd16(g, 4) & 0x8000 ? sm_at(v, 0x930000u | (uint32_t)rd16(g, 4), 2) : NULL;
                int n = map ? rd16(map, 0) : 0;
                if (n > 24 || (n && !sm_at(v, 0x930000u | (uint32_t)rd16(g, 4), 2 + 5 * (size_t)n))) continue;
                for (int e = n - 1; e >= 0; e--) {
                    const uint8_t *t = map + 2 + 5 * e;
                    int at = rd16(t, 0), dx = at & 0x1FF, size = at & 0x8000 ? 16 : 8, attr = rd16(t, 3);
                    SmzPiece *pc = piece(out, &made, shots_max, rd16(g, 0) - cam[0] + (dx > 255 ? dx - 512 : dx), rd16(g, 2) - cam[1] + (int8_t)t[2], size, attr >> 12 & 3);
                    if (!pc) continue;
                    const uint16_t *pal = cgram + 128 + 16 * (attr >> 9 & 7);
                    for (int k = 0; k < size / 8 * (size / 8); k++) {
                        int ch = (attr & 0x100) | (((attr & 0xFF) + (k & 1) + (k >> 1) * 16) & 0xFF);
                        smz_draw_tile(pc, (k & 1) * 8, (k >> 1) * 8, vram + ((0x6000 + 16 * ch) * 2 & 0xFFFF), pal, attr & 0x4000, attr & 0x8000, size);
                    }
                    clip_hud(pc);
                }
            }
        const uint8_t *f = v->in_fx[s];
        if (v->fx_at[s] && now - v->fx_at[s] < SMZ_OBJS_STALE_MS && rd16(f, SMZ_FX_ROOM) == room && f[SMZ_FX_ON] & 1 && cgram)
            beam_pieces(v, f, cam, cgram, now, out, &made, shots_max);
        left -= made - before;
        int span = (int)(v->at[s] - v->pat[s]), t = (int)(now - v->at[s]), x = rd16(p, SMZ_SAMUS_X), y = rd16(p, SMZ_SAMUS_Y);
        if (span < 16) span = 16;
        if (span > 200) span = 200;
        if (t < span) { x = v->px[s] + (x - v->px[s]) * t / span; y = v->py[s] + (y - v->py[s]) * t / span; }
        int sx = x - cam[0], sy = y - cam[1], top = 999;
        uint32_t skin = (uint32_t)rd16(p, SMZ_SAMUS_SKIN) | (uint32_t)rd16(p, SMZ_SAMUS_SKIN + 2) << 16;
        const uint16_t *pal = cgram ? cgram + 128 + 4 * 16 : NULL;
        int own = p[SMZ_SAMUS_COUNT] ? own_skin(v, s, skin) : 0;   /* no pieces: she blinks after a hit */
        if (own && pose_whole(v, s, p)) memcpy(v->whole[s], p, sizeof v->whole[s]);
        else if (own && v->whole[s][0]) p = v->whole[s];   /* her last pose here, where she is now */
        else if (own) own = -1;                            /* none yet: this player's Samus, in her own colours */
        if (own >= 0 && v->colours_at[s]) pal = v->in_colours[s];
        for (int e = p[SMZ_SAMUS_COUNT] - 1; pal && e >= 0; e--) {   /* the game puts the earlier entries in front */
            const uint8_t *g = p + SMZ_SAMUS_ENTRIES + 4 * e;
            int size = g[3] & 1 ? 16 : 8, ey = sy + (int8_t)g[1];
            SmzPiece *pc = piece(out, &made, max, sx + (int8_t)g[0], ey, size, g[3] >> 1 & 3);
            if (!pc) continue;
            for (int k = 0; k < size / 8 * (size / 8); k++) {
                uint32_t src = part_src(p, g, k);
                const uint8_t *px = own > 0 && samus_bank(v, src) ? own_tile(v, s, src) : src ? sm_at(v, src, 32) : NULL;
                if (px) smz_draw_tile(pc, (k & 1) * 8, (k >> 1) * 8, px, pal, g[3] & 0x40, g[3] & 0x80, size);
            }
            clip_hud(pc);
            if (ey < top) top = ey;
        }
        if (names && c->label[s] && c->names[s][0] && top < 999 && made < max) {
            int len = (int)strlen(c->names[s]), lw = (len < 16 ? len : 16) * SMZ_COOP_FONT_W + 2, lh = SMZ_COOP_FONT_H + 2;
            int lx = sx - lw / 2, ly = top - SMZ_COOP_FONT_H - 3;
            int down = ly < HUD_LINES + 1;   /* upwards over the names in the way; downwards from the HUD when there is no room */
            if (down) ly = HUD_LINES + 1;
            for (int i = 0; i < placed; i++) {
                if (lx >= lab[i][0] + lab[i][2] || lab[i][0] >= lx + lw || ly >= lab[i][1] + lh || lab[i][1] >= ly + lh) continue;
                ly = down ? lab[i][1] + lh + 1 : lab[i][1] - lh - 1;
                if (!down && ly < HUD_LINES + 1) { ly = HUD_LINES + 1; down = 1; }
                i = -1;
            }
            lab[placed][0] = lx; lab[placed][1] = ly; lab[placed++][2] = lw;
            made += smz_draw_label(out + made, max - made, sx, ly, c->names[s], SMZ_SEAT_RGB[s]);
        }
    }
    return made;
}

int smz_live_partners(SmzLive *v, SmzDraw *d, const SmzCoop *c, const SmzPoses *ps, const uint8_t *w, size_t wl,
                      const uint8_t *vram, const uint16_t *cgram, int back, int names, uint32_t now, SmzPiece *out, int max)
{
    if (!v->rom || wl < 0x20000) return 0;
    if (smz3_z3_alone() || v->game == 1) return smz_draw_partners(d, c, ps, w, wl, vram, cgram, v->rom, v->rom_len, back, names, now, out, max);
    return v->game == 2 ? samus_pieces(v, c, w, vram, cgram, back, names, now, out, max) : 0;
}
