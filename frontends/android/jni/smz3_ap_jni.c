/* An Archipelago run on Android (docs/PLAN_ARCHIPELAGO.md): the menu's process tries the room, the game's one keeps the
 * session and runs it after each frame. Texts of the room cross as UTF-8 bytes: JNI strings do not take every name. */
#include <jni.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "smz3_ap_run.h"
#include "smz3_run.h"

#define NATIVE(name) Java_com_swordfish_lemuroid_app_shared_game_viewmodel_Smz3Native_##name

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;   /* opening and closing against the frame and the views */
static SmzAp *g_ap;
static int g_mode;
static char g_path[512], g_names[512];

static jbyteArray bytes(JNIEnv *env, const void *p, size_t n)
{
    jbyteArray a = (*env)->NewByteArray(env, (jsize)n);
    if (a) (*env)->SetByteArrayRegion(env, a, 0, (jsize)n, p);
    return a;
}

/* A malloc'd copy with a NUL after it; NULL for a null array */
static char *copy_of(JNIEnv *env, jbyteArray a, size_t *n)
{
    if (n) *n = 0;
    if (!a) return NULL;
    jsize len = (*env)->GetArrayLength(env, a);
    char *t = malloc((size_t)len + 1);
    if (!t) return NULL;
    (*env)->GetByteArrayRegion(env, a, 0, len, (jbyte *)t);
    t[len] = 0;
    if (n) *n = (size_t)len;
    return t;
}

static char *file_read(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *t = n >= 0 ? malloc((size_t)n + 1) : NULL;
    if (t && fread(t, 1, (size_t)n, f) != (size_t)n) { free(t); t = NULL; }
    if (t) t[n] = 0;
    fclose(f);
    return t;
}

static int file_write(const char *path, const char *t, size_t n)
{
    return smz_file_put(path, t, n);
}

static int kept_save(void *u, const char *t, size_t n) { (void)u; return file_write(g_path, t, n); }

static char *names_read(void *u, const char *key)
{
    (void)u;
    char p[640];
    snprintf(p, sizeof p, "%s/%s.json", g_names, key);
    return file_read(p);
}

static void names_write(void *u, const char *key, const char *t, size_t n)
{
    (void)u;
    char p[640];
    mkdir(g_names, 0700);
    snprintf(p, sizeof p, "%s/%s.json", g_names, key);
    file_write(p, t, n);
}

/* "mode\tplayer", or "-1\treason" when the file is no patch of these games */
JNIEXPORT jbyteArray JNICALL NATIVE(apInfo)(JNIEnv *env, jclass cls, jbyteArray patch)
{
    size_t n;
    uint8_t *z = (uint8_t *)copy_of(env, patch, &n);
    ApPatchInfo info;
    char err[160] = "no memory", out[320];
    if (z && !ap_patch_info(z, n, &info, err, sizeof err)) snprintf(out, sizeof out, "%d\t%s", info.mode, info.player);
    else snprintf(out, sizeof out, "-1\t%s", err);
    free(z);
    return bytes(env, out, strlen(out));
}

/* The run of a patch: {ROM, name, settings, the text kept beside it}, or {the reason} */
JNIEXPORT jobjectArray JNICALL NATIVE(apMake)(JNIEnv *env, jclass cls, jbyteArray patch, jbyteArray sm, jbyteArray z3)
{
    size_t n, sn, zn, len = 0;
    char err[160] = "no memory", *kept = NULL;
    SmzRun run;
    uint8_t *z = (uint8_t *)copy_of(env, patch, &n), *s = (uint8_t *)copy_of(env, sm, &sn), *l = (uint8_t *)copy_of(env, z3, &zn);
    uint8_t *rom = z ? smz_ap_run_make(z, n, s, sn, l, zn, &run, &len, &kept, err, sizeof err) : NULL;
    jobjectArray out = (*env)->NewObjectArray(env, rom ? 4 : 1, (*env)->FindClass(env, "[B"), NULL);
    if (!rom) (*env)->SetObjectArrayElement(env, out, 0, bytes(env, err, strlen(err)));
    else {
        for (uint8_t *p = (uint8_t *)run.name; *p; p++) if (*p >= 0xF0) { *p = '?'; memmove(p + 1, p + 4, strlen((char *)p + 4) + 1); }   /* no JNI string holds these */
        (*env)->SetObjectArrayElement(env, out, 0, bytes(env, rom, len));
        (*env)->SetObjectArrayElement(env, out, 1, bytes(env, run.name, strlen(run.name)));
        (*env)->SetObjectArrayElement(env, out, 2, bytes(env, run.settings, strlen(run.settings)));
        (*env)->SetObjectArrayElement(env, out, 3, bytes(env, kept, strlen(kept)));
    }
    free(z); free(s); free(l); free(rom); free(kept);
    return out;
}

