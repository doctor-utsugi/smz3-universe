#include "smz3_ap_run.h"
#include "smz3_json.h"
#include "smz3_utf8.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

int smz_ap_patch_name(const char *f)
{
    const char *d = strrchr(f, '.');
    return d && (!strcasecmp(d, ".apsm") || !strcasecmp(d, ".apsmz3") || !strcasecmp(d, ".aplttp"));
}

int smz_ap_run_is(const SmzRun *r) { return strstr(r->settings, "\"archipelago\":true") != NULL; }

uint8_t *smz_ap_run_make(const uint8_t *patch, size_t n, const uint8_t *sm, size_t sm_n, const uint8_t *z3, size_t z3_n,
                         SmzRun *run, size_t *rom_len, char **kept, char *err, size_t errcap)
{
    ApPatchInfo info;
    if (ap_patch_info(patch, n, &info, err, errcap)) return NULL;
    uint8_t *rom = ap_patch_rom(patch, n, sm, sm_n, z3, z3_n, rom_len, err, errcap);
    if (!rom) return NULL;
    if (!smz_ap_rom(info.mode, rom, *rom_len)) { free(rom); snprintf(err, errcap, "that patch is from another version of Archipelago"); return NULL; }
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < *rom_len; i++) h = (h ^ rom[i]) * 16777619u;
    memset(run, 0, sizeof *run);
    run->mode = info.mode;
    snprintf(run->name, sizeof run->name, "%s", info.player);
    smz_utf8_trim(run->name);
    snprintf(run->seed, sizeof run->seed, "AP");
    SjBuf b = {0};
    sj_fmt(&b, "{\"game\":\"%s\",\"archipelago\":true,\"apRom\":\"%08x\",\"apSlot\":%d,\"apPlayer\":", smz_mode_id(info.mode), (unsigned)h, info.slot);
    sj_quote(&b, info.player);
    sj_fmt(&b, ",\"saveStates\":true,\"helpMode\":\"none\"}");
    ApSettings s = {.deathlink = -1};
    snprintf(s.address, sizeof s.address, "%s", info.server);
    if (b.failed || b.n >= sizeof run->settings || !(*kept = smz_ap_settings_text(NULL, &s))) { sj_free(&b); free(rom); snprintf(err, errcap, "no memory"); return NULL; }
    memcpy(run->settings, b.p, b.n);
    sj_free(&b);
    return rom;
}

char *smz_ap_kept_moved(const char *kept, const char *fresh)
{
    ApSettings was, now;
    smz_ap_settings_parse(kept, &was);
    smz_ap_settings_parse(fresh, &now);
    if (!now.address[0] || !strcmp(was.address, now.address)) return NULL;
    snprintf(was.address, sizeof was.address, "%s", now.address);
    return smz_ap_settings_text(kept, &was);
}

const char *const *smz_ap_phrases(int mode, int *n)
{
#define TALK "Hello!", "Thank you!", "Good game!", "!hint", "!missing"
    static const char *const SM[] = {TALK, "!hint Morph Ball", "!hint Bomb", "!hint Varia Suit", "!hint Gravity Suit", "!hint Speed Booster", "!hint Hi-Jump Boots",
        "!hint Space Jump", "!hint Ice Beam", "!hint Wave Beam", "!hint Plasma Beam", "!hint Charge Beam", "!hint Grappling Beam", "!hint Screw Attack", "!hint Spring Ball",
        "!hint Power Bomb", "!hint Super Missile", "!release", "!collect"};
    static const char *const Z3[] = {TALK, "!hint Progressive Sword", "!hint Progressive Bow", "!hint Hookshot", "!hint Hammer", "!hint Lamp", "!hint Fire Rod", "!hint Ice Rod",
        "!hint Bombos", "!hint Ether", "!hint Quake", "!hint Flippers", "!hint Moon Pearl", "!hint Progressive Glove", "!hint Magic Mirror", "!hint Pegasus Boots", "!hint Flute",
        "!hint Shovel", "!hint Book of Mudora", "!hint Cane of Somaria", "!hint Cane of Byrna", "!hint Cape", "!hint Mushroom", "!hint Magic Powder", "!hint Bottle", "!release", "!collect"};
    static const char *const SMZ3[] = {TALK, "!hint Morph", "!hint Bombs", "!hint Varia", "!hint Gravity", "!hint SpeedBooster", "!hint HiJump", "!hint SpaceJump", "!hint Ice",
        "!hint Wave", "!hint Plasma", "!hint Charge", "!hint Grapple", "!hint ScrewAttack", "!hint SpringBall", "!hint ProgressiveSword", "!hint Bow", "!hint Hookshot", "!hint Hammer",
        "!hint Lamp", "!hint Firerod", "!hint Icerod", "!hint Bombos", "!hint Ether", "!hint Quake", "!hint Flippers", "!hint MoonPearl", "!hint ProgressiveGlove", "!hint Mirror",
        "!hint Boots", "!hint Flute", "!hint Somaria", "!release", "!collect"};
#undef TALK
    if (mode == SMZ_MODE_SM) { *n = sizeof SM / sizeof *SM; return SM; }
    if (mode == SMZ_MODE_Z3) { *n = sizeof Z3 / sizeof *Z3; return Z3; }
    *n = sizeof SMZ3 / sizeof *SMZ3;
    return SMZ3;
}

/* The width of a row without its colour bytes */
static float row_width(const char *s, float (*width)(void *, const char *), void *u)
{
    char t[AP_LINE];
    size_t n = 0;
    for (; *s && n < sizeof t - 1; s++) if ((unsigned char)*s >= 8) t[n++] = *s;
    t[n] = 0;
    return width(u, t);
}

int smz_ap_wrap(const char *s, float max, float (*width)(void *, const char *), void *u, char out[][AP_LINE], int rows)
{
    int r = 0, color = AP_C_TEXT;
    while (*s && r < rows) {
        char *o = out[r];
        size_t n = 0, cut_n = 0;
        const char *cut = NULL, *p = s;
        int cut_color = color;
        o[n++] = (char)color;
        while (*p) {
            const char *q = p;
            if ((unsigned char)*p < 8) { color = *p; q = p + 1; } else smz_utf8_next(&q);
            size_t k = (size_t)(q - p);
            if (n + k >= AP_LINE) break;
            memcpy(o + n, p, k);
            o[n + k] = 0;
            if ((unsigned char)*p >= 8 && *p != ' ' && row_width(o, width, u) > max) { o[n] = 0; break; }
            if (*p == ' ' && n > 1) { cut = q; cut_n = n; cut_color = color; }
            n += k; p = q;
        }
        o[n] = 0;
        if (*p && cut) { o[cut_n] = 0; p = cut; color = cut_color; }
        if (p == s) break;   /* not one character fits */
        s = p; r++;
    }
    return r;
}
