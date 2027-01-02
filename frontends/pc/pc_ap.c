#include "pc_ap.h"
#include "pc_gfx.h"
#include "pc_sfx.h"
#include "pc_store.h"
#include "../../core/ap/smz3_ap_run.h"
#include "smz3_utf8.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define RGB(r, g, b) ((SDL_Color){r, g, b, 255})
#define TEXT RGB(0xE8, 0xEC, 0xF2)
#define DIM RGB(0x9A, 0xA6, 0xB8)
#define ACCENT RGB(0xE9, 0xA2, 0x3B)
#define GREEN RGB(0x4C, 0xC3, 0x8A)
#define CYAN RGB(0x4F, 0xC3, 0xF7)
#define RED RGB(0xF0, 0x7A, 0x70)

static SmzAp *g_ap;
static int g_slot = -1, g_mode, g_joining;   /* the session's run, its game, and whether the join screen waits for it */
static char g_path[600];                     /* the run's kept file; the session's thread reads it */

static const char *kept_path(int slot) { return store_path("runs/slot%d.ap", slot + 1); }

static char *kept_read(int slot)
{
    size_t n;
    char *t = (char *)store_read(kept_path(slot), &n);
    if (t) t[n] = 0;
    return t;
}

/* There but unreadable: it may hold the run's checks, so nothing is written over it. */
static int kept_lost(int slot, const char *kept) { struct stat st; return !kept && !stat(kept_path(slot), &st); }

static int kept_save(void *u, const char *t, size_t n) { (void)u; return store_keep(g_path, t, n); }
static char *names_read(void *u, const char *key)
{
    (void)u;
    size_t n;
    char *t = (char *)store_read(store_path("apnames/%s.json", key), &n);
    if (t) t[n] = 0;
    return t;
}
static void names_write(void *u, const char *key, const char *t, size_t n) { (void)u; store_write(store_path("apnames/%s.json", key), t, n); }

static void session_open(int slot, int mode, const uint8_t *rom, size_t len)
{
    char *kept = kept_read(slot);
    ApOpen o = {mode, rom, len, kept, kept_save, names_read, names_write, NULL};
    snprintf(g_path, sizeof g_path, "%s", kept_path(slot));
    g_ap = kept_lost(slot, kept) ? NULL : smz_ap_open(&o);
    g_slot = slot; g_mode = mode;
    free(kept);
}

void ap_end(void)
{
    smz_ap_close(g_ap);
    g_ap = NULL;
    g_slot = -1; g_joining = 0;
}

int ap_on(void) { return g_ap != NULL; }

void ap_begin(int slot, const SmzRun *r, const uint8_t *rom, size_t len)
{
    if (g_ap && g_slot != slot) ap_end();
    if (!g_ap) session_open(slot, r->mode, rom, len);
    g_joining = 0;
}

void ap_frame(uint8_t *wram, size_t wn, uint8_t *sram, size_t sn)
{
    smz_ap_pump(g_ap);
    smz_ap_frame(g_ap, wram, wn, sram, sn);
}

/* ---- the menu ---- */

void ap_slot_fill(SmzUi *u, int i, const SmzRun *r)
{
    ApSettings s;
    char *kept = kept_read(i), where[80], day[24] = "";
    int found, total, goal;
    smz_ap_settings_parse(kept, &s);
    smz_ap_progress(kept, &found, &total, &goal);
    free(kept);
    time_t t = (time_t)(r->last_played / 1000), now = time(NULL);
    struct tm a = *localtime(&t), b = *localtime(&now);
    if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) snprintf(day, sizeof day, "played today");
    else strftime(day, sizeof day, a.tm_year == b.tm_year ? "%d %B" : "%d %B %Y", &a);
    snprintf(where, sizeof where, "%.36s%s%s", s.address, s.address[0] ? "  -  " : "", day);
    ui_set_slot_ap(u, i, where, found, total, goal);
}

static void join_screen(SmzUi *u, int slot)
{
    SmzRun r;
    if (store_run_load(slot + 1, &r)) { ui_ap_note(u, "that run cannot be read"); return; }
    ApSettings s;
    char *kept = kept_read(slot);
    smz_ap_settings_parse(kept, &s);
    free(kept);
    int dl = -1;
    if (r.mode != SMZ_MODE_SMZ3) {
        size_t n;
        uint8_t *rom = s.deathlink < 0 ? store_read(r.rom_path, &n) : NULL;
        dl = s.deathlink >= 0 ? s.deathlink : rom ? smz_ap_rom_deathlink(r.mode, rom, n) : 0;
        free(rom);
    }
    ui_ap_join(u, slot, r.name, s.address, s.password, dl);
}

