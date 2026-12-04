/* Prints, for one game, the options its Custom screen lets a player change and the range of each, one per line:
 * "key<TAB>kind<TAB>min<TAB>max<TAB>def". Usage: qa_opts smz3|z3|sm|mr  (mr = Super Metroid with Map Rando on). */
#include <stdio.h>
#include <string.h>
#include "smz3_ui.h"
#include "smz3_run.h"

int main(int argc, char **argv)
{
    static SmzUi u;
    const char *g = argc > 1 ? argv[1] : "smz3";
    int mr = !strcmp(g, "mr");
    ui_init(&u);
    for (int m = 0; m < SMZ_MODE_COUNT; m++) if (!strcmp(mr ? "sm" : g, smz_mode_id(m))) u.game_mode = m;
    ui_preset(&u, 2);
    if (mr) ui_apply_spec(&u, "SmGenerator=1");
    for (int i = 0; i < UI_OPT_COUNT; i++) {
        const UiOptDef *o = &UI_OPTS[i];
        if (ui_opt_hidden(&u, i) || o->kind == OPT_SEED || o->kind == OPT_SPRITE) continue;
        printf("%s\t%d\t%d\t%d\t%d\n", o->key, (int)o->kind, o->min, o->max, o->def);
    }
    const UiLadderPreset *p;
    int n = ui_ladder_presets(u.game_mode, &p);
    for (int k = 0; k < n; k++) printf("@ladder\t%s\t%s\n", p[k].key, p[k].spec);
    return 0;
}
