#if defined(_WIN32)
#include <windows.h>
#include <io.h>
#elif defined(__3DS__)
#include <dirent.h>
#elif !defined(__EMSCRIPTEN__)
#include <fcntl.h>
#include <unistd.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "smz3_run.h"

static const char *const MODE_IDS[SMZ_MODE_COUNT] = {"smz3", "z3", "sm"};

const char *smz_mode_id(int mode) { return mode > 0 && mode < SMZ_MODE_COUNT ? MODE_IDS[mode] : MODE_IDS[0]; }

int smz_mode_of(const char *id)
{
    if (!id || !*id) return SMZ_MODE_SMZ3;
    for (int i = 0; i < SMZ_MODE_COUNT; i++) if (!strcmp(id, MODE_IDS[i])) return i;
    return -1;
}

int smz_settings_mode(const char *json)
{
    const char *p = json ? strstr(json, "\"game\":\"") : NULL;
    if (!p) return SMZ_MODE_SMZ3;
    p += 8;
    char id[8];
    size_t n = strcspn(p, "\"");
    if (n >= sizeof id || p[n] != '"') return -1;
    memcpy(id, p, n);
    id[n] = 0;
    return smz_mode_of(id);
}

/* What was written reaches the disk itself before the file takes its name: a power cut could keep the name and lose the data. */
static int file_sync(FILE *f)
{
    if (fflush(f)) return -1;
#if defined(_WIN32)
    return _commit(_fileno(f));
#elif defined(__3DS__) || defined(__EMSCRIPTEN__)
    return 0;
#else
#ifdef F_FULLFSYNC
    if (fcntl(fileno(f), F_FULLFSYNC) == 0) return 0;   /* macOS: fsync alone stops at the drive's cache */
#endif
    return fsync(fileno(f));
#endif
}

int smz_file_whole(const char *path, size_t n)
{
#if defined(__3DS__)
    struct stat st;
    return !stat(path, &st) && (size_t)st.st_size == n;
#else
    (void)path; (void)n;
    return 1;
#endif
}

/* The folder's own record of the new name. Some file systems refuse it: the file is whole either way. */
static void folder_sync(const char *path)
{
#if !defined(_WIN32) && !defined(__3DS__) && !defined(__EMSCRIPTEN__)
    char dir[1040];
    if (snprintf(dir, sizeof dir, "%s", path) >= (int)sizeof dir) return;
    char *slash = strrchr(dir, '/');
    if (!slash) snprintf(dir, sizeof dir, ".");
    else slash[slash == dir] = 0;
    int fd = open(dir, O_RDONLY);
    if (fd < 0) return;
    fsync(fd);
    close(fd);
#else
    (void)path;
#endif
}

int smz_swap_in(const char *tmp, const char *path)
{
#if defined(_WIN32)
    return MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
#elif defined(__3DS__)
    char whole[1040];
    if (snprintf(whole, sizeof whole, "%s.new", path) >= (int)sizeof whole) return -1;
    remove(whole);
    if (rename(tmp, whole)) return -1;
    remove(path);
    return rename(whole, path) ? -1 : 0;
#else
    if (rename(tmp, path)) return -1;
    folder_sync(path);
    return 0;
#endif
}

void smz_swap_sweep(const char *dir)
{
#if defined(__3DS__)
    DIR *d = opendir(dir);
    if (!d) return;
    char left[8][600];   /* renamed after the listing; a cut leaves one, seldom two */
    int n = 0;
    for (struct dirent *e; n < 8 && (e = readdir(d));) {
        size_t l = strlen(e->d_name);
        if (l > 4 && !strcmp(e->d_name + l - 4, ".new") && snprintf(left[n], sizeof left[n], "%s/%s", dir, e->d_name) < (int)sizeof left[n]) n++;
    }
    closedir(d);
    for (int i = 0; i < n; i++) {
        char path[600];
        snprintf(path, sizeof path, "%.*s", (int)strlen(left[i]) - 4, left[i]);
        FILE *f = fopen(path, "rb");
        if (f) { fclose(f); remove(path); }   /* the new one is whole: the old one was about to go */
        rename(left[i], path);
    }
#else
    (void)dir;
#endif
}

int smz_file_put(const char *path, const void *data, size_t n)
{
    char tmp[1040];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return -1;
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    int ok = fwrite(data, 1, n, f) == n && file_sync(f) == 0;
    if (fclose(f) || !ok || !smz_file_whole(tmp, n) || smz_swap_in(tmp, path)) { remove(tmp); return -1; }
    return 0;
}

char *smz_run_text(const SmzRun *r, size_t *len)
{
    size_t cap = sizeof *r + 1024;
    char *t = malloc(cap);
    if (!t) return NULL;
    int n = snprintf(t, cap, "SMZRUN1\nid=%s\nmode=%s\nname=%s\nseed=%s\nrom=%s\ncreated=%lld\nplayed=%lld\nplay_ms=%lld\ngame=%d\nzc=%d\nzt=%d\nmc=%d\nmt=%d\nbm=%d\ncm=%d\nsms=%lld\nsz=%d\nsm=%d\ngoals=%s\nsettings=%s\n",
            r->id, smz_mode_id(r->mode), r->name, r->seed, r->rom_path, (long long)r->created, (long long)r->last_played, (long long)r->play_ms, r->game,
            r->zelda_cleared, r->zelda_total, r->metroid_cleared, r->metroid_total, r->boss_mask, r->crystal_mask, (long long)r->save_ms, r->save_zelda, r->save_metroid, r->goals, r->settings);
    if (n < 0 || (size_t)n >= cap) { free(t); return NULL; }
    *len = (size_t)n;
    return t;
}

