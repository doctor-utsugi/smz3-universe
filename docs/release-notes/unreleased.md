Changes on main since v0.19.1, for the next release's notes. Not built or tested together yet.

<!-- Release order: server/ladder/coop.js (rejoin after an update) must be live before the apps, or updated players are refused. -->

### Online co-op

- Ganon's Tower opens with the crystals of the whole team. Before, the game counted only the crystals each player had
  picked up themselves, so a team with all seven could find the tower shut, and Ganon could stay invulnerable. A run
  already stuck this way is repaired when it is continued with this version.
- When a partner beats Agahnim in Hyrule Castle, his defeat counts for everyone: the castle's portal to the Dark World
  opens, and All Dungeons and Completionist can be finished.
- A co-op run already started goes on after an app update: its code takes the same device back in. Before, the room refused
  any version other than the one it was made with.
- Completionist counts the rupees and small keys a partner found.
- A player who joins late, or comes back after a long time, gets every item the team found. Before, only the first 64
  were given and the rest were lost.
