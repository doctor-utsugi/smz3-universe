Changes on main since v0.18.2, for the next release's notes. Not built or tested together yet.

### 3DS

- Closing the app from the HOME menu during a run no longer crashes the console: the world goals report sent on the way
  out read the SD card after it was gone. The report now waits on the card and goes at the next start.
- The daily challenge's end card shows the time sent to the server (the real time from the game's start); it showed the
  play time. An A Link to the Past or Super Metroid run's end card no longer has an empty row for the other game.
- In the daily challenge the app no longer writes the attempt to the SD card once a minute while you play (each time
  it asked for the hints). The game's start and new hints are kept in memory and written with the run when the game
  stands still: the game menu, HOME, closing the lid, leaving and the finish.
- A run's card at the bottom lists its changed rules in order and, when they don't fit, says how many more there are
  under the last one shown; one could be left out and the count was drawn over the line below.
- A daily challenge ends no sooner than 5 minutes of play, as the server takes no shorter time (it ended from 3 minutes,
  and a finish between 3 and 5 minutes was refused).

- Closing the app from the menu after moving the runs list no longer writes the run's world goal counters into another
  run in the same slot (an SMZ3 run's counters went into an A Link to the Past run).
- A console that starts without sound (no dspfirm.cdc) saves states again: the tracker's Save said Not saved and the
  automatic state was never written, and a state saved from the game menu came back silent on a console with sound.

### PC, PortMaster and browser

- A finished run shows its final time in the runs list; it showed the time of the last save before the finish.
- The window is called SMZ3 Universe (it said SMZ3), and so is the tracker window and the Linux launcher entry.
- In one window, the left panel shows the co-op players under the run as the 3DS does: a card each with their Link in
  their tunic, the tunic's colour, their name and where they are.
- In the daily challenge the attempt is no longer written to disk when a hint arrives or when the game starts; it is
  written with the run when the game stands still, on leaving and at the finish.
- In an online run the game no longer looks on disk for the run's token once a minute after it has found it.

### Android

- In the daily challenge the app no longer writes the attempt to storage once a minute while you play (each time it
  asked for the hints) or when the game starts; it is written with the run at the game menu, in the background, on
  leaving and at the finish.
- While a game is played, the menu underneath no longer asks for the monthly and weekly seeds every minute and writes
  them to storage, and no longer reads the daily challenge's files each second; it does so again when it comes back.
- An A Link to the Past or Super Metroid run on its own no longer counts the other game's checks from what its save
  holds; those checks went into the proof, and the server refused the run's online finish.
- A run's proof no longer leaves out checks that a run of another game in the same slot number found earlier in the
  session; the server could refuse that run's online finish.
- After a race's end card is closed in the credits, Back to menu leaves to the menu; it brought up a Run complete card
  again and again.
- A Super Metroid or A Link to the Past run's details card no longer has a row for the other game with 0/0.

### Browser

- Safari: the game no longer drops to about 30 frames a second, with choppy sound, after the window has been on another
  desktop or behind other windows.

### All platforms

- Four small changes from ShadowOne333's Redux hacks, as custom run options (off by default; a run with one on leaves the
  Original ladder), rewritten for the randomized ROMs:
  - Super Metroid: Screw Attack and speed boosting break a frozen enemy instead of standing on it.
  - Super Metroid: a Power Bomb shows the hidden Super Missile blocks it touches.
  - A Link to the Past: B on the bird's map cancels the flute trip.
  - A Link to the Past: the Tempered and Golden Swords' spin attack hurts Mothula.
- The new version notice in the menus says where to read what changed: smz3.com/new.
- The daily challenge card in the runs list keeps the clock whole on a narrow screen ("Started - 3m 2" cut it).
- A Link to the Past or Super Metroid run's info screen lists Quick morph and the Redux options when they are on.
- A Link to the Past alone: Light dark rooms can be set in a Custom run (only the Cozy run had it).
- The selected row in Options reads in white, so the Update row stays readable on its highlight.
- Quick morph works again in SMZ3 runs: the patch it needs was left out of the builds, so a run with it on could not be
  made.
