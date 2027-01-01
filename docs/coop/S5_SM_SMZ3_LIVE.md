# S5: co-op in Super Metroid and SMZ3, with partners on screen and shared enemy deaths

Follows [PLAN_COOP.md](../PLAN_COOP.md), [S4_SM_SHARING.md](S4_SM_SHARING.md) (progress sharing, built and switched off)
and [PLAN_COOP_OVERLAY.md](../PLAN_COOP_OVERLAY.md) (partners drawn by the app, A Link to the Past alone).

## What changes

1. Co-op rooms are offered in Super Metroid and SMZ3 too, with the plain settings of each game. Not in Map Rando.
2. In Super Metroid the partners' Samus shows in the same room: body, suit colours, shots, name.
3. In SMZ3 a partner shows when both are in the same game and place: Link in ALttP, Samus in Super Metroid.
4. An enemy a player kills dies in the games of the partners in the same room or area, in the three modes.

One shared module does 2-4: `core/coop/smz3_coop_live.c`. The hosts call it after each frame, hand it the messages that
come in, send the ones it has ready, and draw the pieces it returns with the code they already have. The co-op ROM of SMZ3
and Super Metroid has a few hooks (below); the ROMs of a single player do not change by a byte.

## Can an enemy killed by one player die for the others?

Yes, in both games, and without imitating the death: the game is asked to run its own.

Both games load a room's enemies from a list in the ROM, so an enemy has the same identity in every player's game:

| | Identity | Killed when |
|---|---|---|
| ALttP indoors | room `$A0` + list index `$0BC0+k` | bit in `$7FDF80 + 2 * room`, or the state change below |
| ALttP outdoors | area `$8A` + block word `$0BC0+2k`, and which of the 3 lists `$7EF3C5` picks | state `$0DD0+k` goes from 8-11 to 1, 2, 3, 5, 6 or 7 (an enemy that scrolls away goes to 0) |
| Super Metroid | room `$079B`, enemy list `$07CF`, slot | the slot's id `$0F78+s` goes to 0 and the kill count `$0E50` rises |

Asking the game for the death (tried in the emulator on 2026-12-30, indoors, outdoors and in the Parlor, one enemy off
screen):

- ALttP: `$0CE2+k = $FA` (pending damage) and `$0EF0+k = $18`. The game's own damage routine kills it two or three frames
  later: poof, prize, key, special deaths, kill-room doors.
- Super Metroid: `$0F8A+s = 0`, `$0FA0+s = 0`, `$0F9C+s = 1`, `$0F88+s |= 1`, and `$0F86+s |= $0800` in case it is off
  screen. The next frame runs `$A0:A3AF`: explosion, sound, drop, and the kill count grey doors read.

Each player gets the drop of the death in their own game.

Not shared: NPCs, objects, traps, enemies made of several slots, and Super Metroid's elevators, Rippers and Firefleas
(their death darkens the room). ALttP goes by a list of enemy types allowed; Super Metroid by a list of ids refused, plus
the header's part count (`+$14` above 1; Gamets are let through). Rooms with Share progress off (race mode) do not share
deaths.

The message carries the state, not the event: the list of dead enemies of the sender's room, sent when it changes and
every 500 ms while there are any. A lost message or a partner who walks in later needs nothing more. An enemy stays dead
while anyone stays in the room. The death is asked for again until the slot empties.
The list is dropped at a death, a load or the title, where the player's own enemies come back.

### Enemies that come back (Super Metroid, property `$4000`)

Zeb, Zebbo, Gamet, Geega, Zoa, Covern and Rinka die and come back in the same slot: at the death the id becomes `$DAFF` and
the kill count rises. Their entry in the list is `$8000 | deaths << 8 | slot`, and each new count kills the partner's once.
It is let go when the partner's is still hidden in its pipe (`$0F86` bits `$0500`), when the death is from before the partner
came in (first 1.5 s in the room), and a death asked for is not counted, so it does not bounce back. The Rinkas of Mother
Brain's room (`$DD58`) are part of her fight and are left alone.

### Bosses

A boss one player beats dies for the partners in the same room, by its own death: explosions, heart container and prize,
doors, the boss's bit. Whoever is still in the entrance sees it die as soon as it could be hit.

