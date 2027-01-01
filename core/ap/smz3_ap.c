#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#endif
#include "smz3_ap_unpack.h"
#include "smz3_ap.h"
#include "smz3_ap_z3locs.h"
#include "smz3_json.h"
#include "smz3_run.h"
#include "../net/smz3_ws.h"
#include "../net/smz3_wss.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(__3DS__)
#include <3ds.h>
typedef LightLock Lock;
#define lock_init(l) LightLock_Init(l)
#define lock(a) LightLock_Lock(&(a)->mu)
#define unlock(a) LightLock_Unlock(&(a)->mu)
#define NAMES_MAX (3u << 20)
#else
#include <pthread.h>
#include <sys/time.h>
typedef pthread_mutex_t Lock;
#define lock_init(l) pthread_mutex_init(l, NULL)
#define lock(a) pthread_mutex_lock(&(a)->mu)
#define unlock(a) pthread_mutex_unlock(&(a)->mu)
#define NAMES_MAX (64u << 20)
#endif

#define AP_PORT 38281
#define NAME_LEN 21
#define SM_LOC 82000
#define SM_ITEM 83000
#define SMZ3_LOC 85000
#define SMZ3_ITEM 84000
#define NOTICES 6
#define PLAYERS_MAX 10000   /* limits no real room reaches: the lists are searched in order */
#define GAMES_MAX 1000
#define LOCS_MAX 4096

typedef struct { int64_t item, loc; int player; } Item;
typedef struct { int64_t id; uint8_t sent, checked, other; } Loc;   /* checked: the room says it was made; other: it held somebody else's item */
typedef struct { int slot, status, group; char name[64], game[64]; } Player;
typedef struct { int64_t id; uint32_t off; } Name;
typedef struct { char game[64], sum[72]; int state; Name *item, *loc; int items, locs; char *text; size_t size; } Names;   /* state: 0 wanted, 1 here, -1 none */
typedef struct { char t[96]; int kind; } Notice;
typedef struct Out { struct Out *next; size_t n; char t[]; } Out;

struct SmzAp {
    Lock mu;
    int mode;
    char auth[32];
    uint8_t name[NAME_LEN], boot[80];
    int items_handling, new_queue, survive, collect;
    ApSettings set;
    char seed[80], room_seed[80], uuid[24];   /* seed: the run's multiworld, known once a room let it in */
    int (*save)(void *, const char *, size_t);
    char *(*cache_read)(void *, const char *);
    void (*cache_write)(void *, const char *, const char *, size_t);
    void *u;
    /* the connection, only the session's thread */
    smz3_wss *ws;
    int wait_s;
    uint32_t next_try, last_heard, asked_at;
    int asked;                /* a quiet room was asked for a sign of life */
    Out *out, **out_end;
    /* the session, under the lock */
    int state, field, retry;
    char why[160];
    int slot, team, hint_points, hint_cost, total;
    Player *pl;
    int npl;
    Names *names;
    int nnames, names_busy;
    size_t names_size;
    Item *items;
    int nitems, items_cap;
    Loc *locs;                /* every check seen here or by the room */
    int nlocs, locs_cap;
    int64_t *room;            /* the room's checks for this player, sorted; a game's memory shows others too (shops not in the shuffle) */
    int nroom;
    unsigned ver, saved;      /* what is kept changed / was written */
    int unsent, scout, goal, goal_sent, playing, playing_sent, resync;
    char log[AP_LOG][AP_LINE];
    unsigned nlog;
    Notice notice[NOTICES];
    int nnotice, full_told;
    /* deaths */
    int dead, kill, kill_frames, kill_hp;
    uint32_t last_death;
    double last_death_time;
    int frame;
    volatile int stop;
    int gone, orphan;         /* the thread ended / it is to free the session, closed while it was still resolving a name */
#if defined(__3DS__)
    Thread th;
#elif !defined(__EMSCRIPTEN__)
    pthread_t th;
#endif
};

