#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <dirent.h>
#include <pthread.h>
#include "pc_compat.h"
#ifndef _WIN32
#include <pwd.h>
#include <strings.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include "pc_store.h"
#include "pc_ap.h"
#include "../../core/ap/smz3_ap_run.h"
#include "pc_ips.h"
#include "smz3_md5.h"
#include "smz3_sync.h"

static void mkdirs(const char *path)
{
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++)
        if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
}

/* The folder of the running program ("" when unknown). */
const char *store_exe_dir(void)
{
    static char exe[512];
    if (exe[0]) return exe;
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, exe, sizeof exe - 1);
    for (DWORD i = 0; i < n; i++) if (exe[i] == '\\') exe[i] = '/';
#elif defined(__APPLE__)
    uint32_t sz = sizeof exe - 1;
    ssize_t n = _NSGetExecutablePath(exe, &sz) == 0 ? (ssize_t)strlen(exe) : -1;
#else
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
#endif
    if (n <= 0) { exe[0] = 0; return exe; }
    exe[n] = 0;
    char *slash = strrchr(exe, '/');
    if (slash) *slash = 0;
    return exe;
}

const char *store_dir(void)
{
    static char dir[768];
    if (dir[0]) return dir;
    char exe[512];
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, exe, sizeof exe - 1);
    for (DWORD i = 0; i < n; i++) if (exe[i] == '\\') exe[i] = '/';
#elif defined(__APPLE__)
    uint32_t sz = sizeof exe - 1;
    ssize_t n = _NSGetExecutablePath(exe, &sz) == 0 ? (ssize_t)strlen(exe) : -1;
#else
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
#endif
    if (n > 0) {
        exe[n] = 0;
        char *slash = strrchr(exe, '/');
        if (slash) {
            *slash = 0;
            char marker[600];
            snprintf(marker, sizeof marker, "%s/portable.txt", exe);
            if (access(marker, F_OK) == 0) { snprintf(dir, sizeof dir, "%s/data", exe); return dir; }
        }
    }
#ifdef _WIN32
    const char *appdata = getenv("APPDATA");
    if (appdata && *appdata) {
        snprintf(dir, sizeof dir, "%s/smz3", appdata);
        for (char *c = dir; *c; c++) if (*c == '\\') *c = '/';
        return dir;
    }
#endif
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (xdg && xdg[0] != '/') xdg = NULL;   /* the XDG spec ignores relative paths */
#ifndef _WIN32
    if (!(home && *home)) { struct passwd *pw = getpwuid(getuid()); if (pw && pw->pw_dir) home = pw->pw_dir; }   /* launchers that drop HOME */
#endif
#ifdef __APPLE__
    if (!(xdg && *xdg)) { snprintf(dir, sizeof dir, "%s/Library/Application Support/smz3", home ? home : "."); return dir; }
#endif
    if (xdg && *xdg) snprintf(dir, sizeof dir, "%s/smz3", xdg);
    else snprintf(dir, sizeof dir, "%s/.local/share/smz3", home ? home : ".");
    return dir;
}

static int store_mode;   /* SMZ_MODE_*: whose runs the run paths reach */
static _Thread_local int thread_mode = -1;   /* a thread bound to one game (store_thread_mode), -1 follows store_mode */

void store_set_mode(int mode) { store_mode = mode; }
int store_thread_mode(int mode) { int was = thread_mode; thread_mode = mode; return was; }
int store_get_mode(void) { return thread_mode >= 0 ? thread_mode : store_mode; }