static int settings_keep(const SmzUi *u, int slot)   /* 0 unless the address did not reach the disk */
{
    char *kept = kept_read(slot);
    if (kept_lost(slot, kept)) return 0;
    ApSettings s;
    snprintf(s.address, sizeof s.address, "%s", u->ap.address);
    snprintf(s.password, sizeof s.password, "%s", u->ap.password);
    s.deathlink = u->ap.deathlink;
    char *t = smz_ap_settings_text(kept, &s);
    int e = t ? store_keep(kept_path(slot), t, strlen(t)) : -1;
    free(t); free(kept);
    return e;
}

const char *ap_take_patch(SmzUi *u, const char *path)
{
    static char err[160];
    size_t n, len;
    ApPatchInfo info;
    uint8_t *z = store_read(path, &n), *sm = NULL, *z3 = NULL, *rom = NULL;
    char *kept = NULL;
    SmzRun run, old;
    int slot = -1, was = -2;
    err[0] = 0;
    if (!z) { snprintf(err, sizeof err, "cannot read that file"); goto out; }
    if (ap_patch_info(z, n, &info, err, sizeof err)) goto out;
    if ((info.mode != SMZ_MODE_Z3 && store_load_sm(&sm, err, sizeof err)) || (info.mode != SMZ_MODE_SM && store_load_z3(&z3, err, sizeof err))) {
        snprintf(err, sizeof err, info.mode == SMZ_MODE_SMZ3 ? "Add both ROMs first, then open it again" : info.mode == SMZ_MODE_SM ? "Add your Super Metroid ROM first" : "Add your A Link to the Past ROM first");
        goto out;
    }
    rom = smz_ap_run_make(z, n, sm, 3u << 20, z3, 1u << 20, &run, &len, &kept, err, sizeof err);
    if (!rom) goto out;
    was = store_thread_mode(info.mode);   /* the patch's game, whichever one the menu is on */
    for (int i = 1; i <= UI_SLOTS && slot < 0; i++) if (!store_run_load(i, &old) && smz_ap_run_is(&old) && !strcmp(old.settings, run.settings)) slot = i;
    if (slot < 0) {
        char name[64];
        slot = store_free_slot();
        if (slot < 1) { snprintf(err, sizeof err, "No free slot: delete a run first"); goto out; }
        smz_run_rom_name(run.settings, run.seed, name, sizeof name);
        snprintf(run.rom_path, sizeof run.rom_path, "%s", store_path("roms/%s", name));
        run.created = run.last_played = (int64_t)time(NULL) * 1000;
        store_run_delete(slot);   /* nothing of an older run in this slot */
        if (store_keep(run.rom_path, rom, len) || store_keep(kept_path(slot - 1), kept, strlen(kept)) || store_run_save(slot, &run)) {
            snprintf(err, sizeof err, "cannot write the run files");
            goto out;
        }
    } else {   /* the same patch again: its ROM comes back, its saves stay */
        if (old.rom_path[0]) store_keep(old.rom_path, rom, len);
        char *was_kept = kept_read(slot - 1), *moved = smz_ap_kept_moved(was_kept, kept);
        if (moved && !kept_lost(slot - 1, was_kept)) store_keep(kept_path(slot - 1), moved, strlen(moved));
        free(was_kept); free(moved);
    }
    if (g_ap) ap_end();
    if (u->game_mode != info.mode) ui_game_enter(u, info.mode);
    join_screen(u, slot - 1);
out:
    if (was != -2) store_thread_mode(was);
    free(z); free(sm); free(z3); free(rom); free(kept);
    if (err[0]) ui_ap_note(u, err);
    return err;
}

int ap_action(SmzUi *u, int what)
{
    int slot = u->ap.slot;
    if (what == AP_DO_PICK) join_screen(u, slot);
    else if (what == AP_DO_CANCEL) ap_end();
    else if (what == AP_DO_OFFLINE) { ap_end(); settings_keep(u, slot); return slot; }
    else if (what == AP_DO_JOIN) {
        SmzRun r;
        size_t n;
        ap_end();
        if (settings_keep(u, slot)) { ui_ap_fail(u, 0, "Not saved: is the disk full?"); return -1; }
        uint8_t *rom = store_run_load(slot + 1, &r) ? NULL : store_read(r.rom_path, &n);
        if (rom) session_open(slot, r.mode, rom, n);
        if (g_ap) g_joining = 1; else ui_ap_fail(u, 0, rom ? "This run's Archipelago file cannot be read" : "The run's ROM is missing: open its patch again");
        free(rom);
    }
    return -1;
}

