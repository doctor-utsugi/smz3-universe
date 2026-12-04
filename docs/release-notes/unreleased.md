Changes on main since v0.18.1, for the next release's notes. Not built or tested together yet.

### 3DS

- In a race the app no longer writes the race's state to the SD card every 30 seconds (60 on an Old 3DS) while you
  play. The state that lets you come back to the race after the app closed is now written when the game stands still:
  opening the game menu, the HOME button, closing the lid and closing the app.
- In an online run the app no longer checks the SD card for the run's token every minute once it has it.

### PC, PortMaster and browser

- While a run is played the game no longer writes to disk. The run's file used to be written every five seconds and
  the in-game save each time the save memory changed, from the thread that runs the game; on a handheld's SD card that
  is a stutter. They are now kept in memory and written when the game stands still (the options, the rewind, a menu or
  a card over the game), on a quick save, when the window loses focus or is minimized, and on leaving the run.
- The run's online kind is read once when the run starts: the game no longer reads it from disk every 15 seconds in
  an offline run, or on every frame of the run-complete card. Coming back to a paused race no longer deletes its files
  on every frame of the countdown.
- In the browser the saved data goes to the browser's storage when the game stands still, not on a 10-second timer
  during play.

### Android

- While a run is played the app no longer writes the run to storage. Its play time, progress, world goal counters,
  recent checks, discovered places and proof were written every five seconds (the proof at each new check); they are
  now kept in memory and written when the game stands still: the game menu, the app going to the background (HOME, the
  screen turning off), a save, leaving the run, and the finish.
- The save RAM and the autosave state are no longer written every minute during play, and a race's state no longer
  every 45 seconds: they are written at the same moments, a race's also when a vote starts.
- The run's slot, whether it is online and its token are read once when the game starts, not twice a second; with the
  daily challenge open, its time box no longer reads the challenge's file every second.