- Super Metroid alone: Quick morph in the custom run options (classic seeds; Map Rando uses that spot of the game for its
  own patches). It changes the controls only, so the run stays on the ladder.
- Options > Auto run: in Super Metroid (in SMZ3 and alone) Samus runs without holding the run button, and holding it
  walks. It follows the run button set in the game's own controller settings, and is off by default.
- A run whose online finish the server refuses (daily, monthly or weekly) no longer counts toward the Finish runs world
  goal: the game sends the run's counters again without it.
- Co-op in A Link to the Past: an entrance opened with a bomb (the small house in Kakariko, the Mini Moldorm Cave and
  the others) is drawn whole again and lets you in. The co-op code redrew it each frame with the wrong tiles, which are
  wall in this version of the game.
- Co-op in A Link to the Past: what a partner changes in the area you stand in (a bush lifted, a hole dug) is remembered
  or forgotten when you go into a house the same way your own changes are; it used the US version's rules, which kept a
  dug hole and cut grass.
- Races on PC and 3DS: finishing a race without opening any check sends an empty proof; it sent leftover bytes.
- The end card of a monthly, weekly or ranked run says what the server answered (Not counted and why, held for a check,
  or the rank), as the daily does; it said the time went to the ladder even when the server refused it. A race finish
  the server refuses no longer counts as a finished run in the world goals.
- Race end card on PC and 3DS: a player who won because the others left shows Won, as on Android; it showed a dash or 0%.
- An end card that says Sending the time... gets the server's answer when it comes later: while the card is up, a send
  lost on the network goes again every 10 seconds. It stayed on Sending the time... until the game was closed.
- Android: after a race's end card is closed, the controller's A or B on the run's details goes back to the menu, as a touch does.
- Android: the daily challenge's time counts from the game's start, as on PC and 3DS; a run played in one go counted from
  Start in the menu, so the title and file select screens were added to it. The tracker's clock for it counts from the
  game's start too, as the clock over the game does.
- World goals: a run's counters are sent at the finish (PC and 3DS sent them only every 5 minutes and on leaving the
  game, and the 3DS not when the app was closed), and a send that fails is kept on disk and sent again later, also
  after the app is restarted. A finished A Link to the Past or Super Metroid run now adds to its game's Finish runs goal.
- World goals: a player name with a quote or a backslash no longer makes the server refuse the counters (PC and 3DS).
- Keep playing: the run complete card of a normal run (not a ladder, daily, race, draft or co-op run) has a Keep playing
  button (B) that starts the game again from its last save; the run stays finished with its time.
- Super Metroid alone: an online run's info screen says Race seed: On, as every online run is a race seed (it said Off).
- SMZ3: A Link to the Past's spawn choice reads Link's House in a new run; it read サムス's House (the name SMZ3's new
  game data gives the file). Runs started before keep the old name in their save.
- One ROM is enough to play its own game: with only Super Metroid you play Super Metroid and its modes (Map Rando
  included), with only A Link to the Past you play ALttP and its modes; SMZ3 needs both. A card whose ROM is missing
  carries a red NO ROM band, and choosing it opens the ROM screen saying what is missing. The ROM screen's Play button
  works with one ROM, in gold rather than green, says what it allows and asks before going on; PC and the browser show PLAY
  ALTTP or PLAY SUPER METROID. The Original
  sprite pictures and the world goal icons are cut from whichever ROM is there and completed when the second one comes.
- Super Metroid and A Link to the Past alone: Custom's Item placement has Original spots, which puts each item where the
  original game has it (read from your own ROM; dungeon keys stay in their dungeons), so the game can be played unshuffled
  with any of the other options, such as Quick morph. The rows that would shuffle or change the logic (swords, dungeon
  items, item pool, boss shuffle and the like) turn grey and read Original. Like every Custom run it stays local. ALttP's
  Inverted world state can't be played this way.
- A Link to the Past alone: the Original preset is called Original randomized.
- Custom: one Next row at the end of the list; the second Next button beside it is gone.