const char *store_path(const char *fmt, ...)
{
    static _Thread_local char path[1024];   /* one per thread: the online requests run beside the menu */
    char rel[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(rel, sizeof rel, fmt, ap);
    va_end(ap);
    /* SMZ3 keeps runs/ as it always was; the other games get runs/<id>/, all but the files of the install itself */
    int mode = store_get_mode();
    if (mode && !strncmp(rel, "runs/", 5) && strcmp(rel, "runs/install_id") && strcmp(rel, "runs/player.txt"))
        snprintf(path, sizeof path, "%s/runs/%s/%s", store_dir(), smz_mode_id(mode), rel + 5);
    else snprintf(path, sizeof path, "%s/%s", store_dir(), rel);
    mkdirs(path);
    return path;
}

static int lost;   /* a write failed and nobody was told yet */
int store_lost(void) { return __sync_lock_test_and_set(&lost, 0); }

static int put(const char *path, const void *data, size_t len)
{
    int e = smz_file_put(path, data, len);
    if (e) { fprintf(stderr, "could not save %s\n", path); __sync_lock_test_and_set(&lost, 1); }
    return e;
}

#ifdef __EMSCRIPTEN__
/* The files are in memory there; web_store_save commits them together in one transaction of the browser's database */
int store_later(const char *path, const void *data, size_t len) { return put(path, data, len); }
int store_keep(const char *path, const void *data, size_t len) { return put(path, data, len); }
void store_settle(void) {}
static void later_wait(const char *path) { (void)path; }
#else
typedef struct Later { struct Later *next; int *result; size_t len; char path[1024]; uint8_t data[]; } Later;
static pthread_mutex_t later_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t later_more = PTHREAD_COND_INITIALIZER, later_done = PTHREAD_COND_INITIALIZER;
static Later *later_first;   /* the one being written stays first until it is on the disk */
static int later_runs;
#define LATER_WAITS 1   /* no result yet */

static void *later_thread(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&later_lock);
    for (;;) {
        while (!later_first) pthread_cond_wait(&later_more, &later_lock);
        Later *l = later_first;
        pthread_mutex_unlock(&later_lock);
        int e = put(l->path, l->data, l->len);
        pthread_mutex_lock(&later_lock);
        if (l->result) *l->result = e;
        later_first = l->next;
        free(l);
        pthread_cond_broadcast(&later_done);
    }
    return NULL;
}

/* Until no write of path is left, or none at all with NULL */
static void later_wait(const char *path)
{
    pthread_mutex_lock(&later_lock);
    for (Later *l = later_first; l;) {
        if (path && strcmp(l->path, path)) { l = l->next; continue; }
        pthread_cond_wait(&later_done, &later_lock);
        l = later_first;
    }
    pthread_mutex_unlock(&later_lock);
}

void store_settle(void) { later_wait(NULL); }

/* One thread writes them all, so two writes of a path never share its .tmp. With result, waits for the write's own. */
static int later_add(const char *path, const void *data, size_t len, int *result)
{
    Later *l = strlen(path) < sizeof l->path ? malloc(sizeof *l + len) : NULL;
    if (!l) { later_wait(path); return put(path, data, len); }
    l->next = NULL; l->result = result; l->len = len;
    strcpy(l->path, path);
    memcpy(l->data, data, len);
    pthread_mutex_lock(&later_lock);
    if (!later_runs) {
        pthread_t t;
        if (pthread_create(&t, NULL, later_thread, NULL)) { pthread_mutex_unlock(&later_lock); free(l); return put(path, data, len); }
        pthread_detach(t);
        later_runs = 1;
        atexit(store_settle);
    }
    Later **end = &later_first;
    while (*end) end = &(*end)->next;
    *end = l;
    pthread_cond_signal(&later_more);
    while (result && *result == LATER_WAITS) pthread_cond_wait(&later_done, &later_lock);
    pthread_mutex_unlock(&later_lock);
    return result ? *result : 0;
}

int store_later(const char *path, const void *data, size_t len) { return later_add(path, data, len, NULL); }
int store_keep(const char *path, const void *data, size_t len) { int e = LATER_WAITS; return later_add(path, data, len, &e); }
#endif

typedef struct Must { struct Must *next; size_t len; char path[1024]; uint8_t data[]; } Must;
static Must *must_first;

void store_must_drop(const char *path)
{
    for (Must **m = &must_first; *m;) {
        if (strcmp((*m)->path, path)) { m = &(*m)->next; continue; }
        Must *gone = *m;
        *m = gone->next;
        free(gone);
    }
}

int store_must(const char *path, const void *data, size_t len)
{
    store_must_drop(path);
    if (!must_first && store_keep(path, data, len) == 0) return 0;
    Must *m = strlen(path) < sizeof m->path ? malloc(sizeof *m + len) : NULL, **end = &must_first;
    if (!m) return -1;
    m->next = NULL; m->len = len;
    strcpy(m->path, path);
    memcpy(m->data, data, len);
    while (*end) end = &(*end)->next;
    *end = m;
    return -1;
}

int store_must_waits(void) { return must_first != NULL; }

int store_must_again(void)
{
    if (!must_first) return 0;
    store_settle();   /* never two writes of one path at once */
    while (must_first) {
        Must *m = must_first;
        if (smz_file_put(m->path, m->data, m->len)) return 0;   /* told when it failed first */
        must_first = m->next;
        free(m);
    }
    return 1;
}

