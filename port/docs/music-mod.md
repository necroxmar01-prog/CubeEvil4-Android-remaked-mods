# Music mod pack

A mod pack can replace the game's battle and exploration music with your own tracks (wish of DevJunior, 19.11.2026).
The files stay yours: nothing of them goes into the repository.

## Files

Put them in a folder `music` of a mod pack (`mods/<pack>/music/`, added through the app's menu, Mods), as OGG Vorbis,
MP3 or 16-bit PCM WAV, any sample rate; anything else the phone plays (AAC / M4A, Opus, FLAC, WebM) goes through
Android's own decoder. The file's content decides, not its name. The name says when it plays (upper or lower case):

| File | Plays |
|---|---|
| `village_explore` | in the village (rooms 1xx) |
| `village_battle` | in a fight in the village |
| `castle_explore`, `castle_battle` | the castle (2xx) |
| `island_explore`, `island_battle` | the island (3xx) |
| `explore`, `battle` | any zone without its own file |
| `mercenaries_battle` | The Mercenaries, any character |

More places (23.12.2026); the narrowest one that has a file wins:

| File | Plays |
|---|---|
| `r103_battle`, `r103_explore`, `r103` | one room, by its number (the app's list shows the number of the room you are in); `r103` alone for both |
| `boss_dellago`, `boss_gigante`, `boss_mendez`, `boss_verdugo`, `boss_salazar`, `boss_krauser`, `boss_u3`, `boss_regenerator`, `boss_saddler` | the fight with that boss |
| `boss` | any boss without its own |
| `salvador` | a chainsaw Ganado hunts Leon |
| `merchant` | beside the merchant |
| `village_<part>_battle` / `_explore` | forest, town, farm, valley, lake, church, dam, cabin, paths |
| `castle_<part>_battle` / `_explore` | gate, halls, garden, sewer, mines, ruins, tower, range |
| `island_<part>_battle` / `_explore` | landing, lab, prison, works, laser, ruins, final |
| `interior`, `<zone>_interior` | rooms the game keeps silent |
| `title`, `gameover` | the title screen, Leon's death |

In a fight: room, boss, chainsaw, part, zone, `battle`. Else: room, merchant, part (these also play where the game is
silent and before an enemy was seen), zone, `explore`. Which rooms make a part: `areaOf` in `port/whole/runtime/music.cpp`.

**In the app** (Mods or Audio, "Songs by place"): pick a file of the phone for any of these; they make the pack "My music",
which wins over the other packs' songs, and count after a restart of the game.

**A music pack's own songs** (23.12.2026): tap the pack in the Mods list. Each of its songs is listed with its length, where it
plays and when; tap one, it plays while you pick its places (this room, a zone, a part of it, a boss, a moment). One song can have
several places. "Find songs on your device" in the same list copies one or more songs of the phone into the pack. The file's name no longer counts then, and any sound counts, also one put aside as `.bak`: the pack keeps the list
in the hidden file `.music-places` beside its `music` folder (`<place><tab><file>` a line; `re4_mod_music_pack_file`). The last pick
of a place wins, here or in "Songs by place".

Example: `mods/Remake Music/music/village_battle.ogg`. Each track loops; tracks change with a 1.6 s crossfade.

## When

- **Battle:** a Ganado has found Leon (seen or heard him, or another raised the alarm; up to 30 m), or another enemy
  (dogs, bosses) is within 12 m, for half a second; it ends eight seconds after none of that. Sneaking past unaware
  Ganados keeps the exploration track. The merchant, chickens, crows, fish, traps and vehicles do not count. Short
  breaks (a kick's or finisher's prompt, a menu for a moment) keep the track.
- **Exploration:** in a room where an enemy was seen since entering it, while the game itself plays room music. Save
  rooms, the merchant's rooms and rooms the game keeps silent keep the game's own music (or silence).
- **Never:** in cutscenes, movies, Leon's death and when the player is not Leon: the game's own music.
- While a track plays the game's music gives way (patch 0929); its sound effects and ambience stay. The tracks have
  their own slider on the app's AUDIO page, "Mod music"; the page's music button off silences them too.

The log (`music:` lines) tells when a battle starts and ends and which track plays.
