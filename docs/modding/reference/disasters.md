# Disasters and effects of mods

> **Stability:** `experimental` — the `obl.disaster` record, mod kinds in `Disaster`, the effect functions, `SelectGuestsInWater`, the object
> function `PlayEffect` (world scripts call `PlayEffectAt`) and the saved `world.effects` may change before stabilizing, until a
> real mod (official or ported) uses them.

## A disaster kind
A world mod adds a kind with `catalog/disasters/<key>.json` and names it in its `catalog/index.patch.json` (`"add": {"disasters":
["jellyfish"]}`, [mods.md](mods.md)). At most 32 kinds; a key may not be a built-in kind's.
```json
{ "format": "obl.disaster", "version": 1, "key": "jellyfish", "name": "JF_NAME", "warning": "JF_WARNING", "duration": 1 }
```
`name` and `warning` are text keys; `duration` is in game hours (above 0, up to 720).
The optional `icon` field is reserved. The catalog reads it and validates its sprite key syntax. The game has yet to display it.

## Scheduling and what happens
`Disaster jellyfish Day 0 Time 9.5;` schedules it like a built-in one; `Duration` overrides the record's. A mod kind may only be
scheduled in `STATE_WORLD_STARTUP` (a load rebuilds the schedule from it; anywhere else stops the game). While no scheduled event has
started, a world script can add an event earlier than lines already in the schedule. The manager inserts it by day and time, so a mod
can add either a built-in or mod disaster to a scenario that already has disasters. Once an event has started, earlier insertion is not
allowed.

When it starts, the message list gets the name and the warning, and the warning also opens in the message box of the built-in beer
shortage (a pack without a `MessageOKBox` dialog, such as L0, shows only the lines). The engine does nothing else: a world script reacts
to `OnEvent DisasterStarted jellyfish` and `OnEvent DisasterFinished jellyfish` ([world events](world-scripts.md#world-events)) with the
[resort effects](world-scripts.md#effects-on-the-resort). `obl.game.resort().disasters` lists a running mod kind by its key.

## Runtime controls

The experimental `StartDisaster` function queues a built-in or mod kind by key with a duration in game hours.
For built-in kinds, the first scheduled event of that kind supplies its settings. In the absence of a matching entry,
sharks and lightning use the map's event area, water contamination uses a severity of 0.5, and beer shortage
replaces the first beer with the second. A strike without a configured target uses the event area. The effects of
lightning and strikes require thunderstorm weather.

`SuppressDisaster` can be called at start-up with a `ModOption` or during play. It drops due occurrences of the selected
kind and cancels running ones with the usual `DisasterFinished` event. Allowing that kind again permits future
occurrences. See [runtime controls](world-scripts.md#runtime-disasters-weather-and-arrivals) for arguments and save behavior.

## Effects in the world
Mod world scripts call these functions (registers and limits as for the other [resort effects](world-scripts.md#effects-on-the-resort)).
Durations are game minutes, above 0 and up to 10080; at most 64 effects run at once. A sprite is the name of a sprite of the pack or of
an active mod.

| Function | Arguments | What it does |
|---|---|---|
| `PlayEffectAt` | Arg1: sprite (text), Arg2: tile column, Arg3: tile row, Arg4: minutes | The sprite's first animation at the tile. |
| `PlayEffectOn` | Arg1: sprite, Arg2: object id, Arg3: minutes | The same following an object; it ends when the object is gone. |
| `TintScreen` | Arg1: colour (text, `"RRGGBB"`), Arg2: strength above 0 up to 1, Arg3: minutes | Colours the world under the GUI. |
| `FlashScreen` | as `TintScreen` | The colour fades out over the time. |
| `SelectGuestsInWater` | Arg1: guest type key (optional) | Selects the guests on a sea tile for the next effect functions. |

An [object script](object-scripts.md) has `PlayEffect` too: Arg1 sprite, Arg2 minutes, on the caller.

That an effect runs is simulation: it starts and ends on a tick, is saved (`world.effects`) and is part of the world hash while it
runs. How it is drawn is presentation and changes nothing. A world without effects writes no key and hashes as before.

## Tests
`tests/l0_mod_jellyfish.txt` (`tests/mods/l0_jellyfish`): the warning lines, swimmers losing happiness, effects in the sea with a
golden image, a save during the disaster, and its end. `effects-report` gives `count= sprites= tints= flashes=`.
`tests/l0_mod_play_effect*.txt` covers object script effects, removal of an effect's target, and script refusals.
