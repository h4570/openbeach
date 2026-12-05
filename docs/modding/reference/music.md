# Music mods

Put MP3 files directly under `music/` in a mod. Music-only mods can use `"scope": "presentation"` in
[`mod.json`](mods.md#modjson). Saves and replays leave presentation mods out.

Give each new track a distinct filename with the lowercase `.mp3` extension. Use the `night-` prefix for a night track.
Other names default to day. For example, `music/boardwalk.mp3` plays by day and `music/night-pier.mp3` plays by night
in automatic mode. Use lowercase names across mods for consistent results on case-sensitive filesystems. The playlist
skips subdirectories and files it cannot read as MP3 audio.

To replace a built-in track, use its exact filename (`day1.mp3` through `day6.mp3` or `night1.mp3` through `night6.mp3`).
The replacement uses the existing playlist row and its day/night setting. For any shared filename, the last active mod
that provides it wins under the normal [layer rules](mods.md#layers).

New tracks are appended in filename order. The player can reorder them, change their day/night setting, or remove them
in the music panel. Disabling a mod hides the rows it alone provides. Re-enabling it restores their saved positions and
day/night settings. Tracks removed in the panel stay removed until the player resets or rescans the playlist. The local
`music/` folder still follows the existing rescan behavior.

## Script playback
> **Stability:** `experimental` — These presentation controls and the world-script hint may change before stabilizing.

Presentation Lua scripts (`api: 1`) can read the playlist with `obl.music.tracks()` and `obl.music.current()`, then use
`obl.music.next()`, `prev()`, `play(name)` and `set_mode("auto" | "day" | "night")`. Track names are playlist filenames, such as
`day1.mp3`. `current()` returns `nil` when audio or the playlist is unavailable; an unavailable playlist has no tracks, and its
playback calls do nothing. These calls change no world state, save, replay or world hash.

A world mod can cue a playlist filename with `Function PlayMusic;` after setting `Arg1`. It does nothing without audio and changes
no simulation state, saves, replays or world hashes.

The L0 tests use the pack's synthetic day/night tracks: `tests/l0_mod_music_control.txt` covers the presentation API and its hash
golden, and `tests/l0_world_music_hint.txt` covers `PlayMusic` against the same unmodded hash trace.
