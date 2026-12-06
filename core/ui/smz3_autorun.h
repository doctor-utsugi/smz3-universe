/* Auto run (an option of the hosts, not of the seed): Samus runs without holding the run button, and holding it walks. */
#ifndef SMZ3_AUTORUN_H
#define SMZ3_AUTORUN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SMZ_AUTORUN_SMZ3 = 0, SMZ_AUTORUN_Z3 = 1, SMZ_AUTORUN_SM = 2 };   /* the game the ROM holds: both, ALttP alone, Super Metroid alone */

/* The SNES controller bit of Super Metroid's run button ($7E:09B6, set in its own controller settings) while Samus is in
 * play ($7E:0998 == 8), for the host to flip in what it hands the game; 0 in ALttP, menus, transitions and cutscenes.
 * In the libretro joypad mask, SNES bit 0x8000 >> i is button id i (B, Y, Select, Start, Up, Down, Left, Right, A, X, L, R). */
uint16_t smz_autorun_bit(int rom_game, const uint8_t *wram, size_t wram_len, const uint8_t *sram, size_t sram_len);

/* The Auto run option's values: off, on (holding the run button walks), GBA style (always running; holding the run button
 * picks Missiles in the HUD, and letting go gives back the weapon picked before, as R does in Metroid: Zero Mission). */
enum { SMZ_AUTORUN_OFF = 0, SMZ_AUTORUN_ON = 1, SMZ_AUTORUN_GBA = 2 };

typedef struct { int armed, before; } SmzGbaRun;   /* zeroed at start-up */

/* GBA style, for a frame where smz_autorun_bit gave a bit: picks or gives back Missiles in wram ($7E:09D2) by the
 * player's run button, and returns whether the game should read that button held. Idempotent within a frame. */
int smz_gba_run(SmzGbaRun *st, int player_held, uint8_t *wram, size_t wram_len);

#ifdef __cplusplus
}
#endif

#endif
