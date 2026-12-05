# Modding: reference

Exact contracts for mod authors and engine developers: the file formats of a mod (`mod.json`, text and catalog patches),
the layers the resolver reads, the start-up check, and the save and replay rules. Later pages will add the formats of
the DSL commands and the actions.

| Topic | What it covers |
|---|---|
| [mods.md](mods.md) | Mods as packages: the `mod.json` manifest, the activation setting, the layers of the resolver, the start-up check, text and catalog patches, saves and replays, and the tests that cover them. |
| [music.md](music.md) | Add day and night MP3 tracks, replace soundtrack files, see how playlist edits survive mod changes, and use experimental script playback controls. |
| [buildings.md](buildings.md) | Building records (`obl.building` v2), own icon/preview sprites, behaviors open to mods, and `tools/make_sprite.py`. |
| [events.md](events.md) | Event records (`obl.event` v2) and the experimental `cast` declaration for show performers. |
| [vehicles.md](vehicles.md) | Vehicle records (`obl.vehicle` v2) and the experimental handling `behavior` field. |
| [scenery.md](scenery.md) | Scenery records (`obl.scenery` v2): the icon sheet frame and the experimental `icon_sprite` of the scenery panel and preview. |
| [hd-assets.md](hd-assets.md) | HD assets: `scale` in sprites and images, `make_sprite.py --scale`, the planes of building sprites, and why HD sprites ship in world mods and keep the world hashes. |
| [guest-needs.md](guest-needs.md) | **Stability:** `experimental` — mod-defined guest needs (`obl.guest_need` v1), guest-set preferences/limits, serving buildings, panel text, scripts, and save/hash rules. |
| [disasters.md](disasters.md) | **Stability:** `experimental` — mod disaster kinds (`obl.disaster` v1), scheduling them, their events, and effects in the world (`PlayEffectAt`, `TintScreen`, `FlashScreen`). |
| [data-patches.md](data-patches.md) | Set or merge a member, address an array by key, append records, and resolve conflicts between mods. |
| [gui-patches.md](gui-patches.md) | GUI layout patches (`gui/<layout>.patch.json`, `obl.gui_patch` v1): control IDs, slots, anchors, patch operations, `Mod:<id>.<event>` button actions, and runtime control lookup. |
| [actions.md](actions.md) | Named game actions with their default keys, how a mod declares, moves or takes over an action, the player's `[Keys]` section, and key conflicts. |
| [object-scripts.md](object-scripts.md) | Object scripts (`scripts/object/*.obs`), `scripts/object_vocabulary.patch.json`, per-type guest/staff script selection, the built-in DSL functions and values, and experimental generic functions for mod characters. |
| [scripting.md](scripting.md) | Presentation scripts: `scripts/presentation/*.lua`, the `presentation` scope, the lifecycle, the sandbox and its limits, the `obl` API, the commands open to scripts, the per-mod and per-game stores, the API version and the interpreter. |
| [script-commands.md](script-commands.md) | Commands available to Lua presentation scripts, their fields and executor checks, and replay behavior. |
| [screen-backdrops.md](screen-backdrops.md) | **Stability:** `experimental` — wide pictures behind the 800x600 front-end screens (`images/screens/<key>_wide.png`), their placement file, when they show and on which hosts. |
| [recipes.md](recipes.md) | Asset recipes (`recipes/*.json`, `obl.asset_recipe` v1): deterministic integer/fixed-point image operations, PNG and indexed `obl.sprite` outputs, `mod-cache/<id>/` caching, missing sources, and the presentation scope rule. |
| [world-options.md](world-options.md) | **Stability:** `experimental` — `world_options` of a world mod, `ModOption.<id>` in world scripts, the new-game choice, the values in saves and replays. |
| [world-scripts.md](world-scripts.md) | World mod scripts: `scripts/world/*.wsc`, load order beside the scenario script, per-script state and variable budgets, refused winning/losing calls, save/replay behavior; **Stability:** `experimental` — `OnEvent` hooks, `ModVar` variables and presentation-only `PlayMusic`. |
| [scenarios.md](scenarios.md) | Mod scenario sets (`scenarios/sets/<id>.json`, `obl.scenario_set` v1): ids, unlock rules, pictures, texts, scenario scripts, progress, saves and replays. |
| [check-mods.md](check-mods.md) | Check an active mod list or one source directory in a terminal or CI. |
| [Mod API and format versions](api-versions.md) | Compatibility and deprecation policy for scripts, patches and data. |
| [Mod API surface inventory](api-surface/index.md) | The checked-in inventory of public names, stability, deprecation aliases and release history. |
| [Format schemas](formats.md) | JSON schemas for pack and mod data. |
