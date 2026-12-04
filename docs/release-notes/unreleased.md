Changes on main since v0.18.0, for the next release's notes. Not built or tested together yet.

### 3DS

- The save bar on the RUN tab has SAVE at the left end and LOAD at the right end, with rewind and fast forward between
  them, so a tap meant for one no longer lands on the other. The "Saved" or "Loaded" note covers the whole bar for a
  moment.
- In a run the app no longer reads the SD card once a second: whether the run is online is read when it is entered,
  and the debug files are looked for only on a console set up for debugging. Each read waited for the run's file being
  written in the background, which on a slow card could bring back a stutter every ten seconds; on a fast card it was a
  frame a little over the limit once a second.
- Fixed the app crashing when it closed (from the HOME menu, for instance) after the game menu had been opened, in a
  run with save states on a New 3DS. Since the co-op options came in, the game menu had more rows than it kept room
  for, and the extra rows overwrote memory the app needed when it closed. The same overwrite could crash it on
  opening that menu.
- While a run is being played the app no longer writes to the SD card. The run's play time, progress, proof and
  discovered places used to be written every ten seconds; they are now kept in memory and written when the game stands
  still: opening the game menu, a quick save from the save bar, the HOME button, closing the lid, leaving the run and
  closing the app. The finish is still written the moment it happens.
