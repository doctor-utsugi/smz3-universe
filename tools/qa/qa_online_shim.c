/* LD_PRELOAD for tools/qa/online-modes.py: on the PC build's main thread (SDL_RenderPresent, menus and game alike) runs the
 * commands a test drops in $QA_DIR/cmd and writes their answers to $QA_DIR/out.
 *   w ADDR B..   work RAM bytes        wo ADDR MASK  work RAM |= MASK
 *   s ADDR B..   save RAM bytes        so ADDR MASK  save RAM |= MASK
 *   dump PATH    PATH.wram and PATH.sram
 *   ui PATH      the menu as text: screen, notice, status, race room, then every drawn text ("T x y text")
 * $QA_SYMS holds "name=hex,..." offsets from the executable's base (nm) of emu_wram, emu_sram, the SmzUi global "ui" and the
 * host's own boxes the menu dump reports: settings_active, welcome_active, padwiz_active, g_quit_ask, g_err_box. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "smz3_ui.h"

typedef uint8_t *(*memfn)(size_t *);
static uintptr_t base;
static uintptr_t sym(const char *name)   /* the symbol's address, 0 when $QA_SYMS does not name it */
{
    const char *s = getenv("QA_SYMS");
    size_t n = strlen(name);
    for (; s && *s; s = strchr(s, ',') ? strchr(s, ',') + 1 : NULL)
        if (!strncmp(s, name, n) && s[n] == '=') return base + strtoul(s + n + 1, NULL, 16);
    return 0;
}
static int first_object(struct dl_phdr_info *i, size_t s, void *d) { (void)s; (void)d; if (!base) base = i->dlpi_addr; return 1; }

static void hexbytes(uint8_t *m, size_t ml, char *t, int or_mask)
{
    unsigned long a = strtoul(t, &t, 16);
    while (*t) {
        while (*t == ' ') t++;
        if (!*t || *t == '\n') break;
        unsigned v = (unsigned)strtoul(t, &t, 16);
        if (m && a < ml) m[a] = or_mask ? (uint8_t)(m[a] | v) : (uint8_t)v;
        a++;
    }
}

static void put(FILE *o, const char *k, const char *v)
{
    fprintf(o, "%s=", k);
    for (; *v; v++) fputc(*v == '\n' ? ' ' : *v, o);
    fputc('\n', o);
}

static void ui_text(const char *path)
{
    const SmzUi *u = (const SmzUi *)sym("ui");
    FILE *f = fopen(path, "w");
    if (!f || !u) { if (f) fclose(f); return; }
    static const char *const BOX[3] = {"settings_active", "welcome_active", "padwiz_active"};
    for (int i = 0; i < 3; i++) { int (*fn)(void) = (int (*)(void))sym(BOX[i]); fprintf(f, "%s=%d\n", BOX[i], fn ? fn() : -1); }
    const int *qa = (const int *)sym("g_quit_ask");
    const char *eb = (const char *)sym("g_err_box");
    fprintf(f, "quit_ask=%d\n", qa ? *qa : -1);
    put(f, "err_box", eb ? eb : "");
    fprintf(f, "screen=%d\nback=%d\naction=%d\ngame_mode=%d\nhome_on=%d\n", u->screen, u->back, u->action, u->game_mode, u->home_on);
    fprintf(f, "home_cursor=%d\ngame_cursor=%d\nslot_cursor=%d\nmenu_cursor=%d\nmode_cursor=%d\nconfirm_cursor=%d\noptions_cursor=%d\ndaily_sel=%d\ndaily_cursor=%d\nonline_cursor=%d\n",
            u->home_cursor, u->game_cursor, u->slot_cursor, u->menu_cursor, u->mode_cursor, u->confirm_cursor, u->options_cursor, u->daily_sel, u->daily_cursor, u->online_cursor);
    fprintf(f, "race_cursor=%d\nrace_ask=%d\nrace_ask_leave=%d\nrace_paused=%s\nstart_cursor=%d\nkey_cursor=%d\nname=%s\n", u->race.cursor, u->race.ask, u->race.ask_leave, u->race.paused_code, u->start_cursor, u->key_cursor, u->name);
    put(f, "notice", u->notice);
    put(f, "status", u->status);
    put(f, "player", u->player);
    fprintf(f, "daily_loaded=%d\ndaily_window=%s\ndaily_state=%d\ndaily_goal=%s\n", u->daily.loaded, u->daily.window, (int)u->daily.state, u->daily.goal);
    const SmzRace *r = &u->race.room;
    fprintf(f, "race_on=%d\nrace_coop=%d\nrace_state=%d\nrace_code=%s\nrace_format=%s\nrace_n=%d\nrace_you=%s\nrace_end=%s\n",
            u->race.on, u->race.coop, r->state, r->code, r->format, r->n, r->you, r->end_why);
    for (int i = 0; i < r->n && i < RACE_MAX; i++)
        fprintf(f, "race_p%d=%s|%s|ready=%d|left=%d|place=%d|time=%lld|held=%d\n", i, r->p[i].pid, r->p[i].name, r->p[i].ready, r->p[i].left,
                r->p[i].place, (long long)r->p[i].time_ms, r->p[i].held);
    for (int i = 0; i < r->lines && i < RACE_LINES; i++) fprintf(f, "race_line=%d|%s|%s\n", r->line[i].kind, r->line[i].name, r->line[i].text);
    for (int i = 0; i < u->cmd_count && i < UI_MAX_CMDS; i++)
        if (u->cmd[i].text[0]) fprintf(f, "T %d %d %s\n", u->cmd[i].x, u->cmd[i].y, u->cmd[i].text);
    fclose(f);
}