int ap_menu_tick(SmzUi *u)
{
    if (!g_ap || !g_joining) return -1;
    char why[160];
    int field;
    smz_ap_pump(g_ap);
    int s = smz_ap_state(g_ap, why, sizeof why, &field);
    if (s == AP_CONNECTING) return -1;
    if (s == AP_CONNECTED) { g_joining = 0; return g_slot; }
    ap_end();
    ui_ap_fail(u, field == AP_WHY_ADDRESS ? 1 : field == AP_WHY_PASSWORD ? 2 : 0, why);
    return -1;
}

/* ---- in play ---- */

#define TOASTS 3
static struct { char t[96]; int kind; Uint32 until; } g_toast[TOASTS];
static int g_toasts;

static float px_width(void *u, const char *s) { return gfx_text_width(*(float *)u, s); }

static void box(float x, float y, float w, float h, float u)
{
    gfx_chamfer(x, y, w, h, 3 * u, RGB(0x25, 0x32, 0x4A));
    gfx_chamfer(x + u, y + u, w - 2 * u, h - 2 * u, 3 * u, (SDL_Color){0x0A, 0x0E, 0x15, 240});
}

void ap_hud(float gx, float gw, int wh, float top, int over)
{
    if (!g_ap) return;
    smz_ap_pump(g_ap);   /* with the game paused too */
    float u = wh / 720.0f, px = 20 * u;
    Uint32 now = SDL_GetTicks();
    while (g_toasts && now >= g_toast[0].until) memmove(g_toast, g_toast + 1, sizeof *g_toast * (size_t)--g_toasts);
    while (g_toasts < TOASTS && smz_ap_notice(g_ap, g_toast[g_toasts].t, sizeof g_toast[0].t, &g_toast[g_toasts].kind)) {
        g_toast[g_toasts++].until = now + 4500;
        sfx_play(SFX_TICK);
    }
    if (over) return;
    for (int i = 0; i < g_toasts; i++, top += 48 * u) {
        const char *head = g_toast[i].kind == 1 ? "Got" : g_toast[i].kind == 2 ? "Sent" : "";
        char t[96];
        snprintf(t, sizeof t, "%s", g_toast[i].t);
        float hw = head[0] ? gfx_text_width(px, head) + 12 * u : 0, tp = px, max = gw * 0.62f - hw, tw = gfx_text_width(tp, t);
        if (tw > max) { tp = fmaxf(px * 0.7f, px * max / tw); while (strlen(t) > 4 && gfx_text_width(tp, t) > max) t[smz_utf8_back(t, strlen(t) - 1)] = 0; tw = gfx_text_width(tp, t); }
        float w = tw + hw + 28 * u, x = gx + gw - w - 14 * u;
        Uint32 left = g_toast[i].until - now;
        gfx_fade(left < 400 ? left / 400.0f : 1);
        box(x, top, w, 40 * u, u);
        if (head[0]) gfx_text(x + 14 * u, top + 8 * u, px, g_toast[i].kind == 1 ? GREEN : CYAN, 0, head);
        gfx_text(x + 14 * u + hw, top + 8 * u + (px - tp) / 2, tp, TEXT, 0, t);
        gfx_fade(1);
    }
    char why[160], t[120];
    int s = smz_ap_state(g_ap, why, sizeof why, NULL);
    if (s == AP_CONNECTED) return;
    if (s == AP_REFUSED) snprintf(t, sizeof t, "Archipelago: %.80s", why); else snprintf(t, sizeof t, s == AP_RETRYING ? "Reconnecting" : "Connecting");
    float sp = 18 * u, w = gfx_text_width(sp, t) + 42 * u, y = wh - 52 * u;
    box(gx + 14 * u, y, w, 36 * u, u);
    gfx_chamfer(gx + 26 * u, y + 13 * u, 10 * u, 10 * u, 3 * u, s == AP_REFUSED ? RED : ACCENT);
    gfx_text(gx + 44 * u, y + 7 * u, sp, TEXT, 0, t);
}

