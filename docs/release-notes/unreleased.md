Changes on main since v0.21.0, for the next release's notes.

### Archipelago

- On PC, browser, Android and 3DS: join a multiworld with SMZ3, A Link to the Past or Super Metroid. Open the patch file
  Archipelago made for you (.apsmz3, .aplttp or .apsm), type the room's address and play: no other program is needed.
- Items arrive and leave as you play, and checks made without a connection go out when it is back. An AP tab in the
  tracker has the room's messages, chat and commands. DeathLink is a switch.
- If the room's port changes, open the patch from its page again: the run keeps its progress and takes the new address.
- The group still makes the multiworld with Archipelago itself. These runs stay off the ladders and world goals.

### Co-op in Super Metroid and SMZ3

- On PC, browser, Android and 3DS: up to 4 players share items, doors and bosses, and see each other in the same room with
  their own sprite, shots, grapple beam, power bombs and name. In SMZ3 you see the partners who are in the same game as you.
- Joining late gives you what the room has found with one line, without a message box per item.

### Co-op in all three games

- An enemy one player kills dies for the partners in the same room too, and so do the bosses. Each player gets their own
  drop. A boss's health is each player's own. Everyone still beats their own Agahnim, Ganon and Mother Brain.
- A Link to the Past and SMZ3: a pot, rock or peg one player lifts or hammers indoors goes away for the partners in the
  room, except the ones over a key or a switch, and you see a partner carry, throw and break things.
- With Share progress off, cut bushes and lit torches are no longer shared.
- After a crash or a forced close the run's clock goes on with the game (PC, browser and Android went back to the time of
  the last normal exit).
- SMZ3: rupees shared while you are in Super Metroid reach Link's save at once, so a closed game no longer loses them.
- 3DS: a co-op run or race keeps its place about every two minutes and with the game's own save, so a crash costs little.
- Android: a partner's bombs, arrows and other things have their colours (they were black), partners go behind what covers
  them, and the tracker's cards show each player's own sprite.
- A Link to the Past co-op with someone still on v0.21.0 works as before; they do not see the partners' kills, and they
  can't join Super Metroid or SMZ3 rooms until they update.

### Fixes

- A Link to the Past co-op: a small key taken or spent just as a partner's count arrived is no longer lost or given back.
- PC and browser: after playing a run, entering another game showed the first game's runs, and new ones went to its list,
  until the app was closed. Each game keeps to its own again.
- SMZ3: an item found for the other game shows in the tracker at once, not when that game saves.
- Android: a new run no longer starts with the world goal counts of the run deleted from its slot.
- Android with two screens: the keyboard no longer covers the chat's line on the bottom screen (Android 15).
- 3DS and Android: a crash or an empty battery while saving no longer breaks a run, its save or a save state.
- PC: a run and its saves are on the disk itself before the old ones go, so a power cut no longer empties them. A save
  that fails (a full disk) is now told.
- PC, browser and Android: closed by force just as a new co-op room's game was made, going back to the room before could
  open the new room's game.
- Android: a crash or an empty battery while a run is being made no longer leaves it with a broken game file.
- Android: Options has a Backup row. It saves all your runs in one file where you choose, reads it back, and restores them
  after a reinstall. An update that needs a reinstall opens it first and uninstalls nothing by itself.
- Android: with a folder called SMZ3 made by hand in the phone's storage, a solo run's progress was lost without a word.
- Android and 3DS: a save that fails (a full storage or SD card) is told, and leaving the run then stays or asks first.
- 3DS: a full SD card no longer empties the saved run.
- Android: a solo run is saved every minute of play, as co-op runs were, so a crash or an empty battery costs a minute at most.
- Android: with the storage full the game no longer closes, and making, joining or opening a run says why it cannot.
- Android: going back to a paused race with the storage full keeps the way back, and adding a ROM then says the storage is full.
- Android: an Archipelago run whose session file cannot be read no longer closes the app.
- Browser: a red notice when the browser has no space for the saves, and it tries again by itself. A new run or a room's
  address is stored as soon as play starts.
- An Archipelago run whose session file cannot be read keeps that file: it was written over with an empty one.
- 3DS: the finish proof and the discovered map are written again later when the SD card refuses them.
- 3DS: a crash or an empty battery no longer leaves a broken game file, route, help count or button setup.
- A co-op run whose game file is broken is made again from its room, in the three apps.
- PC, browser and 3DS: a run's file cut short is refused as an empty one is, not opened with what it lacks at zero.
- A broken icon, sprite preview or dungeon map cut from your ROMs is made again at the next start (it stayed blank).
- 3DS: the emulator's settings are written whole too.
- 3DS: the clock kept on HOME, on closing the lid and in the game menu is the exact one, not that of up to ten seconds before.
- Choosing a sprite in a co-op room or before a race leaves the cursor on its row (it jumped to the top).
- A race paused or a ranked run finished with no room for its files is no longer lost: they wait, and are saved and sent
  once there is room (PC, Android and 3DS).
- Going back to a paused race and closing by force in the first minute lost it: the race now goes on from where it was paused.
- Starting a new race with another one paused could open the paused race's game: the old one is now left first.
- Android: with no storage left at all the app says so and waits for room, instead of closing at the start.
- Android: a ranked finish made without a connection goes out when the app opens, also on phones with one screen.
- Android: when the system keeps the saves from the app after a restart, it says so before a daily or a room begins.
- PC and browser: a race the app or the tab closed in can be taken up again from Championship ("Back to the race"), at the
  place of its last half minute, as on Android and 3DS.
- PC and browser: coming back to a paused race no longer tells the rivals again about the bosses and crystals already won.
- Android: a race keeps its place every minute of play, not only when the game menu opens or the app goes to the background:
  after a crash, "Back to the race" went back to the last of those.
- Power cuts: on PC the world goals and results still to send, on Android the folder's record of a file just saved, and on 3DS
  every save and state now reach the disk or the SD card before the old one goes.
