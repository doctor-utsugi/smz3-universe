/* For tools/qa/online-modes.py.
 *   qa_locs locs            every entry of smz3_locations: "idx id game misc addr flag"
 *   qa_locs order FILE      SMZ3 only: the checks in logic from the start for the settings JSON in FILE, round by round,
 *                           taking each one's item ("round idx id game misc addr flag item") */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "smz3_runlogic.h"
#include "smz3_state.h"

static char *settings;
static SmzLogic logic;

static void *order(void *a)
{
    (void)a;
    if (smz_logic_build(&logic, settings)) { printf("build failed\n"); return NULL; }
    int items[1100], ni = 0;
    uint8_t in[512], taken[512] = {0};
    for (int round = 0; round < 40; round++) {
        smz_logic_reachable(&logic, items, ni, in, 512);
        int any = 0;
        for (int j = 0; j < (int)smz3_location_count && j < 512; j++) if (in[j] && !taken[j]) {
            const smz3_location *l = &smz3_locations[j];
            int it = smz_logic_item_at(&logic, j);
            taken[j] = 1; any = 1;
            printf("%d %d %s %d %d 0x%x 0x%x %d\n", round, j, l->id, l->game, l->zelda_misc, l->addr, l->flag, it);
            if (it > 0 && ni < 1100) items[ni++] = it;
        }
        if (!any) break;
    }
    return NULL;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && !strcmp(argv[1], "locs")) {
        for (unsigned j = 0; j < smz3_location_count; j++) {
            const smz3_location *l = &smz3_locations[j];
            printf("%u %s %d %d 0x%x 0x%x\n", j, l->id, l->game, l->zelda_misc, l->addr, l->flag);
        }
        return 0;
    }
    if (argc < 3 || strcmp(argv[1], "order")) { fputs("usage: qa_locs locs | order SETTINGS.json\n", stderr); return 2; }
    FILE *f = fopen(argv[2], "rb");
    if (!f) return 1;
    settings = calloc(1, 1 << 20);
    if (fread(settings, 1, (1 << 20) - 1, f) == 0) return 1;
    fclose(f);
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 128u << 20);
    pthread_t th;
    pthread_create(&th, &at, order, NULL);
    pthread_join(th, NULL);
    return 0;
}