static struct { char typed[96]; int phrase; } g_in;

static void log_row(float x, float y, float px, const char *row)
{
    static const SDL_Color COLOR[8] = {TEXT, TEXT, CYAN, GREEN, DIM, ACCENT, TEXT, DIM};
    char part[AP_LINE];
    int c = AP_C_TEXT;
    while (*row) {
        if ((unsigned char)*row < 8) { c = *row++; continue; }
        size_t n = 0;
        while (row[n] && (unsigned char)row[n] >= 8) n++;
        snprintf(part, sizeof part, "%.*s", (int)n, row);
        gfx_text(x, y, px, COLOR[c], 0, part);
        x += gfx_text_width(px, part);
        row += n;
    }
}

void ap_tab(float x, float y, float w, float bottom, float u, int touch)
{
    if (!g_ap) return;
    static ApPlayer pl[64];
    char why[160], t[200];
    int s = smz_ap_state(g_ap, why, sizeof why, NULL), found, total, points, cost, n = smz_ap_players(g_ap, pl, 64), dl = smz_ap_deathlink(g_ap);
    smz_ap_counts(g_ap, &found, &total, &points, &cost);
    float lw = w * 0.36f, rx = x + lw + 14 * u, rw = w - lw - 14 * u, iy = bottom - 44 * u, h = touch ? bottom - y : iy - y - 12 * u, px = 20 * u, line = 26 * u;
    SDL_Color panel = RGB(0x14, 0x1B, 0x27);
    gfx_chamfer(x, y, lw, h, 4 * u, panel);
    gfx_chamfer(rx, y, rw, h, 4 * u, panel);
    float py = y + 12 * u, in = x + 14 * u, right = x + lw - 14 * u;
    gfx_chamfer(in, py + 7 * u, 10 * u, 10 * u, 3 * u, s == AP_CONNECTED ? GREEN : s == AP_REFUSED ? RED : ACCENT);
    gfx_text(in + 18 * u, py, px, TEXT, 0, s == AP_CONNECTED ? "Connected" : s == AP_REFUSED ? "Not connected" : s == AP_RETRYING ? "Reconnecting" : "Connecting");
    py += 30 * u;
    if (s != AP_CONNECTED && why[0]) {
        float sp = 16 * u;
        char rows[3][AP_LINE];
        int k = smz_ap_wrap(why, lw - 28 * u, px_width, &sp, rows, 3);
        for (int i = 0; i < k; i++, py += 20 * u) gfx_text(in, py, sp, s == AP_REFUSED ? RED : DIM, 0, rows[i] + 1);
        py += 6 * u;
    }
    float foot = y + h - 34 * u;
    int shown = 0;
    for (int i = 0; i < n && i < 64 && py + 48 * u < foot; i++, shown++, py += 52 * u) {
        const ApPlayer *p = &pl[i];
        if (i) gfx_rect(in, py - 5 * u, lw - 28 * u, u, RGB(0x25, 0x32, 0x4A));
        if (p->me) snprintf(t, sizeof t, total ? "%d / %d" : "%d", found, total);
        else snprintf(t, sizeof t, "%s", p->status == 30 ? "goal" : p->status == 20 ? "playing" : p->status == 10 ? "ready" : p->status ? "here" : "");
        gfx_text(right, py, 18 * u, p->status == 30 ? GREEN : p->me ? TEXT : DIM, 2, t);
        float max = lw - 40 * u - gfx_text_width(18 * u, t);
        snprintf(t, sizeof t, "%s", p->name);
        while (strlen(t) > 1 && gfx_text_width(px, t) > max) t[smz_utf8_back(t, strlen(t) - 1)] = 0;
        gfx_text(in, py, px, p->me ? ACCENT : p->status == 30 ? GREEN : TEXT, 0, t);
        gfx_text(in, py + 24 * u, 15 * u, DIM, 0, p->game);
    }
    if (shown < n) snprintf(t, sizeof t, "and %d more", n - shown);
    else snprintf(t, sizeof t, "%s%d hint points", dl < 0 || touch ? "" : dl ? "DeathLink on  -  " : "DeathLink off  -  ", points);
    if (total || n) gfx_text(in, foot + 6 * u, 16 * u, DIM, 0, t);

    /* the log, the newest line at the bottom */
    float ly = y + h - 12 * u;
    int any = 0;
    for (int i = 0; i < AP_LOG; i++) {
        char l[AP_LINE], rows[5][AP_LINE];
        if (!smz_ap_log(g_ap, i, l, sizeof l)) break;
        int k = smz_ap_wrap(l, rw - 28 * u, px_width, &px, rows, 5);
        if (ly - k * line < y + 6 * u) break;
        ly -= k * line;
        for (int r = 0; r < k; r++) log_row(rx + 14 * u, ly + r * line, px, rows[r]);
        ly -= 4 * u; any = 1;
    }
    if (!any) gfx_text(rx + 14 * u, y + 12 * u, px, DIM, 0, "Items, hints and messages show here");

    if (touch) return;
    if (s != AP_CONNECTED) snprintf(t, sizeof t, "No connection: checks are sent when it is back");
    else if (g_in.typed[0]) snprintf(t, sizeof t, "> %s_", g_in.typed);
    else snprintf(t, sizeof t, "<  %s  >     or type a message", ap_phrase());
    gfx_chamfer(x, iy, w, 40 * u, 4 * u, s == AP_CONNECTED ? ACCENT : RGB(0x25, 0x32, 0x4A));
    gfx_chamfer(x + 2 * u, iy + 2 * u, w - 4 * u, 36 * u, 3 * u, panel);
    gfx_text(x + 14 * u, iy + 8 * u, px, s != AP_CONNECTED ? DIM : g_in.typed[0] ? TEXT : ACCENT, 0, t);
}