uint8_t *store_read(const char *path, size_t *len)
{
    later_wait(path);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

int store_write(const char *path, const void *data, size_t len)
{
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    int ok = fwrite(data, 1, len, f) == len;
    ok = fclose(f) == 0 && ok;
#ifdef _WIN32
    /* rename() refuses to replace an existing file on Windows */
    if (ok && MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 0;
    remove(tmp);
    return -1;
#else
    return ok && rename(tmp, path) == 0 ? 0 : -1;
#endif
}

/* base/<stem>.sfc or .smc in any case (copied in by hand on a case-sensitive file system); 0 when found. */
static int base_copy(const char *stem, char out[512])
{
    char dir[1024];
    snprintf(dir, sizeof dir, "%s/base", store_dir());
    DIR *d = opendir(dir);
    if (!d) return -1;
    size_t sl = strlen(stem);
    struct dirent *e;
    int found = -1;
    while (found && (e = readdir(d)))
        if (strlen(e->d_name) == sl + 4 && !strncasecmp(e->d_name, stem, sl) && (!strcasecmp(e->d_name + sl, ".sfc") || !strcasecmp(e->d_name + sl, ".smc"))) {
            snprintf(out, 512, "%s/%s", dir, e->d_name);
            found = 0;
        }
    closedir(d);
    return found;
}

void store_roms_get(char sm[512], char z3[512])
{
    sm[0] = z3[0] = 0;
    size_t n;
    char *t = (char *)store_read(store_path("config.txt"), &n);
    if (t) {
        t[n] = 0;
        for (char *line = strtok(t, "\n"); line; line = strtok(NULL, "\n")) {
            if (!strncmp(line, "sm=", 3)) snprintf(sm, 512, "%s", line + 3);
            else if (!strncmp(line, "z3=", 3)) snprintf(z3, 512, "%s", line + 3);
        }
        free(t);
    }
    /* base/ copied in by hand, or config.txt naming files that moved (another home, an old install): the kept copies count */
    if (!sm[0] || access(sm, F_OK)) base_copy("supermetroid", sm);
    if (!z3[0] || access(z3, F_OK)) base_copy("alttp", z3);
}

void store_roms_set(const char *sm, const char *z3)
{
    char text[1100], a[PATH_MAX], b[PATH_MAX];
    int n = snprintf(text, sizeof text, "sm=%s\nz3=%s\n", realpath(sm, a) ? a : sm, realpath(z3, b) ? b : z3);
    store_keep(store_path("config.txt"), text, (size_t)n);
}

static uint8_t *load_rom(const char *path, size_t want, const char *md5, const char *what, char *err, size_t errcap)
{
    size_t n;
    uint8_t *rom = path && *path ? store_read(path, &n) : NULL;
    if (!rom) { snprintf(err, errcap, "cannot read the %s ROM (%s)", what, path && *path ? path : "path not set"); return NULL; }
    uint8_t *start = rom;
    if (n % 0x8000 == 0x200) { start += 0x200; n -= 0x200; }
    char hex[33];
    if (n != want) { snprintf(err, errcap, "the %s ROM has the wrong size", what); free(rom); return NULL; }
    smz_md5_hex(start, n, hex);
    if (strcmp(hex, md5)) { snprintf(err, errcap, "the %s ROM is not the revision the randomizer needs (md5 %s)", what, hex); free(rom); return NULL; }
    uint8_t *out = malloc(n);
    memcpy(out, start, n);
    free(rom);
    return out;
}

int store_load_sm(uint8_t **sm, char *err, size_t errcap)
{
    char smp[512], z3p[512];
    store_roms_get(smp, z3p);
    *sm = load_rom(smp, 0x300000, SMZ_MD5_SM, "Super Metroid (JU)", err, errcap);
    char kept[512];
    if (!*sm && !base_copy("supermetroid", kept) && strcmp(kept, smp)) *sm = load_rom(kept, 0x300000, SMZ_MD5_SM, "Super Metroid (JU)", err, errcap);   /* config.txt names a wrong file: the kept copy */
    return *sm ? 0 : -1;
}

int store_load_z3(uint8_t **z3, char *err, size_t errcap)
{
    char smp[512], z3p[512];
    store_roms_get(smp, z3p);
    *z3 = load_rom(z3p, 0x100000, SMZ_MD5_Z3, "A Link to the Past (JP v1.0)", err, errcap);
    char kept[512];
    if (!*z3 && !base_copy("alttp", kept) && strcmp(kept, z3p)) *z3 = load_rom(kept, 0x100000, SMZ_MD5_Z3, "A Link to the Past (JP v1.0)", err, errcap);
    return *z3 ? 0 : -1;
}

int store_load_base(uint8_t **sm, uint8_t **z3, char *err, size_t errcap)
{
    if (store_load_sm(sm, err, errcap)) return -1;
    if (store_load_z3(z3, err, errcap)) { free(*sm); *sm = NULL; return -1; }
    return 0;
}

const uint8_t *store_ips(void *user, const char *name, size_t *len)
{
    (void)user;
    for (const PcIps *p = PC_IPS; p->name; p++)
        if (!strcmp(p->name, name)) { *len = p->len; return p->data; }
    return NULL;
}

static char mode_letter(int mode) { return mode == SMZ_MODE_SM ? 'm' : mode == SMZ_MODE_Z3 ? 'z' : 's'; }

/* A run made before the sync keeps the id its world goal reports already used; a new one gets a UUID. */
int store_run_load(int slot, SmzRun *r)
{
    if (smz_run_load(store_path("runs/slot%d.run", slot), r)) return -1;
    if (!r->id[0]) {
        snprintf(r->id, sizeof r->id, "%c%d-%lld", mode_letter(store_get_mode()), slot, (long long)r->created);
        store_run_save(slot, r);
    }
    return 0;
}

static int run_put(int slot, const SmzRun *r, int (*write)(const char *, const void *, size_t))
{
    SmzRun c = *r;
    if (!c.id[0]) {
        uint64_t e = (uint64_t)time(NULL) * 1000003u ^ (uint64_t)(uintptr_t)&c ^ (uint64_t)clock() << 20 ^ (uint64_t)slot << 40;
        smz_sync_new_id(mode_letter(r->mode), e, c.id);
    }
    size_t n;
    char *t = smz_run_text(&c, &n);
    int e = t ? write(store_path("runs/slot%d.run", slot), t, n) : -1;
    free(t);
    return e;
}

int store_run_save(int slot, const SmzRun *r) { return run_put(slot, r, store_keep); }
int store_run_later(int slot, const SmzRun *r) { return run_put(slot, r, store_later); }

void store_run_delete(int slot)
{
    SmzRun r;
    store_settle();
    store_must_drop(store_path("runs/slot%d.finish", slot));
    store_must_drop(store_path("runs/slot%d.proof", slot));
    if (store_run_load(slot, &r) == 0 && r.rom_path[0]) remove(r.rom_path);
    remove(store_path("runs/slot%d.run", slot));
    remove(store_path("runs/slot%d.srm", slot));
    remove(store_path("runs/slot%d.state", slot));
    remove(store_path("runs/slot%d.help", slot));
    remove(store_path("runs/slot%d.route", slot));
    remove(store_path("runs/slot%d.ap", slot));
    remove(store_path("runs/slot%d.discovery", slot));
    remove(store_path("runs/slot%d.sync", slot));
    remove(store_path("runs/slot%d.xother", slot));
    for (int q = 1; q <= 4; q++) {   /* the quick states (QSLOTS): a new run here must not load the old one's */
        remove(store_path("runs/slot%d.q%d.state", slot, q));
        remove(store_path("runs/slot%d.q%d.goals", slot, q));
    }
}

int store_free_slot(void)
{
    for (int i = 1; i <= UI_SLOTS; i++) if (access(store_path("runs/slot%d.run", i), F_OK) != 0) return i;
    return -1;
}

void store_fill_slots(SmzUi *u)
{
    ui_set_slot_count(u, UI_SLOTS);
    for (int i = 0; i < UI_SLOTS; i++) {
        SmzRun r;
        if (store_run_load(i + 1, &r) != 0) { ui_set_slot(u, i, 0, "", ""); continue; }
        char sum[48];
        smz_run_summary(&r, sum, sizeof sum);
        ui_set_slot(u, i, 1, r.name, sum);
        ui_set_slot_stats(u, i, r.zelda_cleared, r.zelda_total, r.metroid_cleared, r.metroid_total, r.play_ms, r.game, r.boss_mask, r.crystal_mask);
        ui_set_slot_rules(u, i, r.settings);
        if (smz_ap_run_is(&r)) ap_slot_fill(u, i, &r);
    }
}
