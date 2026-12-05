# World options

> **Stability:** `experimental` — `world_options` and `ModOption.<id>` may change before stabilizing, until a real mod (official or ported) uses them (#175).

A world mod offers choices for a new game: start cash, hazards on or off, a difficulty. The values are chosen when the game
starts, then stay fixed for the life of the world. A mod that would otherwise ship one scenario per combination ships one script
that reads the options.

## Declaring options
`world_options` in `mod.json` lists at most 32 options of a **world** mod; a presentation mod that declares them is refused at
start-up ([mods.md](mods.md#start-up-check)). An entry has the fields and the types of a [setting](mods.md#settings) (`id`, `type`, `label`,
`hint`, `default`, and `options` or `min`/`max`/`step`), with one more rule: every value is a whole number a script can hold, so a
number option's `min`, `max`, `step` and `default` must be whole and within 32 bits.
```json
"world_options": [
  { "id": "cash", "type": "number", "label": "Start cash", "min": 0, "max": 100000, "step": 1000, "default": 10000 },
  { "id": "rich", "type": "toggle", "label": "Daily bonus" },
  { "id": "tier", "type": "choice", "label": "Tier", "options": ["low", "mid", "high"], "default": "mid" }
]
```
Options are not settings: they are not in `openbeach.ini`, the mods screen does not show them, and nothing reads them during
play except the world's own copy.

## Reading them
A world script of the mod reads `ModOption.<id>` wherever a value is read (`If`, the right side of `Set`, `Add`, ...). It is read-only.

| Type | `ModOption.<id>` |
|---|---|
| `toggle` | `0` or `1` |
| `choice` | the index of the chosen option in the list (`"high"` above is `2`) |
| `number` | the number |

A script reads only its own mod's options; an id the mod does not declare, and any read from the scenario's own script, give `0`.
Startup runs `OnEntry` of `STATE_WORLD_STARTUP` with the options already known, so `Set PlayerCash ModOption.cash;` starts the world
with the chosen cash ([tests/mods/l0_world_options](../../../tests/mods/l0_world_options)).

## Choosing
- **New game:** every option takes the value chosen for this start, else its `default` (tests, the command line, a start with no
  choice).
- **Picker:** when an active mod declares options, Play on the scenario screen and on [More scenarios](../players/scenarios.md)
  opens a **New game options** screen: one row per option, grouped by mod, with its label, hint and arrows that step the value.
  **Play** starts the world, **Back** returns. The screen shows the last choice again until the game is closed.
- **Test command:** `world-option <mod> <id> <value>` before `boot-gameplay`: a toggle takes `1`/`0`/`on`/`off`, a choice an option's
  `value` (its text), a number its value. An unknown mod (not active, or a presentation mod), an unknown option or a value the
  option does not take is a `FAILED` line. The choice counts for the next new game only and ends with the script.
- **Load and replay:** the values the save or replay recorded stand in for any choice. A save made before the mod declared an
  option, or without the key, gets the defaults.

## Saves and replays
A world with a mod that declares options writes them as `header.mod_options` in the save ([saves](../../architecture/data-formats/saves.md#mods))
and as a `mod-options <mod>.<option>=<value>,...` line after `mods` in the replay header
([replay file](../../architecture/commands.md#replay-file)), by mod id then option id, as script values (a choice as its index). The world hash has a
`ModOptions` class only then. A world without such a mod writes none of it, so its saves, replays and hashes stay as they were. A
replay applies its recorded values at the start and is refused when one names a mod that is not active or a value its option does not take.
A replay that starts from a save takes the values from the save.

## Tests
`mod_pack_test` (parsing, scope, values, the choice and what a load takes), `command_recorder_test` (the replay line);
`tests/l0_mod_world_options.txt` (the chosen cash, a save and reload that keep the values although another choice is pending),
`tests/l0_mod_world_options_default.txt` (defaults), `tests/l0_mod_world_options_replay.txt` with `tests/replays/l0_world_options.replay`
(recorded by `tests/replays/l0_world_options.record.txt`), `tests/l0_mod_world_options_picker.txt` (the picker, clicked through
from the main menu) and `tests/l0_mod_world_options_picker_extra.txt` (the same from More scenarios). The test command `mod-option-report <mod>` prints the world's values.