static void run(const char *dir)
{
    char p[600], q[600], o[600], ot[600];
    snprintf(p, sizeof p, "%s/cmd", dir);
    snprintf(q, sizeof q, "%s/cmd.run", dir);
    if (rename(p, q)) return;
    if (!base) dl_iterate_phdr(first_object, NULL);
    size_t wl = 0, sl = 0;
    memfn wf = (memfn)sym("emu_wram"), sf = (memfn)sym("emu_sram");
    uint8_t *w = wf ? wf(&wl) : NULL, *s = sf ? sf(&sl) : NULL;
    snprintf(ot, sizeof ot, "%s/out.tmp", dir);
    snprintf(o, sizeof o, "%s/out", dir);
    FILE *f = fopen(q, "r"), *out = fopen(ot, "w");
    char line[4096], path[512];
    while (f && out && fgets(line, sizeof line, f)) {
        char c[16];
        if (sscanf(line, "%15s", c) != 1) continue;
        char *t = line + strlen(c);
        if (!strcmp(c, "w") || !strcmp(c, "wo")) { hexbytes(w, wl, t, c[1] == 'o'); fprintf(out, "ok %s wl=%zu\n", c, wl); }
        else if (!strcmp(c, "s") || !strcmp(c, "so")) { hexbytes(s, sl, t, c[1] == 'o'); fprintf(out, "ok %s sl=%zu\n", c, sl); }
        else if (!strcmp(c, "dump") && sscanf(t, "%511s", path) == 1) {
            char p2[600];
            snprintf(p2, sizeof p2, "%s.wram", path);
            FILE *d = fopen(p2, "wb");
            if (d) { if (w) fwrite(w, 1, wl, d); fclose(d); }
            snprintf(p2, sizeof p2, "%s.sram", path);
            d = fopen(p2, "wb");
            if (d) { if (s) fwrite(s, 1, sl, d); fclose(d); }
            fprintf(out, "ok dump %zu %zu\n", wl, sl);
        }
        else if (!strcmp(c, "ui") && sscanf(t, "%511s", path) == 1) { ui_text(path); fprintf(out, "ok ui\n"); }
        else fprintf(out, "unknown %s\n", c);
    }
    if (f) fclose(f);
    if (out) { fclose(out); rename(ot, o); }
    unlink(q);
}

void SDL_RenderPresent(void *r)
{
    static void (*real)(void *);
    if (!real) real = (void (*)(void *))dlsym(RTLD_NEXT, "SDL_RenderPresent");
    const char *d = getenv("QA_DIR");
    if (d) run(d);
    real(r);
}