/* What the kept text says: address, password, deathlink (-1 as the ROM says), checks found, how many there are, goal met */
JNIEXPORT jobjectArray JNICALL NATIVE(apKept)(JNIEnv *env, jclass cls, jbyteArray text)
{
    char *t = copy_of(env, text, NULL), v[6][140];
    ApSettings s;
    int found, total, goal;
    smz_ap_settings_parse(t, &s);
    smz_ap_progress(t, &found, &total, &goal);
    free(t);
    snprintf(v[0], sizeof v[0], "%s", s.address); snprintf(v[1], sizeof v[1], "%s", s.password); snprintf(v[2], sizeof v[2], "%d", s.deathlink);
    snprintf(v[3], sizeof v[3], "%d", found); snprintf(v[4], sizeof v[4], "%d", total); snprintf(v[5], sizeof v[5], "%d", goal);
    jobjectArray out = (*env)->NewObjectArray(env, 6, (*env)->FindClass(env, "java/lang/String"), NULL);
    for (int i = 0; i < 6; i++) (*env)->SetObjectArrayElement(env, out, i, (*env)->NewStringUTF(env, v[i]));
    return out;
}

/* The kept text with these settings in place of its own */
JNIEXPORT jbyteArray JNICALL NATIVE(apKeptWith)(JNIEnv *env, jclass cls, jbyteArray text, jstring address, jstring password, jint deathlink)
{
    char *t = copy_of(env, text, NULL);
    ApSettings s;
    const char *a = (*env)->GetStringUTFChars(env, address, NULL), *p = (*env)->GetStringUTFChars(env, password, NULL);
    snprintf(s.address, sizeof s.address, "%s", a);
    snprintf(s.password, sizeof s.password, "%s", p);
    s.deathlink = deathlink;
    (*env)->ReleaseStringUTFChars(env, address, a);
    (*env)->ReleaseStringUTFChars(env, password, p);
    char *o = smz_ap_settings_text(t, &s);
    jbyteArray out = o ? bytes(env, o, strlen(o)) : NULL;
    free(t); free(o);
    return out;
}

JNIEXPORT jint JNICALL NATIVE(apRomDeathlink)(JNIEnv *env, jclass cls, jint mode, jbyteArray rom)
{
    size_t n;
    uint8_t *r = (uint8_t *)copy_of(env, rom, &n);
    int d = r ? smz_ap_rom_deathlink(mode, r, n) : 0;
    free(r);
    return d;
}

JNIEXPORT void JNICALL NATIVE(apClose)(JNIEnv *env, jclass cls)
{
    pthread_mutex_lock(&g_lock);
    SmzAp *a = g_ap;
    g_ap = NULL;
    pthread_mutex_unlock(&g_lock);
    smz_ap_close(a);
}

JNIEXPORT jboolean JNICALL NATIVE(apOpen)(JNIEnv *env, jclass cls, jint mode, jbyteArray rom, jstring kept, jstring names)
{
    NATIVE(apClose)(env, cls);
    size_t n;
    uint8_t *r = (uint8_t *)copy_of(env, rom, &n);
    const char *k = (*env)->GetStringUTFChars(env, kept, NULL), *d = (*env)->GetStringUTFChars(env, names, NULL);
    snprintf(g_path, sizeof g_path, "%s", k);
    snprintf(g_names, sizeof g_names, "%s", d);
    (*env)->ReleaseStringUTFChars(env, kept, k);
    (*env)->ReleaseStringUTFChars(env, names, d);
    char *text = file_read(g_path);
    ApOpen o = {mode, r, n, text, kept_save, names_read, names_write, NULL};
    struct stat st;
    SmzAp *a = r && (text || stat(g_path, &st)) ? smz_ap_open(&o) : NULL;   /* there but unreadable: an empty session would be written over it */
    free(r); free(text);
    pthread_mutex_lock(&g_lock);
    g_ap = a; g_mode = mode;
    pthread_mutex_unlock(&g_lock);
    return a ? JNI_TRUE : JNI_FALSE;
}

/* LibretroDroid::FrameHook: on the emulation thread, under the core's lock */
static void ap_hook(uint8_t *wram, size_t wl, uint8_t *sram, size_t sl)
{
    pthread_mutex_lock(&g_lock);
    if (g_ap && wram && sram) smz_ap_frame(g_ap, wram, wl, sram, sl);
    pthread_mutex_unlock(&g_lock);
}
JNIEXPORT jlong JNICALL NATIVE(apHook)(JNIEnv *env, jclass cls) { return (jlong)(intptr_t)ap_hook; }