static int rd16(const uint8_t *p) { return p[0] | p[1] << 8; }
static void w16(uint8_t *p, int v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

/* ---- text ---- */

static void jstr(const char *v, char *out, size_t cap)
{
    char *s = sj_strdup(v);
    ap_clean(s ? s : "", out, cap);
    free(s);
}

/* The next key and value of the object being walked; *p starts at sj's object. 0 at its end. */
static int obj_next(const char **p, const char **key, const char **val)
{
    const char *q = *p;
    if (!q) return 0;
    q += strspn(q, " \t\r\n{,");
    if (*q != '"') return 0;
    *key = q;
    if (!(q = sj_skip(q))) return 0;
    q += strspn(q, " \t\r\n:");
    *val = q;
    *p = sj_skip(q);
    return *p != NULL;
}

static double wall(void)
{
#if defined(__3DS__)
    return (double)time(NULL) + (double)(osGetTime() % 1000) / 1000;
#else
    struct timeval t;
    gettimeofday(&t, NULL);
    return (double)t.tv_sec + t.tv_usec / 1e6;
#endif
}

/* ---- what is kept beside the run ---- */

static const char *line_of(const char *text, const char *key)
{
    size_t n = strlen(key);
    for (const char *l = text; l && *l; l = strchr(l, '\n'), l = l ? l + 1 : NULL)
        if (!strncmp(l, key, n) && l[n] == '=') return l + n + 1;
    return NULL;
}

static void line_get(const char *text, const char *key, char *out, size_t cap)
{
    const char *v = line_of(text, key);
    snprintf(out, cap, "%.*s", v ? (int)strcspn(v, "\r\n") : 0, v ? v : "");
}

void smz_ap_progress(const char *text, int *found, int *total, int *goal)
{
    char t[24];
    line_get(text, "checks", t, sizeof t);
    *found = atoi(t);
    *total = strchr(t, '/') ? atoi(strchr(t, '/') + 1) : 0;
    line_get(text, "goal", t, sizeof t);
    *goal = t[0] == '1';
}

void smz_ap_settings_parse(const char *text, ApSettings *s)
{
    char d[8];
    line_get(text, "address", s->address, sizeof s->address);
    line_get(text, "password", s->password, sizeof s->password);
    line_get(text, "deathlink", d, sizeof d);
    s->deathlink = d[0] == '0' ? 0 : d[0] == '1' ? 1 : -1;
}

static void settings_lines(SjBuf *b, const ApSettings *s)
{
    sj_fmt(b, "address=%s\npassword=%s\n", s->address, s->password);
    if (s->deathlink >= 0) sj_fmt(b, "deathlink=%d\n", s->deathlink);
}

char *smz_ap_settings_text(const char *text, const ApSettings *s)
{
    SjBuf b = {0};
    settings_lines(&b, s);
    for (const char *l = text; l && *l;) {
        size_t n = strcspn(l, "\n");
        if (strncmp(l, "address=", 8) && strncmp(l, "password=", 9) && strncmp(l, "deathlink=", 10) && n) { sj_add(&b, l, n); sj_add(&b, "\n", 1); }
        l += n + (l[n] == '\n');
    }
    sj_add(&b, "", 1);
    if (b.failed) { sj_free(&b); return NULL; }
    return b.p;
}

static int by_num(const void *x, const void *y) { int64_t a = *(const int64_t *)x, b = *(const int64_t *)y; return a < b ? -1 : a > b; }
static int in_room(SmzAp *a, int64_t id) { return !a->room || bsearch(&id, a->room, (size_t)a->nroom, sizeof id, by_num); }

static Loc *loc_find(SmzAp *a, int64_t id) { for (int i = 0; i < a->nlocs; i++) if (a->locs[i].id == id) return &a->locs[i]; return NULL; }

static Loc *loc_add(SmzAp *a, int64_t id)   /* NULL when a room names more places than any of the games has */
{
    Loc *l = loc_find(a, id);
    if (l) return l;
    if (a->nlocs >= LOCS_MAX) return NULL;
    if (a->nlocs == a->locs_cap) {
        int c = a->locs_cap ? a->locs_cap * 2 : 128;
        if (!(l = realloc(a->locs, (size_t)c * sizeof *l))) return NULL;
        a->locs = l; a->locs_cap = c;
    }
    l = &a->locs[a->nlocs++];
    memset(l, 0, sizeof *l);
    l->id = id;
    return l;
}

/* Loc.sent: made here and not told yet, made here and told, or only the room says it was made */
enum { FOUND, KNOWN, REMOTE };

static void found(SmzAp *a, int64_t id)
{
    Loc *l = loc_find(a, id);
    if (l && l->sent != REMOTE) return;
    if (!l && !(l = loc_add(a, id))) return;
    l->sent = l->checked ? KNOWN : FOUND;
    a->unsent |= l->sent == FOUND;
    a->ver++;
}

static char *kept_text(SmzAp *a, size_t *n)
{
    SjBuf b = {0};
    settings_lines(&b, &a->set);
    int n_found = 0;
    for (int i = 0; i < a->nlocs; i++) n_found += in_room(a, a->locs[i].id);
    sj_fmt(&b, "seed=%s\nuuid=%s\ngoal=%d\nchecks=%d/%d\nfound=", a->seed, a->uuid, a->goal, n_found, a->total);
    for (int i = 0; i < a->nlocs; i++) if (a->locs[i].sent != REMOTE) sj_fmt(&b, "%lld ", (long long)a->locs[i].id);
    sj_add(&b, "\n", 2);
    if (b.failed) { sj_free(&b); return NULL; }
    *n = b.n - 1;
    return b.p;
}

/* ---- the log and the notices ---- */

static void log_add(SmzAp *a, const char *line) { snprintf(a->log[a->nlog++ % AP_LOG], AP_LINE, "%s", line); }

static void notice(SmzAp *a, int kind, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void notice(SmzAp *a, int kind, const char *fmt, ...)
{
    char t[200];
    va_list v;
    va_start(v, fmt);
    vsnprintf(t, sizeof t, fmt, v);
    va_end(v);
    if (a->nnotice == NOTICES) { memmove(a->notice, a->notice + 1, sizeof *a->notice * (NOTICES - 1)); a->nnotice--; }
    ap_clean(t, a->notice[a->nnotice].t, sizeof a->notice[0].t);
    a->notice[a->nnotice++].kind = kind;
}

static Player *player(SmzAp *a, int slot) { for (int i = 0; i < a->npl; i++) if (a->pl[i].slot == slot) return &a->pl[i]; return NULL; }
static const char *player_name(SmzAp *a, int slot) { Player *p = player(a, slot); return p ? p->name : slot ? "?" : "Archipelago"; }

static const char *id_name(SmzAp *a, int slot, int64_t id, int loc, char *tmp, size_t cap)
{
    Player *p = player(a, slot);
    for (int i = 0; p && i < a->nnames; i++) {
        Names *g = &a->names[i];
        if (g->state != 1 || strcmp(g->game, p->game)) continue;
        const Name *t = loc ? g->loc : g->item;
        for (int lo = 0, hi = loc ? g->locs : g->items; lo < hi;) {
            int m = (lo + hi) / 2;
            if (t[m].id == id) return g->text + t[m].off;
            if (t[m].id < id) lo = m + 1; else hi = m;
        }
    }
    snprintf(tmp, cap, loc ? "place %lld" : "item %lld", (long long)id);
    return tmp;
}

/* ---- names of items and places (the data package) ---- */

static int by_id(const void *x, const void *y) { int64_t a = ((const Name *)x)->id, b = ((const Name *)y)->id; return a < b ? -1 : a > b; }

static int names_table(const char *obj, Name **out, int *n, SjBuf *text)
{
    const char *p = obj, *k, *v;
    int cap = 0;
    while (obj && obj_next(&p, &k, &v)) {
        char t[80];
        if (*n == cap) {
            Name *x = realloc(*out, (size_t)(cap = cap ? cap * 2 : 256) * sizeof *x);
            if (!x) return -1;
            *out = x;
        }
        jstr(k, t, sizeof t);
        (*out)[*n].id = sj_int(v, 0);
        (*out)[(*n)++].off = (uint32_t)text->n;
        sj_add(text, t, strlen(t) + 1);
    }
    if (*n) qsort(*out, (size_t)*n, sizeof **out, by_id);
    return text->failed ? -1 : 0;
}

/* game's JSON object into its entry; called without the lock, which it takes to put the tables in place */
static void names_take(SmzAp *a, int i, const char *obj)
{
    Names t = {0};
    SjBuf b = {0};
    int ok = obj && !names_table(sj_get(obj, "item_name_to_id"), &t.item, &t.items, &b) && !names_table(sj_get(obj, "location_name_to_id"), &t.loc, &t.locs, &b);
    lock(a);
    Names *g = &a->names[i];
    size_t size = b.n + (size_t)(t.items + t.locs) * sizeof(Name);
    if (ok && g->state != 1 && a->names_size + size <= NAMES_MAX) {
        g->item = t.item; g->loc = t.loc; g->items = t.items; g->locs = t.locs; g->text = b.p; g->state = 1;
        a->names_size += size;
        unlock(a);
        return;
    }
    if (g->state != 1) g->state = -1;
    unlock(a);
    free(t.item); free(t.loc); sj_free(&b);
}

static void names_free(SmzAp *a)
{
    for (int i = 0; i < a->nnames; i++) { free(a->names[i].item); free(a->names[i].loc); free(a->names[i].text); }
    free(a->names);
    a->names = NULL; a->nnames = 0; a->names_size = 0;
}

static int sum_ok(const char *s) { return *s && strspn(s, "0123456789abcdefABCDEF") == strlen(s); }

/* ---- to the room ---- */

static void out_add(SmzAp *a, const SjBuf *b)
{
    Out *o = b->failed ? NULL : malloc(sizeof *o + b->n + 1);
    if (!o) return;
    o->next = NULL; o->n = b->n;
    memcpy(o->t, b->p, b->n);
    o->t[b->n] = 0;
    *a->out_end = o; a->out_end = &o->next;
}

static void out_fmt(SmzAp *a, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void out_fmt(SmzAp *a, const char *fmt, ...)
{
    char t[512];
    va_list v;
    va_start(v, fmt);
    int n = vsnprintf(t, sizeof t, fmt, v);
    va_end(v);
    SjBuf b = {t, (size_t)n, sizeof t, n < 0 || n >= (int)sizeof t};
    out_add(a, &b);
}

static void out_clear(SmzAp *a)
{
    for (Out *o = a->out, *x; o; o = x) { x = o->next; free(o); }
    a->out = NULL; a->out_end = &a->out;
}

static int link_on(const SmzAp *a) { return a->mode != SMZ_MODE_SMZ3 && a->set.deathlink == 1; }

static void send_connect(SmzAp *a)
{
    static const char *const GAME[] = {"SMZ3", "A Link to the Past", "Super Metroid"};
    SjBuf b = {0};
    sj_fmt(&b, "[{\"cmd\":\"Connect\",\"game\":\"%s\",\"name\":\"%s\",\"uuid\":\"%s\",\"version\":{\"major\":0,\"minor\":6,\"build\":8,\"class\":\"Version\"},"
           "\"items_handling\":%d,\"tags\":[\"AP\"%s],\"slot_data\":false,\"password\":", GAME[a->mode], a->auth, a->uuid, a->items_handling, link_on(a) ? ",\"DeathLink\"" : "");
    if (a->set.password[0]) sj_quote(&b, a->set.password); else sj_fmt(&b, "null");
    sj_fmt(&b, "}]");
    out_add(a, &b);
    sj_free(&b);
}

/* Checks the room has not heard of (all: everything seen here), the goal, and whose items the collected checks held */
static void send_news(SmzAp *a)
{
    if (a->unsent || a->resync) {
        SjBuf b = {0};
        int n = 0;
        if (a->resync) sj_fmt(&b, "[{\"cmd\":\"Sync\"},{\"cmd\":\"LocationChecks\",\"locations\":["); else sj_fmt(&b, "[{\"cmd\":\"LocationChecks\",\"locations\":[");
        for (int i = 0; i < a->nlocs; i++) {
            Loc *l = &a->locs[i];
            if (l->sent == REMOTE || (l->sent == KNOWN && !a->resync) || !in_room(a, l->id)) continue;
            sj_fmt(&b, n++ ? ",%lld" : "%lld", (long long)l->id);
            l->sent = KNOWN;
        }
        sj_fmt(&b, "]}]");
        out_add(a, &b);
        sj_free(&b);
        a->unsent = a->resync = 0;
    }
    if (a->playing && !a->playing_sent) { a->playing_sent = 1; if (!a->goal) out_fmt(a, "[{\"cmd\":\"StatusUpdate\",\"status\":20}]"); }
    if (a->goal && !a->goal_sent) { a->goal_sent = 1; out_fmt(a, "[{\"cmd\":\"StatusUpdate\",\"status\":30}]"); }
    if (a->scout && a->collect) {
        SjBuf b = {0};
        int n = 0;
        sj_fmt(&b, "[{\"cmd\":\"LocationScouts\",\"create_as_hint\":0,\"locations\":[");
        for (int i = 0; i < a->nlocs; i++) if (a->locs[i].checked && a->locs[i].sent == REMOTE && !a->locs[i].other) sj_fmt(&b, n++ ? ",%lld" : "%lld", (long long)a->locs[i].id);
        sj_fmt(&b, "]}]");
        if (n) out_add(a, &b);
        sj_free(&b);
    }
    a->scout = 0;
    for (int i = 0; i < a->nnames && !a->names_busy; i++) {
        if (a->names[i].state) continue;
        SjBuf b = {0};
        sj_fmt(&b, "[{\"cmd\":\"GetDataPackage\",\"games\":[");
        sj_quote(&b, a->names[i].game);
        sj_fmt(&b, "]}]");
        out_add(a, &b);
        sj_free(&b);
        a->names_busy = 1;
    }
}

/* ---- from the room ---- */

static void refuse(SmzAp *a, int field, const char *why)
{
    a->state = AP_REFUSED; a->field = field;
    snprintf(a->why, sizeof a->why, "%s", why);
}

static void on_room_info(SmzAp *a, const char *m)
{
    char seed[80];
    jstr(sj_get(m, "seed_name"), seed, sizeof seed);
    lock(a);
    if (a->seed[0] && strcmp(a->seed, seed)) {
        refuse(a, AP_WHY_ADDRESS, "another multiworld is at that address");
        unlock(a);
        return;
    }
    snprintf(a->room_seed, sizeof a->room_seed, "%s", seed);
    a->hint_cost = (int)sj_int(sj_get(m, "hint_cost"), 0);
    names_free(a);
    a->names_busy = 0;
    const char *sums = sj_get(m, "datapackage_checksums");
    for (const char *g = sj_first(sj_get(m, "games")); g && a->nnames < GAMES_MAX; g = sj_next(g)) {
        Names *x = realloc(a->names, (size_t)(a->nnames + 1) * sizeof *x);
        if (!x) break;
        a->names = x;
        x += a->nnames;
        memset(x, 0, sizeof *x);
        char *game = sj_strdup(g);
        if (!game || strlen(game) >= sizeof x->game) { free(game); continue; }
        strcpy(x->game, game);
        const char *p = sums, *k, *v;
        for (int left = GAMES_MAX; sums && left && obj_next(&p, &k, &v); left--) {   /* sj_get compares raw keys, and a name may have escapes */
            char *kn = sj_strdup(k);
            int same = kn && !strcmp(kn, game);
            free(kn);
            if (same) { jstr(v, x->sum, sizeof x->sum); break; }
        }
        free(game);
        if (!sum_ok(x->sum)) x->sum[0] = 0;
        a->nnames++;
    }
    send_connect(a);
    int n = a->nnames;
    unlock(a);
    for (int i = 0; i < n; i++) {
        char *t = a->cache_read && a->names[i].sum[0] ? a->cache_read(a->u, a->names[i].sum) : NULL;
        if (t && sj_get(t, "item_name_to_id")) names_take(a, i, t);
        free(t);
        lock(a);
        if (a->names[i].state < 0) a->names[i].state = 0;
        unlock(a);
    }
}

static void take_players(SmzAp *a, const char *list)
{
    for (const char *p = sj_first(list); p; p = sj_next(p)) {
        int slot = (int)sj_int(sj_get(p, "slot"), -1);
        if (sj_int(sj_get(p, "team"), 0) != a->team || slot < 0) continue;
        Player *q = player(a, slot);
        if (!q) {
            if (a->npl >= PLAYERS_MAX || !(q = realloc(a->pl, (size_t)(a->npl + 1) * sizeof *q))) return;
            a->pl = q; q += a->npl++;
            memset(q, 0, sizeof *q);
            q->slot = slot;
        }
        jstr(sj_get(p, "alias"), q->name, sizeof q->name);
        if (!q->name[0]) jstr(sj_get(p, "name"), q->name, sizeof q->name);
    }
}

static void take_checked(SmzAp *a, const char *list)
{
    for (const char *p = sj_first(list); p; p = sj_next(p)) {
        int64_t id = sj_int(p, 0);
        int had = loc_find(a, id) != NULL;
        Loc *l = loc_add(a, id);
        if (!l) return;
        if (!had) l->sent = REMOTE;
        if (l->sent == FOUND) l->sent = KNOWN;
        a->ver += !l->checked;
        l->checked = 1;
        a->scout |= l->sent == REMOTE;
    }
}

static void on_connected(SmzAp *a, const char *m)
{
    lock(a);
    a->team = (int)sj_int(sj_get(m, "team"), 0);
    a->slot = (int)sj_int(sj_get(m, "slot"), 0);
    if (!a->seed[0]) { snprintf(a->seed, sizeof a->seed, "%s", a->room_seed); a->ver++; }
    a->npl = 0;
    take_players(a, sj_get(m, "players"));
    const char *info = sj_get(m, "slot_info"), *p = info, *k, *v;
    while (info && obj_next(&p, &k, &v)) {
        int slot = atoi(k + 1);
        Player *q = player(a, slot);
        if (!q) {
            if (a->npl >= PLAYERS_MAX || !(q = realloc(a->pl, (size_t)(a->npl + 1) * sizeof *q))) break;
            a->pl = q; q += a->npl++;
            memset(q, 0, sizeof *q);
            q->slot = slot;
            jstr(sj_get(v, "name"), q->name, sizeof q->name);
        }
        jstr(sj_get(v, "game"), q->game, sizeof q->game);
        q->group = sj_int(sj_get(v, "type"), 1) == 2;
    }
    for (int i = 0; i < a->nlocs; i++) {
        Loc *l = &a->locs[i];
        l->checked = 0;
        if (l->sent == KNOWN) l->sent = FOUND;   /* told again: the room may have been restored from an older save */
    }
    take_checked(a, sj_get(m, "checked_locations"));
    int cap = 0;
    a->total = 0;
    free(a->room);
    a->room = NULL;
    for (int k = 0; k < 2; k++)
        for (const char *e = sj_first(sj_get(m, k ? "checked_locations" : "missing_locations")); e; e = sj_next(e)) {
            if (a->total == cap) {
                int64_t *x = realloc(a->room, (size_t)(cap = cap ? cap * 2 : 256) * sizeof *x);
                if (!x) break;
                a->room = x;
            }
            a->room[a->total++] = sj_int(e, 0);
        }
    a->nroom = a->total;
    if (a->room) qsort(a->room, (size_t)a->nroom, sizeof *a->room, by_num);
    a->hint_points = (int)sj_int(sj_get(m, "hint_points"), 0);
    for (int i = 0; i < a->nlocs; i++) a->unsent |= a->locs[i].sent == FOUND;
    a->goal_sent = a->playing_sent = 0;
    a->nitems = 0;
    a->state = AP_CONNECTED; a->field = 0; a->why[0] = 0;
    a->ver++;
    if (a->npl <= 200) {   /* how far each player is */
        for (int set = 0; set < 2; set++) {
            SjBuf b = {0};
            sj_fmt(&b, "[{\"cmd\":\"%s\",\"keys\":[", set ? "SetNotify" : "Get");
            for (int i = 0; i < a->npl; i++) sj_fmt(&b, "%s\"_read_client_status_%d_%d\"", i ? "," : "", a->team, a->pl[i].slot);
            sj_fmt(&b, "]}]");
            out_add(a, &b);
            sj_free(&b);
        }
    }
    unlock(a);
}

static void on_refused(SmzAp *a, const char *m)
{
    char e[64] = "";
    int field = AP_WHY_OTHER;
    const char *why = "the room did not let you in";
    for (const char *p = sj_first(sj_get(m, "errors")); p; p = sj_next(p)) {
        jstr(p, e, sizeof e);
        if (!strcmp(e, "InvalidPassword")) { field = AP_WHY_PASSWORD; why = a->set.password[0] ? "wrong password" : "this room has a password"; break; }
        if (!strcmp(e, "InvalidSlot")) { field = AP_WHY_ADDRESS; why = "this patch is not of that room"; }
        else if (!strcmp(e, "InvalidGame")) { field = AP_WHY_ADDRESS; why = "that room has another game for you"; }
        else if (!strcmp(e, "IncompatibleVersion")) why = "the room needs another version of Archipelago";
    }
    lock(a);
    refuse(a, field, why);
    unlock(a);
}

static void on_items(SmzAp *a, const char *m)
{
    int index = (int)sj_int(sj_get(m, "index"), 0);
    lock(a);
    if (!index) a->nitems = 0;
    else if (index != a->nitems) { a->resync = 1; unlock(a); return; }
    for (const char *p = sj_first(sj_get(m, "items")); p; p = sj_next(p)) {
        if (a->nitems == a->items_cap) {
            int c = a->items_cap ? a->items_cap * 2 : 128;
            Item *x = realloc(a->items, (size_t)c * sizeof *x);
            if (!x) { a->resync = 1; break; }
            a->items = x; a->items_cap = c;
        }
        a->items[a->nitems++] = (Item){sj_int(sj_get(p, "item"), 0), sj_int(sj_get(p, "location"), 0), (int)sj_int(sj_get(p, "player"), 0)};
    }
    unlock(a);
}

static void seg(char *line, int color, const char *t)
{
    size_t n = strlen(line), k = strlen(t);
    if (n + 2 >= AP_LINE) return;
    line[n++] = (char)color;
    if (k > AP_LINE - 1 - n) for (k = AP_LINE - 1 - n; k && ((uint8_t)t[k] & 0xc0) == 0x80;) k--;
    memcpy(line + n, t, k);
    line[n + k] = 0;
}

static void on_print(SmzAp *a, const char *m)
{
    char line[AP_LINE] = "", type[32], what[24], tmp[32];
    lock(a);
    for (const char *p = sj_first(sj_get(m, "data")); p; p = sj_next(p)) {
        char *t = sj_strdup(sj_get(p, "text")), ct[AP_LINE];
        ap_clean(t ? t : "", ct, sizeof ct);
        int slot = (int)sj_int(sj_get(p, "player"), 0), flags = (int)sj_int(sj_get(p, "flags"), 0);
        jstr(sj_get(p, "type"), what, sizeof what);
        if (!strcmp(what, "player_id")) seg(line, atoi(ct) == a->slot ? AP_C_ME : AP_C_PLAYER, player_name(a, atoi(ct)));
        else if (!strcmp(what, "player_name")) seg(line, AP_C_PLAYER, ct);
        else if (!strcmp(what, "item_id")) seg(line, flags & 1 ? AP_C_KEY_ITEM : AP_C_ITEM, id_name(a, slot, strtoll(ct, NULL, 10), 0, tmp, sizeof tmp));
        else if (!strcmp(what, "item_name")) seg(line, AP_C_ITEM, ct);
        else if (!strcmp(what, "location_id")) seg(line, AP_C_PLACE, id_name(a, slot, strtoll(ct, NULL, 10), 1, tmp, sizeof tmp));
        else if (!strcmp(what, "location_name") || !strcmp(what, "entrance_name")) seg(line, AP_C_PLACE, ct);
        else seg(line, AP_C_TEXT, ct);
        free(t);
    }
    jstr(sj_get(m, "type"), type, sizeof type);
    const char *it = sj_get(m, "item");
    int to = (int)sj_int(sj_get(m, "receiving"), 0), from = (int)sj_int(sj_get(it, "player"), 0), who = (int)sj_int(sj_get(m, "slot"), 0);
    if (!strcmp(type, "ItemSend") && it && to != from) {
        const char *item = id_name(a, to, sj_int(sj_get(it, "item"), 0), 0, tmp, sizeof tmp);
        if (to == a->slot) notice(a, 1, "%s from %s", item, player_name(a, from));
        else if (from == a->slot) notice(a, 2, "%s to %s", item, player_name(a, to));
    } else if (!strcmp(type, "Goal")) notice(a, 3, "%s reached the goal", who == a->slot ? "You" : player_name(a, who));
    if (line[0]) log_add(a, line);
    unlock(a);
}

static void on_status(SmzAp *a, const char *key, const char *val)
{
    int team, slot;
    char k[64];
    jstr(key, k, sizeof k);
    if (sscanf(k, "_read_client_status_%d_%d", &team, &slot) != 2 || team != a->team) return;
    lock(a);
    Player *p = player(a, slot);
    if (p) p->status = (int)sj_int(val, 0);
    unlock(a);
}

static void on_bounced(SmzAp *a, const char *m)
{
    int is = 0;
    char t[32], from[64], cause[96];
    for (const char *p = sj_first(sj_get(m, "tags")); p; p = sj_next(p)) { jstr(p, t, sizeof t); is |= !strcmp(t, "DeathLink"); }
    const char *d = sj_get(m, "data"), *at = sj_get(d, "time");
    double when = at ? strtod(at, NULL) : 0;
    if (!is) return;
    jstr(sj_get(d, "source"), from, sizeof from);
    jstr(sj_get(d, "cause"), cause, sizeof cause);
    lock(a);
    double diff = when - a->last_death_time;
    if (link_on(a) && (diff > 0.0005 || diff < -0.0005)) {
        char line[AP_LINE] = "";
        a->last_death_time = when; a->last_death = smz3_ws_ms();
        if (!a->kill) { a->kill = 1; a->kill_frames = 0; }
        notice(a, 3, "%s died", from[0] ? from : "Somebody");
        seg(line, AP_C_KEY_ITEM, "DeathLink: ");
        if (cause[0]) seg(line, AP_C_TEXT, cause);
        else { seg(line, AP_C_PLAYER, from); seg(line, AP_C_TEXT, " died"); }
        log_add(a, line);
    }
    unlock(a);
}

static void on_package(SmzAp *a, const char *m)
{
    const char *games = sj_get(sj_get(m, "data"), "games"), *p = games, *k, *v;
    int i;
    lock(a);
    for (i = 0; i < a->nnames && a->names[i].state; i++) {}   /* one game is asked for at a time */
    unlock(a);
    if (i < a->nnames) {
        const char *got = NULL;
        while (games && obj_next(&p, &k, &v)) {
            char *g = sj_strdup(k);
            if (g && !strcmp(g, a->names[i].game)) got = v;
            free(g);
        }
        names_take(a, i, got);
        const char *end = got ? sj_skip(got) : NULL;
        if (end && a->cache_write && a->names[i].sum[0]) a->cache_write(a->u, a->names[i].sum, got, (size_t)(end - got));
    }
    lock(a);
    a->names_busy = 0;
    unlock(a);
}

static void on_message(SmzAp *a, const char *text)
{
    char cmd[32];
    if (!sj_skip(text)) return;
    for (const char *m = sj_first(text); m; m = sj_next(m)) {
        jstr(sj_get(m, "cmd"), cmd, sizeof cmd);
        if (!strcmp(cmd, "RoomInfo")) on_room_info(a, m);
        else if (!strcmp(cmd, "Connected")) on_connected(a, m);
        else if (!strcmp(cmd, "ConnectionRefused")) on_refused(a, m);
        else if (!strcmp(cmd, "ReceivedItems")) on_items(a, m);
        else if (!strcmp(cmd, "PrintJSON")) on_print(a, m);
        else if (!strcmp(cmd, "Bounced")) on_bounced(a, m);
        else if (!strcmp(cmd, "DataPackage")) on_package(a, m);
        else if (!strcmp(cmd, "RoomUpdate")) {
            lock(a);
            take_players(a, sj_get(m, "players"));
            take_checked(a, sj_get(m, "checked_locations"));
            a->hint_points = (int)sj_int(sj_get(m, "hint_points"), a->hint_points);
            a->hint_cost = (int)sj_int(sj_get(m, "hint_cost"), a->hint_cost);
            unlock(a);
        } else if (!strcmp(cmd, "LocationInfo")) {
            lock(a);
            for (const char *p = sj_first(sj_get(m, "locations")); p; p = sj_next(p)) {
                Loc *l = loc_find(a, sj_int(sj_get(p, "location"), 0));
                if (l) l->other = sj_int(sj_get(p, "player"), a->slot) != a->slot;
            }
            unlock(a);
        } else if (!strcmp(cmd, "SetReply")) on_status(a, sj_get(m, "key"), sj_get(m, "value"));
        else if (!strcmp(cmd, "Retrieved")) {
            const char *p = sj_get(m, "keys"), *k, *v;
            while (obj_next(&p, &k, &v)) on_status(a, k, v);
        }
    }
}

/* ---- the session's thread ---- */

static void hang_up(SmzAp *a)
{
    smz3_wss_close(a->ws);
    a->ws = NULL;
    lock(a);
    out_clear(a);
    unlock(a);
}

static void lost(SmzAp *a, const char *why)
{
    hang_up(a);
    a->wait_s = a->wait_s ? a->wait_s < 16 ? a->wait_s * 2 : 30 : 2;
    a->next_try = smz3_ws_ms() + (uint32_t)a->wait_s * 1000;
    lock(a);
    if (a->state != AP_REFUSED) {
        a->state = AP_RETRYING; a->field = strstr(why, "address") || strstr(why, "resolve") ? AP_WHY_ADDRESS : AP_WHY_NONE;
        snprintf(a->why, sizeof a->why, "%s", why);
    }
    unlock(a);
}

static void keep(SmzAp *a)
{
    size_t n = 0;
    lock(a);
    unsigned v = a->ver;
    char *t = v != a->saved && a->save ? kept_text(a, &n) : NULL;
    unlock(a);
    if (t && !a->save(a->u, t, n)) { lock(a); a->saved = v; unlock(a); }
    free(t);
}

/* Why a room says nothing: a page over https can open encrypted rooms only, and the browser does not tell which it was */
static const char *silence(const SmzAp *a)
{
#if defined(__EMSCRIPTEN__)
    if (EM_ASM_INT({ return location.protocol === 'https:' ? 1 : 0; }) && !strstr(a->set.address, "archipelago.gg")) return "no answer: a web page only opens secure rooms (wss)";
#endif
    (void)a;
    return "no answer from the room";
}

static void step(SmzAp *a)
{
    char err[160] = "", *text;
    size_t n;
    keep(a);
    lock(a);
    int state = a->state, again = a->retry;
    if (again) { a->retry = 0; a->state = state = AP_CONNECTING; a->wait_s = 0; }
    unlock(a);
    if (again && a->ws) hang_up(a);
    if (!a->ws) {
        if (state == AP_REFUSED || (state == AP_RETRYING && (int32_t)(smz3_ws_ms() - a->next_try) < 0)) return;
        char address[128];
        lock(a);
        snprintf(address, sizeof address, "%s", a->set.address);
        unlock(a);
        if (!address[0]) { lock(a); refuse(a, AP_WHY_ADDRESS, "write the room's address"); unlock(a); return; }
        a->ws = smz3_wss_open(address, AP_PORT, 8000, &a->stop, err, sizeof err);
        a->last_heard = smz3_ws_ms();
        a->asked = 0;
        if (!a->ws) {
            if (strstr(err, "not a room address") || strstr(err, "only opens secure")) { lock(a); refuse(a, AP_WHY_ADDRESS, err); unlock(a); }
            else lost(a, err);
            return;
        }
    }
    int r;
    while ((r = smz3_wss_poll(a->ws, &text, &n)) > 0) {
        on_message(a, text);
        free(text);
        a->last_heard = smz3_ws_ms();
        a->asked = 0;
        lock(a);
        int refused = a->state == AP_REFUSED, in = a->state == AP_CONNECTED;
        unlock(a);
        if (refused) { hang_up(a); return; }
        if (in) a->wait_s = 0;
    }
    if (r < 0) { lost(a, state == AP_CONNECTED ? "the room closed the connection" : silence(a)); return; }
    lock(a);
    if (a->state == AP_CONNECTED) send_news(a);
    Out *o = a->out;
    a->out = NULL; a->out_end = &a->out;
    int waiting = a->state != AP_CONNECTED;
    unlock(a);
    if (waiting && smz3_ws_ms() - a->last_heard > 15000) { for (Out *x; o; o = x) { x = o->next; free(o); } lost(a, silence(a)); return; }
    /* a line cut without a word looks open for ever: after a while of silence the room is asked something */
    uint32_t now = smz3_ws_ms();
    if (!waiting && a->asked && now - a->asked_at > 30000) { for (Out *x; o; o = x) { x = o->next; free(o); } lost(a, "the room stopped answering"); return; }
    if (!waiting && !a->asked && now - a->last_heard > 30000) {
        static const char ASK[] = "[{\"cmd\":\"Get\",\"keys\":[]}]";
        a->asked = 1; a->asked_at = now;
        if (smz3_wss_state(a->ws) > 0) smz3_wss_send(a->ws, ASK, sizeof ASK - 1);
    }
    for (Out *x; o; o = x) {
        x = o->next;
        if (smz3_wss_state(a->ws) > 0) smz3_wss_send(a->ws, o->t, o->n);
        free(o);
    }
}

static void finish(SmzAp *a)
{
    smz3_wss_close(a->ws);
    out_clear(a);
    names_free(a);
    free(a->pl); free(a->items); free(a->locs); free(a->room);
    free(a);
}

#if !defined(__EMSCRIPTEN__)
static void thread_end(SmzAp *a)
{
    lock(a);
    int mine = a->orphan;
    a->gone = 1;
    unlock(a);
    if (mine) finish(a);
}
#endif

#if defined(__3DS__)
static void run(void *p) { SmzAp *a = p; while (!a->stop) { step(a); svcSleepThread(30000000LL); } thread_end(a); }
#elif !defined(__EMSCRIPTEN__)
static void *run(void *p)
{
    SmzAp *a = p;
    while (!a->stop) {
        step(a);
        struct timespec t = {0, 10000000};
        nanosleep(&t, NULL);
    }
    thread_end(a);
    return NULL;
}
#endif

void smz_ap_pump(SmzAp *a)
{
#if defined(__EMSCRIPTEN__)
    if (a) step(a);
#else
    (void)a;
#endif
}

/* ---- opening and closing ---- */

static uint32_t name_at(int mode) { return mode == SMZ_MODE_SMZ3 ? 0xffc0 : 0x7fc0; }

int smz_ap_rom(int mode, const uint8_t *rom, size_t len)
{
    if (!rom || len < 0x200000 || mode < 0 || mode >= SMZ_MODE_COUNT) return 0;
    const char *n = (const char *)rom + name_at(mode);
    return mode == SMZ_MODE_SM ? len >= 0x278000 && !memcmp(n, "SM", 2) && n[2] >= '0' && n[2] <= '9' : !memcmp(n, mode == SMZ_MODE_SMZ3 ? "ZSM" : "AP", mode == SMZ_MODE_SMZ3 ? 3 : 2);
}

int smz_ap_rom_deathlink(int mode, const uint8_t *r, size_t n)
{
    return smz_ap_rom(mode, r, n) && mode != SMZ_MODE_SMZ3 && (r[mode == SMZ_MODE_SM ? 0x277f04 : 0x18008d] & 1);
}

static void encode64(const uint8_t *p, char *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < NAME_LEN; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16 | p[i + 1] << 8 | p[i + 2];
        for (int k = 18; k >= 0; k -= 6) *out++ = t[v >> k & 63];
    }
    *out = 0;
}

SmzAp *smz_ap_open(const ApOpen *o)
{
    if (!smz_ap_rom(o->mode, o->rom, o->rom_len)) return NULL;
    SmzAp *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    const uint8_t *r = o->rom;
    lock_init(&a->mu);
    a->out_end = &a->out;
    a->mode = o->mode; a->save = o->save; a->cache_read = o->cache_read; a->cache_write = o->cache_write; a->u = o->u;
    memcpy(a->name, r + name_at(a->mode), NAME_LEN);
    encode64(a->name, a->auth);
    int flags = 0;
    a->items_handling = 1;
    if (a->mode == SMZ_MODE_SM) {
        int ver = (r[0x7fc2] - '0') * 100 + (r[0x7fc3] - '0') * 10 + (r[0x7fc4] - '0');
        if (ver >= 30) a->items_handling = r[0x277f06];
        flags = r[0x277f04];
    } else if (a->mode == SMZ_MODE_SMZ3) {
        a->items_handling = 5;
        a->new_queue = a->name[7] >= '0' && a->name[7] <= '9';
        memcpy(a->boot, r + 0xff50, sizeof a->boot);
    } else flags = r[0x18008d];
    a->survive = flags >> 1 & 1;
    a->collect = a->mode == SMZ_MODE_Z3 && (flags & 4);
    smz_ap_settings_parse(o->kept, &a->set);
    if (a->set.deathlink < 0) a->set.deathlink = flags & 1;
    line_get(o->kept, "seed", a->seed, sizeof a->seed);
    line_get(o->kept, "uuid", a->uuid, sizeof a->uuid);
    if (!a->uuid[0]) { snprintf(a->uuid, sizeof a->uuid, "%08x%08x", (unsigned)time(NULL), (unsigned)(smz3_ws_ms() * 2654435761u ^ (unsigned)(uintptr_t)a)); a->ver++; }
    char g[16];
    line_get(o->kept, "checks", g, sizeof g);
    if (strchr(g, '/')) a->total = atoi(strchr(g, '/') + 1);
    line_get(o->kept, "goal", g, sizeof g);
    a->goal = g[0] == '1';
    for (const char *p = line_of(o->kept, "found"); p && *p >= '0' && *p <= '9';) {
        char *e;
        long long id = strtoll(p, &e, 10);
        loc_add(a, id);
        a->unsent = 1;
        p = e + (*e == ' ');
    }
    a->last_death = smz3_ws_ms();
#if defined(__3DS__)
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    a->th = threadCreate(run, a, 128 * 1024, prio + 1, -2, false);
    if (!a->th) { finish(a); return NULL; }
#elif !defined(__EMSCRIPTEN__)
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 512 * 1024);
    if (pthread_create(&a->th, &at, run, a)) { pthread_attr_destroy(&at); finish(a); return NULL; }
    pthread_attr_destroy(&at);
#endif
    return a;
}

void smz_ap_close(SmzAp *a)
{
    if (!a) return;
    keep(a);
    a->stop = 1;
#if !defined(__EMSCRIPTEN__)
    __typeof__(a->th) th = a->th;   /* an orphan frees a by itself */
    for (int i = 0; i < 100; i++) {   /* a name being resolved can hold the thread for long: then it is left to end alone */
        lock(a);
        int gone = a->gone;
        if (!gone && i == 99) a->orphan = 1;
        unlock(a);
        if (gone) break;
#if defined(__3DS__)
        if (i == 99) { threadDetach(th); return; }
        svcSleepThread(15000000LL);
#else
        if (i == 99) { pthread_detach(th); return; }
        nanosleep(&(struct timespec){0, 15000000}, NULL);
#endif
    }
#if defined(__3DS__)
    threadJoin(a->th, U64_MAX);
    threadFree(a->th);
#else
    pthread_join(a->th, NULL);
#endif
#endif
    if (a->ws) step(a);   /* what the last frames found still goes out */
    keep(a);
    finish(a);
}

/* ---- each frame ---- */

static void goal(SmzAp *a) { if (!a->goal) { a->goal = 1; a->ver++; } }

static void full(SmzAp *a)
{
    if (a->full_told) return;
    a->full_told = 1;
    notice(a, 3, "This game cannot hold more items");
}

/* The deaths both ways. dead: the game shows one now; live: the player is in control and could be hit. */
static void deaths(SmzAp *a, int dead, int live, uint8_t *w)
{
    if (!link_on(a)) { a->kill = 0; a->dead = dead; return; }
    if (a->kill) {
        int sm = a->mode == SMZ_MODE_SM;
        if (dead) { a->kill = 0; a->dead = 1; a->last_death = smz3_ws_ms(); return; }
        if (sm && a->survive && a->kill_frames && w[0x998] == 0x1b) { a->kill = 0; a->last_death = smz3_ws_ms(); return; }   /* her reserve is filling her up */
        if (!live) { a->kill_frames = 0; return; }
        if (a->kill_frames++ % 60 == 0) {
            if (a->kill_frames > 1 && sm && a->survive && rd16(w + 0x9c2) > 0) { a->kill = 0; a->last_death = smz3_ws_ms(); return; }
            a->kill_hp = w[0xf36d];
            if (sm) {
                w16(w + 0x9c2, 1);
                w[0xa50] = 255;
                if (!a->survive) w16(w + 0x9d6, 0);
            }
        }
        if (!sm && a->kill_frames % 60 == 15 && !w[0x37b] && w[0xf36d] == a->kill_hp) { w[0xf36d] = 0; w[0x373] = 8; }
        return;
    }
    if (dead && !a->dead && smz3_ws_ms() - a->last_death > 1000 && a->state == AP_CONNECTED) {
        char cause[96];
        SjBuf b = {0};
        a->last_death = smz3_ws_ms();
        a->last_death_time = wall();
        snprintf(cause, sizeof cause, "%s ran out of %s", player_name(a, a->slot), a->mode == SMZ_MODE_SM ? "energy." : "hearts.");
        sj_fmt(&b, "[{\"cmd\":\"Bounce\",\"tags\":[\"DeathLink\"],\"data\":{\"time\":%.6f,\"source\":", a->last_death_time);
        sj_quote(&b, player_name(a, a->slot));
        sj_fmt(&b, ",\"cause\":");
        sj_quote(&b, cause);
        sj_fmt(&b, "}}]");
        out_add(a, &b);
        sj_free(&b);
    }
    a->dead = dead;
}

static void sm_frame(SmzAp *a, uint8_t *w, uint8_t *s, size_t sn)
{
    int mode = w[0x998];
    if (sn < 0x4000 || rd16(s + 0x3064) != 0xcafe) return;   /* the ROM has not set its queues up */
    a->playing |= mode == 8;
    deaths(a, mode >= 0x13 && mode <= 0x1a, mode == 8, w);
    if (mode == 0x26 || mode == 0x27) { goal(a); return; }
    int rd = rd16(s + 0x2680), wr = rd16(s + 0x2682);
    if (wr <= 288 && rd < wr) {
        for (int i = rd; i < wr; i++) found(a, SM_LOC + (rd16(s + 0x2700 + i * 8 + 4) >> 3));
        if (a->saved == a->ver || !a->save) w16(s + 0x2680, wr);
    }
    int n = rd16(s + 0x2602);
    if (n >= a->nitems || a->state != AP_CONNECTED) return;
    if (n >= 384) { full(a); return; }
    const Item *it = &a->items[n];
    uint8_t *e = s + 0x2000 + n * 4;
    int remote = a->items_handling & 2 || it->loc < 0;
    w16(e, it->player > 0 && it->player <= 0xffff ? it->player : 0);
    e[2] = (uint8_t)(it->item - SM_ITEM);
    e[3] = remote ? it->loc >= 0 && it->player == a->slot ? (uint8_t)(it->loc - SM_LOC) : 0xff : 0;
    w16(s + 0x2602, n + 1);
}

static void smz3_frame(SmzAp *a, uint8_t *w, uint8_t *s, size_t sn)
{
    if (sn < 0x8000 || (a->new_queue && memcmp(s + 0x4d40, a->boot, sizeof a->boot))) return;
    int metroid = s[0x33fe] != 0;
    a->playing |= metroid ? w[0x998] == 8 : w[0x10] == 7 || w[0x10] == 9;
    if (metroid ? w[0x998] == 0x26 || w[0x998] == 0x27 : w[0x10] == 0x19 || w[0x10] == 0x1a) { goal(a); return; }
    uint8_t *q = s + 0x4000, *ptr = q + (a->new_queue ? 0xd3c : 0x680), *got = q + (a->new_queue ? 0xd38 : 0x602);
    int rd = rd16(ptr), wr = rd16(ptr + 2);
    if (wr <= (a->new_queue ? 1216 : 256) && rd < wr) {
        for (int i = rd; i < wr; i++) {
            size_t at = a->new_queue ? 0xda0 + (size_t)i * 2 : 0x704 + (size_t)i * 8;
            if (0x4000 + at + 2 > sn) break;
            int v = rd16(q + at), id = ((v & 0x7fff) >> 3) + (v & 0x8000 ? 256 : 0);
            found(a, SMZ3_LOC + (id >= 486 && id <= 492 ? id - 34 : id));
        }
        if (a->saved == a->ver || !a->save) w16(ptr, wr);
    }
    int n = rd16(got);
    if (n >= a->nitems || a->state != AP_CONNECTED) return;
    if (n >= (a->new_queue ? 0xd36 / 2 : 0x600 / 4)) { full(a); return; }
    const Item *it = &a->items[n];
    int who = it->player > 0 && it->player < 256 ? it->player : 0, id = (int)(it->item - SMZ3_ITEM);
    if (a->new_queue) { q[n * 2] = (uint8_t)who; q[n * 2 + 1] = (uint8_t)id; }
    else { w16(q + n * 4, who); w16(q + n * 4 + 2, id); }
    w16(got, n + 1);
}

static void z3_frame(SmzAp *a, uint8_t *w, uint8_t *s, size_t sn)
{
    int mode = w[0x10], play = mode == 7 || mode == 9 || mode == 0xb;
    uint8_t *sv = w + 0xf000;
    if (sn < 0x2016 || memcmp(s + 0x2000, a->name, NAME_LEN)) return;   /* the ROM writes its name there when it starts */
    a->playing |= play;
    deaths(a, mode == 0x12, play && !w[0x11], w);
    if (!play && mode != 0x19 && mode != 0x1a) return;
    if (sv[0x443]) goal(a);
    if (!play) return;
    int n = rd16(sv + 0x4d0);
    if (n < a->nitems && !sv[0x4d2] && a->state == AP_CONNECTED) {
        const Item *it = &a->items[n];
        w16(sv + 0x4d0, n + 1);
        sv[0x4d3] = (uint8_t)(it->player == a->slot || it->player < 0 ? 0 : it->player > 255 ? 255 : it->player);
        sv[0x4d2] = (uint8_t)it->item;
    }
    if (a->frame % 8) return;
    int room = rd16(sv + 0x4d4), now = sv[0x4d6] << 4;
    for (int i = 0; i < AP_Z3_LOCS_N; i++) {
        const ApZ3Loc *l = &AP_Z3_LOCS[i];
        int v = rd16(sv + l->off) & l->mask;
        if (l->kind == 1 && l->off / 2 == room) v |= now & l->mask;
        if (v) found(a, l->id);
        else if (a->collect && !l->no_collect) {
            Loc *k = loc_find(a, l->id);
            if (!k || k->sent != REMOTE || !k->checked || !k->other) continue;
            if (l->kind == 2) sv[l->off]++;
            else w16(sv + l->off, rd16(sv + l->off) | l->mask);
        }
    }
}

void smz_ap_frame(SmzAp *a, uint8_t *w, size_t wn, uint8_t *s, size_t sn)
{
    if (!a || !w || !s || wn < 0x20000) return;
    lock(a);
    a->frame++;
    if (a->mode == SMZ_MODE_SM) sm_frame(a, w, s, sn);
    else if (a->mode == SMZ_MODE_SMZ3) smz3_frame(a, w, s, sn);
    else z3_frame(a, w, s, sn);
    unlock(a);
}

/* ---- what hosts show ---- */

int smz_ap_state(SmzAp *a, char *why, size_t cap, int *field)
{
    lock(a);
    int s = a->state;
    if (why) snprintf(why, cap, "%s", a->why);
    if (field) *field = a->field;
    unlock(a);
    return s;
}

void smz_ap_retry(SmzAp *a) { lock(a); a->retry = 1; unlock(a); }

void smz_ap_counts(SmzAp *a, int *f, int *total, int *points, int *cost)
{
    int n = 0;
    lock(a);
    for (int i = 0; i < a->nlocs; i++) n += (a->locs[i].checked || a->locs[i].sent != REMOTE) && in_room(a, a->locs[i].id);
    if (f) *f = n;
    if (total) *total = a->total;
    if (points) *points = a->hint_points;
    if (cost) *cost = a->total * a->hint_cost / 100;
    unlock(a);
}

int smz_ap_players(SmzAp *a, ApPlayer *out, int max)
{
    int n = 0;
    lock(a);
    for (int me = 1; me >= 0; me--)
        for (int i = 0; i < a->npl; i++) {
            const Player *p = &a->pl[i];
            if (p->group || !p->slot || (p->slot == a->slot) != me) continue;
            if (n < max) {
                memcpy(out[n].name, p->name, sizeof p->name);
                memcpy(out[n].game, p->game, sizeof p->game);
                out[n].me = me; out[n].status = p->status;
            }
            n++;
        }
    unlock(a);
    return n;
}

int smz_ap_log(SmzAp *a, int i, char *out, size_t cap)
{
    lock(a);
    int ok = i >= 0 && i < AP_LOG && (unsigned)i < a->nlog;
    if (ok) snprintf(out, cap, "%s", a->log[(a->nlog - 1 - (unsigned)i) % AP_LOG]);
    unlock(a);
    return ok;
}

unsigned smz_ap_log_seq(SmzAp *a) { lock(a); unsigned n = a->nlog; unlock(a); return n; }

int smz_ap_notice(SmzAp *a, char *out, size_t cap, int *kind)
{
    lock(a);
    int ok = a->nnotice > 0;
    if (ok) {
        snprintf(out, cap, "%s", a->notice[0].t);
        *kind = a->notice[0].kind;
        memmove(a->notice, a->notice + 1, sizeof *a->notice * (size_t)--a->nnotice);
    }
    unlock(a);
    return ok;
}

void smz_ap_say(SmzAp *a, const char *text)
{
    char t[200];
    ap_clean(text, t, sizeof t);
    if (!t[0]) return;
    SjBuf b = {0};
    sj_fmt(&b, "[{\"cmd\":\"Say\",\"text\":");
    sj_quote(&b, t);
    sj_fmt(&b, "}]");
    lock(a);
    if (a->state == AP_CONNECTED) out_add(a, &b);
    unlock(a);
    sj_free(&b);
}

int smz_ap_deathlink(SmzAp *a) { lock(a); int d = a->mode == SMZ_MODE_SMZ3 ? -1 : a->set.deathlink == 1; unlock(a); return d; }

void smz_ap_set_deathlink(SmzAp *a, int on)
{
    lock(a);
    if (a->mode != SMZ_MODE_SMZ3 && a->set.deathlink != !!on) {
        a->set.deathlink = !!on; a->ver++;
        if (a->state == AP_CONNECTED) out_fmt(a, "[{\"cmd\":\"ConnectUpdate\",\"items_handling\":%d,\"tags\":[\"AP\"%s]}]", a->items_handling, on ? ",\"DeathLink\"" : "");
    }
    unlock(a);
}
