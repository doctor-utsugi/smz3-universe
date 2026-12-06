#include "smz3_autorun.h"

enum { HUD_PICK = 0x9D2, MISSILES = 0x9C6, AUTO_CANCEL = 0xA04, PAD_HELD = 0x8B, SHOT_BTN = 0x9B2 };   /* as in smz3_shortcuts.c */

#define SRAM_GAME 0x33FE   /* SMZ3's save RAM byte of the game running: 0xFF Super Metroid (core/smz3_state.c) */

uint16_t smz_autorun_bit(int rom_game, const uint8_t *wram, size_t wram_len, const uint8_t *sram, size_t sram_len)
{
    if (rom_game == SMZ_AUTORUN_Z3 || !wram || wram_len < 0x9B8) return 0;
    if (rom_game == SMZ_AUTORUN_SMZ3 && (!sram || sram_len <= SRAM_GAME || sram[SRAM_GAME] != 0xFF)) return 0;
    if ((wram[0x998] | wram[0x999] << 8) != 8) return 0;
    uint16_t bit = (uint16_t)(wram[0x9B6] | wram[0x9B7] << 8);
    return bit && !(bit & (bit - 1)) && !(bit & 0x000F) ? bit : 0;   /* one button, as the game's settings give it */
}

static int word(const uint8_t *w, int a) { return w[a] | w[a + 1] << 8; }

static void pick(uint8_t *wram, int v)
{
    wram[HUD_PICK] = (uint8_t)v;
    wram[HUD_PICK + 1] = 0;
    if (!v) wram[AUTO_CANCEL] = 0;   /* what the game's own cancel clears */
}

int smz_gba_run(SmzGbaRun *st, int player_held, uint8_t *wram, size_t wram_len)
{
    if (!wram || wram_len < 0xA06) return 1;
    int now = word(wram, HUD_PICK);
    if (now == 5 && !st->armed) return player_held;   /* X-ray is used by holding the run button, as in the original game */
    if (player_held && !st->armed) {
        if (now == 4 && (word(wram, PAD_HELD) & word(wram, SHOT_BTN))) return 1;   /* grappling */
        if (!word(wram, MISSILES)) return 1;   /* no missiles: the game would not pick them either */
        st->armed = 1;
        st->before = now;
        if (now != 1) pick(wram, 1);
    } else if (!player_held && st->armed) {
        st->armed = 0;
        if (now == 1 && st->before != 1) pick(wram, st->before);
    }
    return 1;
}
