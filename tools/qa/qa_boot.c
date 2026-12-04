/* Boots a generated ROM in the PC emulator, presses through the menus into play and checks the game keeps running.
 * Usage: qa_boot ROM smz3|z3|sm [z3start]   z3start: an SMZ3 ROM is started in A Link to the Past (as a race "z3:" start).
 * Prints one line "PASS <what>" or "FAIL <why>" and exits 0 or 1. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pc_emu.h"
#include "smz3_rom.h"

static const uint8_t *W;
static int rd8(int a) { return W[a]; }
static int rd16(int a) { return W[a] | W[a + 1] << 8; }
static void frame(int pad) { size_t n; emu_set_pad(pad); emu_run_frame(); W = emu_wram(&n); }

/* Super Metroid: $0998 game state, 8 = in play; $05B6 frame counter. */
static int sm_in_play(void) { return rd16(0x998) == 8; }
/* ALttP: $10 main module, 07 dungeon, 09 overworld; $1A frame counter. */
static int z3_in_play(void) { return rd8(0x10) == 0x07 || rd8(0x10) == 0x09; }

int main(int argc, char **argv)
{
    if (argc < 3) { fputs("usage: qa_boot ROM smz3|z3|sm [z3start]\n", stderr); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { printf("FAIL cannot open %s\n", argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    uint8_t *rom = malloc(n);
    if (fread(rom, 1, n, f) != (size_t)n) { printf("FAIL short read\n"); return 1; }
    fclose(f);
    int smz3 = !strcmp(argv[2], "smz3"), zelda = !strcmp(argv[2], "z3") || (smz3 && argc > 3 && !strcmp(argv[3], "z3start"));
    if (smz3 && zelda && smz_rom_start_z3(rom, 0)) { printf("FAIL smz_rom_start_z3 refused the ROM\n"); return 1; }
    if (emu_open(rom, n, NULL)) { printf("FAIL emulator refused the ROM\n"); return 1; }
    size_t wl; W = emu_wram(&wl);
    int (*in_play)(void) = zelda ? z3_in_play : sm_in_play;
    int i;
    /* menus: Start and A in turn (title, file select, ALttP's name entry ends on Start) */
    for (i = 0; i < 40000 && !in_play(); i++) frame((i / 8) % 4 == 0 ? PAD_START : (i / 8) % 4 == 2 ? PAD_A : 0);
    if (!in_play()) { printf("FAIL never in play after %d frames (sm state %04X, z3 module %02X)\n", i, rd16(0x998), rd8(0x10)); return 1; }
    int entered = i, counter = zelda ? 0x1A : 0x5B6, stuck = 0, last = rd16(counter), out = 0;
    static const int moves[] = {PAD_RIGHT, PAD_LEFT, PAD_DOWN, PAD_UP};
    for (int k = 0; k < 3000; k++) {
        /* Link stands and only presses A, for the Standard start's texts: walking into enemies swordless ends in game over */
        frame(zelda ? (k % 30 < 4 ? PAD_A : 0) : moves[(k / 150) % 4] | (k % 60 < 10 ? PAD_A : 0));
        int c = rd16(counter);
        stuck = c == last ? stuck + 1 : 0;
        last = c;
        if (stuck > 300) { printf("FAIL frame counter stopped at frame %d of play\n", k); return 1; }
        if (!in_play()) { out++; if (getenv("QA_TRACE") && k % 100 == 0) fprintf(stderr, "k=%d module %02X sub %02X sm %04X\n", k, rd8(0x10), rd8(0x11), rd16(0x998)); }
    }
    /* doors and transitions leave play for a while; most of the time must be in play */
    if (out > 2400) { printf("FAIL out of play %d of 3000 frames\n", out); return 1; }
    printf("PASS in play after %d frames, %d of 3000 frames in play\n", entered, 3000 - out);
    return 0;
}
