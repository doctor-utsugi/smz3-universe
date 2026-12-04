#include "smz3_autorun.h"

#define SRAM_GAME 0x33FE   /* SMZ3's save RAM byte of the game running: 0xFF Super Metroid (core/smz3_state.c) */

uint16_t smz_autorun_bit(int rom_game, const uint8_t *wram, size_t wram_len, const uint8_t *sram, size_t sram_len)
{
    if (rom_game == SMZ_AUTORUN_Z3 || !wram || wram_len < 0x9B8) return 0;
    if (rom_game == SMZ_AUTORUN_SMZ3 && (!sram || sram_len <= SRAM_GAME || sram[SRAM_GAME] != 0xFF)) return 0;
    if ((wram[0x998] | wram[0x999] << 8) != 8) return 0;
    uint16_t bit = (uint16_t)(wram[0x9B6] | wram[0x9B7] << 8);
    return bit && !(bit & (bit - 1)) && !(bit & 0x000F) ? bit : 0;   /* one button, as the game's settings give it */
}