ALttP: the same damage as any enemy, asked for again only if the health did not change within 60 frames (sooner, Moldorm's
and Trinexx's explosions start over). Kholdstare waits for its shell and Trinexx for its side heads. Out of its shell
Kholdstare splits in three the game makes, so all of it goes by the identity `$11`, and it is beaten when the last one is. Blind is made by the
game, so it has the identity `$10`; its flying heads have `$0D90` set. Trinexx takes about 20 seconds more, for its second
half.

Super Metroid: no health is not enough, since most bosses look at it only when hit. `sm_boss_dies` writes what each one's
hit routine writes:

| Boss | Starts its death |
|---|---|
| Ridley | health 0 |
| Draygon | `$A5:9618`: the two lists, function `$9185`; once in the room. While it holds Samus, health 0 alone, and it lets her go |
| Kraid | function `$C360`, health untouched (with 0 he grows first and gets stuck) |
| Bomb and Golden Torizo | `$AA:C99C`, `$AA:D6B2`: list `$B1C8`; Bomb Torizo not while asleep |
| Botwoon | `$B3:A036` |
| Phantoon | `$A7:DDB9`, `$A7:D421`; with the eye open |
| Crocomire | no health: X goes up 2 a frame until the bridge gives way (`$0600`-`$0630`) and `$0FA8` leaves 0. His bit comes later, when Samus walks back left and the skeleton falls |
| Spore Spawn | `$A5:EDFB`: list `$E77D`, and the PLM `$B78F` that opens the ceiling |

Each player still beats their own Agahnim, Ganon and Mother Brain: they take the player away or end the game.

## Pots

Indoors a partner's lifted pots, rocks and hammered pegs go away too, in ALttP alone and in SMZ3. The room numbers up to 16
of them: kind at `$0500+2i`, place at `$0540+2i`, tile attribute `$70+i` while it stands. The sender sends the ones gone;
the receiver's ROM (`LivePots`) runs the game's own `RoomDraw_16x16Single` (`$01:D826`), which puts back the floor kept for
each one. They stay gone while anyone stays in the room, as enemies do. A pot over a key, a switch or a hole (49 of the 643
in the ROM's table at `$01:DB67`) is each player's own, so nobody loses the switch under it. What a pot drops goes to who
lifts it. The pot, bush or rock a partner carries, throws or breaks is drawn too, with the partner's objects (kind 2): the
OAM entries near a sprite `$EC` in Link's hands or in the air, or near its pieces (garnish `$16`).

## Samus

What the emulator shows at the end of a frame (measured in both ROMs, standing, running, spinning, in the air):

- Her pieces are the OAM entries (`$0370`, high bits `$0570`) with tile below `$20`, first name table and palette 4.
- Her tiles come from the two DMA entries `$92:($071F)` and `$92:($0721)`: source (3 bytes) and two sizes, for VRAM
  `$6000`/`$6100` and `$6080`/`$6180`. Rebuilding them from the ROM gives VRAM's bytes exactly.
- Her colours are `$7EC180`, 16 words: suit, charge and damage flashes included.
- Shots: `$0C18+2i` type, `$0B64+2i`/`$0B78+2i` position, `$0CB8+2i` spritemap in bank `$93`; tiles are in VRAM.

So a pose is position, room, two sources and at most 24 entries, plus the tile of the open arm cannon. Sprite packs change pixels and never addresses, in both
ROMs. Skins: the pose carries a hash of the sender's Samus tiles. When it is the receiver's own, tiles come from the
receiver's ROM. If not, the receiver asks for the tiles it lacks and keeps them. A pose is drawn whole or not at all: while
one lacks tiles, her last whole pose shows, and before the first one, the receiver's own Samus in her own colours.

The grapple beam and the power bomb blast go in kind 12: the beam's two ends, drawn with the beam's tiles in
VRAM and its colour `$7F91`, which only the shooter's palette holds; the blast's centre, radius and colour, which each host
adds to the picture line by line.

Names that would overlap stack upwards, or downwards from the HUD when there is no room above.

## Messages (after kinds 1-5 of smz3_coop_pose.h)

| Kind | Content | When |
|---|---|---|
| 6 dead enemies | game, place, list, count, up to 56 words | on change, and every 500 ms while not empty |
| 7 Samus | x, y, room, shown, skin hash, the two sources with their sizes, entries of 4 bytes | every 50 ms |
| 8 colours | 16 words | on change (at most every 50 ms) and every second |
| 9 shots | room, count, up to 10 of x, y, spritemap | every 50 ms while any, one empty after |
| 10 tiles wanted | seat, up to 39 sources | at most every 100 ms while some are missing |
| 11 tiles | up to 3 of source + 32 bytes | answering kind 10, while the sender's last second leaves room |
| 12 effects | grapple beam and power bomb blast | every 50 ms while any, one empty after |
| 13 pots gone | ALttP room, a bit per pot | on change, and every 500 ms while not empty |

All fit the relay's 124 bytes. The relay drops what passes 120 messages a second, so every message out is counted and the
tiles only go while the count is low (`SMZ_TILES_HZ`). ALttP alone answers no kind 10. Apps without this code ignore kinds above 5, so ALttP rooms with older apps go on as today and
`versions.js` does not change.

In SMZ3 the Link pose (kind 1) goes out while ALttP runs and the Samus one while Super Metroid runs; each side draws only
the partners in the game it is running. The Link block upload works in SMZ3 as in ALttP: the combo ROM holds the same
bytes at `0x408000 + bank * 0x10000`.

SMZ3's ALttP half shares what ALttP alone does: what partners throw, their sounds, cut bushes, torches, opened doors and
walls, chests, and heads on the game's world map. The hooks are the same sources (`tools/coop/*.asm`) built a second time
for bank `$4C`, which sees no low RAM through its data bank; `core/gen/smz3_puppet_data.h` holds the result.

## Progress

S4's sharing, now switched on, with two additions:

- A run closed and opened again goes on from its saved state in the three games. Killed in play, it comes back to the
  same place with its clock at the last state kept: every 30 s on PC (seen in the three games), 10 s in the browser (SMZ3,
  Chrome killed), a minute on Android (Super Metroid), two minutes and the next black screen on 3DS (SMZ3, Azahar).
  On PC a thread writes it through to the disk, and only then does the new file take the old one's place, for a power
  cut (`store_later` and `store_keep`, pc_store.c: one thread, in order; the app ends after the last one, and a write
  that fails is told to the player and done again). On 3DS, HOME, the lid and the game menu put the clock of that moment
  in the run's file (`clockKeep`); the APT hook runs on the main thread between frames and waits for the thread that
  writes the two-minute state. Neither was run yet, only read and built. What the partners were told since comes back from the room. Each player has their own clock: the room holds none.
- A new file started in the same room gets everything found so far again (`smz_coop_new_file`), and does not take the
  room's small keys away. It is told by the title or file select, then a play time of 0.

A player who joins late, or gets more than 3 items at once, gets them without the game's message boxes: one line says
"N items from the room". Both halves of SMZ3 and Super Metroid do this in the ROM (`smz_rom_quiet_boxes`).

Rooms with Share progress off (race mode) share no bushes and no torches either, in ALttP alone too.

The room shows Your Link, Your Samus and Tunic, those the game has. Partners and pings show on the tracker's map in the
three games.

## Hosts

PC and browser (`pc_coop.c`), Android (`smz3_jni.c`), 3DS (`source/smz3coop.cpp` in the patch): four calls each. The 3DS
reads Samus from its copy of the work RAM at V-blank, as it does Link. Menu: the Co-op row in the three games; the room
shows the game's own sprite, and the tunic row only where there is a Link. Server: `GAMES` takes the three.

## Checks

Two clients through a real server: progress in both new modes, partner on screen, enemy killed by the partner, late
arrival, several places (Crateria, Brinstar, Norfair, Maridia; dungeon, overworld, dark world), a room with grey doors, a
sprite pack, changing game in SMZ3, race mode, and ALttP alone as before. Then the apps themselves: two PC windows in each
game, and rooms of the three games with PC, browser, Android and 3DS together (the last two emulated), where each of the
four kills an enemy and it dies in the other three.

Partners disappear while they are paused.

## Known gaps

- Tried on emulated Android and 3DS, not on the consoles and phones themselves.
