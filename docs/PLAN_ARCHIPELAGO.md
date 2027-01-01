# Archipelago: joining a multiworld with SMZ3, A Link to the Past or Super Metroid

[Archipelago](https://github.com/ArchipelagoMW/Archipelago) (MIT) is a multiworld: every player plays their own game and
the items of all of them are shuffled together. The app becomes an Archipelago **client**: the group generates its
multiworld with Archipelago as always, and the player opens their patch file here instead of installing Archipelago, SNI
and an emulator. Facts below were read in release 0.6.8 (`54803be`) and in files it generated.

## Decisions

| Topic | Decision |
|---|---|
| Role | Client only. The app does not generate multiworlds, host rooms or write YAML files |
| Games | The three official worlds: Super Metroid, SMZ3, A Link to the Past. Map Rando has no official world |
| Platforms | PC (Linux, Windows, macOS), browser, Android, 3DS |
| Runs | A normal run in the list of its game, marked `"archipelago":true` in its settings, with its own ROM. Several at once |
| Kept apart | Never on ladders, daily, monthly, weekly, races, Drafts, co-op or world goals; no world goal notices |
| ROM | The app applies the patch and nothing else: no sprites, music, nor the fixes and shortcut hooks each host writes at launch |
| Save states | Allowed: items are asked for by index, so an older state gets again what it lacks. No rewind |
| Tracker | Items, bosses, map and collected checks. No "in logic" marks: the seed and its logic are Archipelago's |
| Offline play | Allowed. Checks wait in the save RAM and go out on the next connection |
| Address and password | Kept beside the run on this device (`runs/slotN.ap`), never in the settings, a log or a sync |

## The patch file

A zip with `archipelago.json` and one data file. The manifest gives `game`, `player`, `player_name`, `server` (often
empty), `base_checksum`, `compatible_version` and `procedure`.

| File | Procedure | Base |
|---|---|---|
| `.apsm` | `apply_tokens`, then `write_crc` | Super Metroid JU |
| `.apsmz3` | `apply_basepatch` (both ROMs joined into 6 MB, then `zsm.ips`), then `apply_tokens` | Both |
| `.aplttp` | `apply_bsdiff4` | A Link to the Past JP 1.0 |

- Tokens: u32 count, then u8 type, u32 offset, u32 size and data. Types: 0 write, 1 copy, 2 fill, 3 and, 4 or, 5 xor.
- Files named `.apm3` or `.apz3` are not taken.
- A manifest without `procedure` is an old bsdiff4 file (`delta.bsdiff4`). An unknown step, a `compatible_version` above 7
  or a game that is not one of the three is refused with its reason.
- `zsm.ips` is not in the patch: the app ships it (from `worlds/smz3/data`). The joined ROM's MD5 before it is
  `3a177ba9879e3dd04fb623a219d175b2`, checked every time.
- Every offset and size comes from a file a stranger may have made: all of them are bounds-checked, output is capped at 8 MB,
  and so are the steps (16) and the bytes copied (128 MB). Text from the file is cleaned before it is shown.
- bsdiff4 needs bzip2 and the zip needs inflate. Both decoders are small files of ours in `core/ap`, on every platform.

## The connection

Text JSON over WebSocket. `archipelago.gg` rooms use TLS; a room on somebody's PC does not. The official client tries
`ws://` and then `wss://` when the address has no scheme; the app does the same outside the browser. An https page can open only `wss://`
(and `ws://localhost`), so the browser says so when a plain room is asked for.

`core/net/smz3_ws.c` cannot carry this (binary, 125 bytes, no TLS), and co-op depends on it, so a new client is
written beside it: `core/net/smz3_wss.{c,h}`.

- Text messages of up to 16 MB (4 MB on 3DS), fragments, pings, close codes, output that waits and is never dropped.
- `permessage-deflate`: the protocol calls uncompressed connections deprecated. The app offers it and sends uncompressed
  frames, which the extension allows. The server keeps its window between messages, so the app keeps the last 32 KB.
- TLS with mbedTLS: 3.6 LTS fetched at a pinned tag for PC and Android (`tools/fetch-mbedtls.sh`), devkitPro's
  2.28 on 3DS. Certificates and host names are always checked, with the CA bundle built into the app.
- In the browser the same interface wraps the page's WebSocket.

## The session (`core/ap/smz3_ap.c`)

1. `RoomInfo` arrives. The seed name is kept with the run; another seed at that address stops with "another multiworld".
2. `Connect` with `name` = base64 of the ROM's 21-byte name (what SNI clients send), the game, a uuid, version 0.6.8, the
   run's `items_handling`, the password (null when none), `slot_data: false` and tags `["AP"]`, plus `DeathLink` when on.
   The version carries `"class":"Version"`. Without a port the address means 38281.
3. `Connected`, and later `RoomUpdate`: players, hint points, checked and missing locations. `ConnectionRefused` is told in plain words: password, slot, game, version.
4. `ReceivedItems`: index 0 replaces the list; the expected index appends; anything else sends `Sync` and all checks.
5. The names of items and locations: `GetDataPackage` one game at a time, only what is missing, kept on disk by checksum.
   Without them the messages show the player only. The game itself never needs them: its text is in the ROM.
6. New checks go out as `LocationChecks`; all known ones again after each reconnection. The goal goes as `StatusUpdate` 30.
7. `PrintJSON` fills the log (items, hints, chat, joins). `Say` sends chat and commands (`!hint`, `!release`, `!collect`...).
8. DeathLink: `Bounce` with tag, time, source and cause. One's own echo, by time, is ignored.
   `Say` takes printable text only. Locations are scouted only when the room listed them: an unknown id closes the connection.
9. A lost connection is retried after 2, 4, 8... up to 30 seconds, for as long as the run is open.

## The games (also `core/ap/smz3_ap.c`)

After each emulated frame, with the work RAM and the save RAM. At most one item is delivered per frame. How many were
delivered is always read from the game's memory, never kept by the app: a new file, or an older state, gets them again.
Locations seen are written to `runs/slotN.ap` before the game's read count moves, so a check made offline survives a new
game (SMZ3's wipes its queues) and a crash.

**Super Metroid.** Name at ROM `0x7FC0`, `SM` and digits. Ids: locations 82000 +, items 83000 +. From version 30 `items_handling` is the byte at `0x277F06`,
before it 1. Flags at `0x277F04`: 1 DeathLink, 2 survive with reserves, 4 collect.
Checks: list at SRAM `0x2700`, 8 bytes each, location = word at +4 `>> 3`, read count `0x2680`, write count `0x2682`.
Items: `0x2000 + 4n` = player (u16), item, location (`0xFF`, or the location of an own item when they are remote); count
at `0x2602`, at most 384. Nothing is written until the ROM has set its queues up (`0x3064` = `0xCAFE`). Goal: `$0998` is `0x26` or `0x27`. Dead: `0x13` to `0x1A`. A death received: `$09C2` = 1, `$0A50` = 255 and,
unless survive, `$09D6` = 0 (health and reserves are 16 bits). Players above 65535 show as 0.

**SMZ3.** Name at `0xFFC0`, `ZSM`. Ids: locations 85000 +, items 84000 +. A digit at [7] means the new queue. SRAM base `0x4000`. New queue: read and write
counts at `+0xD3C`/`+0xD3E`, entries of 2 bytes at `+0xDA0`; received count at `+0xD38`, entries (player, item) at `+2n`.
Old queue: `+0x680`/`+0x682`, 8 bytes at `+0x700`; received count `+0x602`, 4 bytes at `+4n`. In an entry, bit 15 is
Zelda (+256), location = the rest `>> 3`; 486 to 492 become 452 to 458. `items_handling` 5. Goal: `$0998` `0x26`/`0x27`
in Metroid, `$10` `0x19`/`0x1A` in Zelda; SRAM `0x33FE` tells the game. The new
queue holds 1691 items, the old one 384; nothing is written until SRAM `0x4D40` matches the 80 bytes at ROM `0xFF50`. Players from 256 show as 0. No DeathLink in this world.

**A Link to the Past.** Name at SRAM `0x2000`, `AP`; flags at SRAM `0x2015`, as above. `items_handling` 1, ids as they are. Only
in modes `7`, `9`, `0xB`, and `0x19`, `0x1A` for the goal. Checks are read from the save block `$7EF000`: rooms, overworld (`+0x280`, bit `0x40`), people
(`+0x410`), `+0x3C6` to `+0x3C9`, shops (38 bytes from `+0x302`, id
`0x400000 + n`), and the room being played (`$7EF4D4`, `$7EF4D6 << 4`). Items: when
`$7EF4D2` is 0, write the item, the player (at most 255, 0 for oneself) and the new count at `$7EF4D0`. Its request
to see an item on the floor (`$7EF4D7`) is off in every ROM Archipelago makes and is left out. Goal: `$7EF443`. Dead: `$10` = `0x12`.
A death received: `$7EF36D` = 0 and `$0373` = 8, not while `$037B` is set. When collect is allowed, checks others
collected are marked, except bosses, Sahasrahla and the Pedestal, and never one that held an item of this player: that
needs a `LocationScouts` of the checked locations.
The location table is generated from Archipelago's source (`tools/ap/gen_alttp_locs.py`).

**Deaths** follow the official client: a death is sent once as it starts, a received one is not sent back, and nothing is
sent within a second of the last one. The blow is repeated every second until the player
dies (or survives, where allowed), since one that lands in a menu is lost. The player can turn DeathLink on or off for the run; the ROM's flag is the default.

## The screens

Designed first on a canvas in the app's own look, then drawn by `core/ui`, so PC, browser, Android and 3DS share them.

- **Home, "Archipelago"**, after Co-op: how it works in three lines, the runs in progress and "Open a patch file".
- **Open a patch**: PC file browser, a file dropped on the window or given on the command line; the browser's and
  Android's file picker, and "open with" on Android; on 3DS the files in `/3ds/SMZ3/archipelago`.
- **Join**: game and player from the patch, room address, password, DeathLink, then Play. Wrong data is told here.
- **In play**: a small mark with the connection's state, notices of items sent and received, and an ARCHIPELAGO tab in
  the tracker with players, checks, the log and the command line.
- In the run list, an Archipelago run shows its mark and the player's name.

## Order of work

1. `core/ap`: inflate, bunzip2, zip, bsdiff, tokens. Same bytes as Archipelago's own ROMs.
2. `core/net/smz3_wss`, mbedTLS and the certificates.
3. `core/ap/smz3_ap.c`: the session and the three games.
4. PC: import, run, thread, tab, notices. Then browser, Android, 3DS.
5. The cases below, on each platform.

## Cases to go through

| # | Case |
|---|---|
| P1 | ROMs byte for byte as Archipelago makes them: 3 games, many seeds, with their options (keysanity, entrances, doors, areas, bosses, remote items, sprites, race mode) |
| P2 | Damaged, cut, hostile and foreign files; another game's patch; missing base ROM; older formats |
| N1 | `ws://`, `wss://`, no scheme, wrong port, no server, bad certificate, wrong host name |
| N2 | Large and split messages, compression on and off, ping, server closing, server killed and back |
| S1 | Wrong password, wrong slot, another seed at the address, version refused |
| S2 | Items: own, from others, several at once, start inventory, `!getitem`, more than 255, player over 255 |
| S3 | Checks: made online, made offline and sent later, after a reload, after an older save state |
| S4 | Sync: index mismatch, two clients on one slot, save file erased, second save file |
| S5 | `!release`, `!collect`, hints, chat, unicode names |
| G1 | Every location of each game reaches the server with the right id |
| G2 | Every item of each game is received and changes the inventory |
| G3 | Goal of each game, and nothing sent after a wrong one |
| G4 | DeathLink sent, received, in menus, with survive, off, no loops |
| G5 | A whole multiworld of the three games finished by simulated players |
| U1 | Import, join, leave, continue, delete, several runs; the screens on each platform and size |
| U2 | Normal runs, ladder, daily and co-op unchanged; nothing of an Archipelago run reaches our server |
| X1 | The same on browser, Android and 3DS |

## What was tested

With Archipelago 0.6.8's own generator and server, in simulators, emulators, a headless browser and a Mac, and in a room
of archipelago.gg with the patches its page gives. An AYN Thor is the one real console it ran on:
no real 3DS, phone or Windows PC yet.

| Where | Done |
|---|---|
| Core | 117 patches of 39 random multiworlds, all the same bytes as Archipelago's. 40,000 damaged or hostile patches under address and undefined-behaviour checks. Every location and every item of each game. The three goals after 665 checks in random order with the room restarted midway: tanks and ammo as the multiworld says. DeathLink with and without survive; `!release`, `!collect`, hints, two clients on a slot |
| archipelago.gg | The three games from PC, browser, Android and 3DS: the patch brings the address, one press joins. Checks, items and chat from one player to another |
| PC | All of U1, N1 and S1, save states, two windows, a file dragged from another program, the AP tab with a gamepad, the three games one after another; the Windows build under Wine |
| Mac | Apple silicon: the three games in archipelago.gg, with items from another player. Intel: it builds |
| Android | Emulator: the three games, wrong file and password, damaged file, server down, offline, secure address, delete, two screens, copy and paste in the chat |
| AYN Thor | The real console, in archipelago.gg: the three games, the file picker, items received, a chest opened by playing sent to another player, the AP tab by touch and the chat with its keyboard. Co-op against a PC in the three games |
| 3DS | Azahar: the same, and the touch keyboard, also in the chat of a race and of the daily |
| Browser | The three games from a page over https; a room without encryption is refused with its reason |
| The rest | Co-op's 122 checks; races, a refused run, co-op room and draft on staging; the daily in the three games |

## Not doing

Generating, hosting, trackers of other games, Archipelago's own sprite adjuster, and custom worlds.
