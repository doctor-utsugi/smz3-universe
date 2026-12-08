Changes on main since v0.18.4, for the next release's notes. Not built or tested together yet.

### All platforms

- A Link to the Past with Flute: B cancels on (also in SMZ3): beating Agahnim 2 no longer softlocks. The bird dropped
  Link at the pyramid without moving him there, so the screen was garbled and any step started an endless screen
  transition. A run made before gets the fix when it is opened; the option is off by default.

### 3DS

- No more short stutter every 5 minutes in play. A write to the SD card holds the game for a moment, so nothing is
  written while you play: the world goals counters go at the finish and when you leave the game, and a race's file and
  the player name are kept in memory. When the game saves (Save and Quit, a save station), the save goes to the SD card
  at its next black screen; the pause menu, HOME, sleep and closing write it as before. The SRAM Auto-Save Delay
  option is gone: its timed writes were the same kind of stutter.