const char *ap_phrase(void)
{
    int n;
    const char *const *ph = smz_ap_phrases(g_mode, &n);
    return ph[g_in.phrase % n];
}

void ap_phrase_step(int d)
{
    int n;
    smz_ap_phrases(g_mode, &n);
    g_in.phrase = (g_in.phrase % n + (d < 0 ? n - 1 : 1)) % n;
    sfx_play(SFX_MOVE);
}

int ap_deathlink(void) { return g_ap ? smz_ap_deathlink(g_ap) : -1; }
void ap_deathlink_flip(void) { int d = ap_deathlink(); if (d >= 0) { smz_ap_set_deathlink(g_ap, !d); sfx_play(SFX_SELECT); } }

static void send(const char *t)
{
    if (smz_ap_state(g_ap, NULL, 0, NULL) != AP_CONNECTED) { smz_ap_retry(g_ap); sfx_play(SFX_SELECT); return; }
    smz_ap_say(g_ap, t);
    sfx_play(SFX_CONFIRM);
}

void ap_phrase_send(void) { send(ap_phrase()); }

int ap_tab_key(SDL_Keycode k)
{
    size_t n = strlen(g_in.typed);
    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { send(n ? g_in.typed : ap_phrase()); g_in.typed[0] = 0; }
    else if (k == SDLK_BACKSPACE) { if (n) g_in.typed[smz_utf8_back(g_in.typed, n - 1)] = 0; }
    else if (k == SDLK_UP || k == SDLK_DOWN) ap_phrase_step(k == SDLK_UP ? -1 : 1);
    else if (k == SDLK_F2) ap_deathlink_flip();
    else return k != SDLK_ESCAPE && k != SDLK_TAB && k != SDLK_LEFT && k != SDLK_RIGHT && k != SDLK_F11;   /* letters are typing, not shortcuts */
    return 1;
}

int ap_tab_pad(int b)
{
    if (b == SDL_CONTROLLER_BUTTON_A) ap_phrase_send();
    else if (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT || b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT || b == SDL_CONTROLLER_BUTTON_DPAD_UP || b == SDL_CONTROLLER_BUTTON_DPAD_DOWN)
        ap_phrase_step(b == SDL_CONTROLLER_BUTTON_DPAD_LEFT || b == SDL_CONTROLLER_BUTTON_DPAD_UP ? -1 : 1);
    else if (b == SDL_CONTROLLER_BUTTON_X) ap_deathlink_flip();
    else return 0;
    return 1;
}

void ap_typed(const char *text)
{
    size_t n = strlen(g_in.typed);
    while (*text) {
        const char *at = text;
        unsigned cp = smz_utf8_next(&text);
        size_t k = (size_t)(text - at);
        if (cp < 0x20 || cp == 0x7F) continue;
        if (n + k + 1 >= sizeof g_in.typed) break;
        memcpy(g_in.typed + n, at, k);
        n += k;
    }
    g_in.typed[n] = 0;
}