int smz_run_save(const char *path, const SmzRun *r)
{
    size_t n;
    char *t = smz_run_text(r, &n);
    int e = t ? smz_file_put(path, t, n) : -1;
    free(t);
    return e;
}

static void copy(char *dst, size_t cap, const char *v) { snprintf(dst, cap, "%s", v); }

int smz_run_load(const char *path, SmzRun *r)
{
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    enum { LINE = 4200 };
    char *line = malloc(LINE);   /* not static: the PC loads runs on its sync threads too */
    memset(r, 0, sizeof *r);
    if (!line || !fgets(line, LINE, f) || strncmp(line, "SMZRUN1", 7)) { free(line); fclose(f); return -1; }
    int whole = 0, rules = 0;   /* settings= is the last line written and every line ends: a file cut short lacks one or the other */
    while (fgets(line, LINE, f)) {
        whole = strchr(line, '\n') != NULL;
        line[strcspn(line, "\r\n")] = 0;
        char *v = strchr(line, '=');
        if (!v) continue;
        *v++ = 0;
        if (!strcmp(line, "name")) copy(r->name, sizeof r->name, v);
        else if (!strcmp(line, "id")) copy(r->id, sizeof r->id, v);
        else if (!strcmp(line, "mode")) { if ((r->mode = smz_mode_of(v)) < 0) { free(line); fclose(f); return -1; } }   /* a game this build lacks */
        else if (!strcmp(line, "seed")) copy(r->seed, sizeof r->seed, v);
        else if (!strcmp(line, "rom")) copy(r->rom_path, sizeof r->rom_path, v);
        else if (!strcmp(line, "settings")) { copy(r->settings, sizeof r->settings, v); rules = 1; }
        else if (!strcmp(line, "created")) r->created = atoll(v);
        else if (!strcmp(line, "played")) r->last_played = atoll(v);
        else if (!strcmp(line, "play_ms")) r->play_ms = atoll(v);
        else if (!strcmp(line, "sms")) r->save_ms = atoll(v);
        else if (!strcmp(line, "sz")) r->save_zelda = atoi(v);
        else if (!strcmp(line, "sm")) r->save_metroid = atoi(v);
        else if (!strcmp(line, "game")) r->game = atoi(v);
        else if (!strcmp(line, "zc")) r->zelda_cleared = atoi(v);
        else if (!strcmp(line, "zt")) r->zelda_total = atoi(v);
        else if (!strcmp(line, "mc")) r->metroid_cleared = atoi(v);
        else if (!strcmp(line, "mt")) r->metroid_total = atoi(v);
        else if (!strcmp(line, "bm")) r->boss_mask = atoi(v);
        else if (!strcmp(line, "cm")) r->crystal_mask = atoi(v);
        else if (!strcmp(line, "goals")) copy(r->goals, sizeof r->goals, v);
    }
    free(line);
    fclose(f);
    return r->name[0] && whole && rules ? 0 : -1;
}

void smz_run_summary(const SmzRun *r, char *out, int cap)
{
    long long s = r->play_ms / 1000;
    if (r->mode == SMZ_MODE_Z3) { snprintf(out, cap, "Zelda %d/%d - %lld:%02lld:%02lld", r->zelda_cleared, r->zelda_total, s / 3600, s / 60 % 60, s % 60); return; }
    if (r->mode == SMZ_MODE_SM) { snprintf(out, cap, "Metroid %d/%d - %lld:%02lld:%02lld", r->metroid_cleared, r->metroid_total, s / 3600, s / 60 % 60, s % 60); return; }
    snprintf(out, cap, "Zelda %d/%d - Metroid %d/%d - %lld:%02lld:%02lld", r->zelda_cleared, r->zelda_total,
             r->metroid_cleared, r->metroid_total, s / 3600, s / 60 % 60, s % 60);
}

int smz_settings_ranked(const char *json)
{
    return json && (strstr(json, "\"ranked\":true") || strstr(json, "\"challenge\":true"));
}

int smz_run_rom_name(const char *json, const char *seed, char *out, int cap)
{
    static const char *const SKIP[] = {"\"seed\":\"", "\"mapMode\":\"", "\"screenFilter\":\"", "\"screenShape\":\"", "\"routeHelps\":\""};
    uint32_t h = 0x811C9DC5u;
    for (const char *p = json; *p;) {
        int skipped = 0;
        for (int i = 0; i < (int)(sizeof SKIP / sizeof SKIP[0]) && !skipped; i++) {
            size_t n = strlen(SKIP[i]);
            if (!strncmp(p, SKIP[i], n)) {
                const char *q = strchr(p + n, '"');
                if (!q) break;
                p = q + 1;
                if (*p == ',') p++;
                skipped = 1;
            }
        }
        if (!skipped && !strncmp(p, "\"ranked\":true,", 14)) { p += 14; continue; }   /* where the run is played, not what it is */
        int count = !strncmp(p, "\"helpCount\":", 12) ? 12 : !strncmp(p, "\"routeCount\":", 13) ? 13 : 0;
        if (!skipped && count) {       /* how many helps the player may ask for is a tracker option */
            p += count;
            while (*p >= '0' && *p <= '9') p++;
            if (*p == ',') p++;
            skipped = 1;
        }
        if (skipped) continue;
        h = (h ^ (uint8_t)*p++) * 0x01000193u;
    }
    int mode = smz_settings_mode(json);
    int n = snprintf(out, cap, "%s_%s_%08x.sfc", smz_mode_id(mode < 0 ? SMZ_MODE_SMZ3 : mode), seed, h);
    return n < cap ? n : -1;
}