/* "state\tfield\twhy" (AP_*, AP_WHY_*); null without a session */
JNIEXPORT jbyteArray JNICALL NATIVE(apState)(JNIEnv *env, jclass cls)
{
    char why[160] = "", out[200];
    int field = 0, s = -1;
    pthread_mutex_lock(&g_lock);
    if (g_ap) s = smz_ap_state(g_ap, why, sizeof why, &field);
    pthread_mutex_unlock(&g_lock);
    if (s < 0) return NULL;
    snprintf(out, sizeof out, "%d\t%d\t%s", s, field, why);
    return bytes(env, out, strlen(out));
}

/* "kind\ttext" of the next notice, or null */
JNIEXPORT jbyteArray JNICALL NATIVE(apNotice)(JNIEnv *env, jclass cls)
{
    char t[160], out[180];
    int kind = 0, any = 0;
    pthread_mutex_lock(&g_lock);
    if (g_ap) any = smz_ap_notice(g_ap, t, sizeof t, &kind);
    pthread_mutex_unlock(&g_lock);
    if (!any) return NULL;
    snprintf(out, sizeof out, "%d\t%s", kind, t);
    return bytes(env, out, strlen(out));
}

typedef struct { char *p; size_t n, cap; } Buf;
static void add(Buf *b, const char *fmt, ...)
{
    va_list v;
    va_start(v, fmt);
    int k = vsnprintf(b->p + b->n, b->cap - b->n, fmt, v);
    va_end(v);
    if (k > 0) b->n = b->n + (size_t)k < b->cap ? b->n + (size_t)k : b->cap - 1;
}

/* The AP tab, a line each: "S state found total points deathlink why", "P me status name game", then "L text" with its
 * colour bytes, the oldest first; fields by tabs */
JNIEXPORT jbyteArray JNICALL NATIVE(apTab)(JNIEnv *env, jclass cls)
{
    enum { SHOWN = 60, PLAYERS = 64 };
    Buf b = {malloc(SHOWN * (AP_LINE + 4) + PLAYERS * 160 + 400), 0, SHOWN * (AP_LINE + 4) + PLAYERS * 160 + 400};
    ApPlayer *pl = malloc(PLAYERS * sizeof *pl);
    jbyteArray out = NULL;
    pthread_mutex_lock(&g_lock);
    if (g_ap && b.p && pl) {
        char why[160], l[AP_LINE];
        int found, total, points, cost, s = smz_ap_state(g_ap, why, sizeof why, NULL);
        smz_ap_counts(g_ap, &found, &total, &points, &cost);
        add(&b, "S\t%d\t%d\t%d\t%d\t%d\t%s\n", s, found, total, points, smz_ap_deathlink(g_ap), why);
        int n = smz_ap_players(g_ap, pl, PLAYERS);
        for (int i = 0; i < n && i < PLAYERS; i++) add(&b, "P\t%d\t%d\t%s\t%s\n", pl[i].me, pl[i].status, pl[i].name, pl[i].game);
        for (int i = SHOWN - 1; i >= 0; i--) if (smz_ap_log(g_ap, i, l, sizeof l)) add(&b, "L\t%s\n", l);
    }
    pthread_mutex_unlock(&g_lock);
    if (b.n) out = bytes(env, b.p, b.n);
    free(b.p); free(pl);
    return out;
}

JNIEXPORT jobjectArray JNICALL NATIVE(apPhrases)(JNIEnv *env, jclass cls, jint mode)
{
    int n;
    const char *const *ph = smz_ap_phrases(mode, &n);
    jobjectArray out = (*env)->NewObjectArray(env, n, (*env)->FindClass(env, "java/lang/String"), NULL);
    for (int i = 0; i < n; i++) {
        jstring s = (*env)->NewStringUTF(env, ph[i]);
        (*env)->SetObjectArrayElement(env, out, i, s);
        (*env)->DeleteLocalRef(env, s);
    }
    return out;
}

/* Sends a line, or with no connection tries it again now */
JNIEXPORT void JNICALL NATIVE(apSay)(JNIEnv *env, jclass cls, jbyteArray text)
{
    char *t = copy_of(env, text, NULL);
    pthread_mutex_lock(&g_lock);
    if (g_ap && t) { if (smz_ap_state(g_ap, NULL, 0, NULL) == AP_CONNECTED) smz_ap_say(g_ap, t); else smz_ap_retry(g_ap); }
    pthread_mutex_unlock(&g_lock);
    free(t);
}

JNIEXPORT void JNICALL NATIVE(apSetDeathlink)(JNIEnv *env, jclass cls, jboolean on)
{
    pthread_mutex_lock(&g_lock);
    if (g_ap && smz_ap_deathlink(g_ap) >= 0) smz_ap_set_deathlink(g_ap, on);
    pthread_mutex_unlock(&g_lock);
}
