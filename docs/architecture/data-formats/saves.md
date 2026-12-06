# Data formats: saves

The game reads and writes `obl.save`; the converter imports player saves into this document format.
Saves are player data, but imported saves may contain source texts such as feedback messages. Committed test saves
therefore come only from our own packs.

## Topics
- [saves-dropped-state.md](saves-dropped-state.md): state the old save writer drops and the optional fields that keep it.
- [saves-records.md](saves-records.md): named states, records and lists, and the defaults of missing fields.
- [saves-old-reader.md](saves-old-reader.md): reading the bytes and body of an old `save<N>.dat`, and the checks.
- [saves-old-conversion.md](saves-old-conversion.md): `obl-convert save`, its decisions and the traps of the old format.

## Goals
- Named, typed fields instead of a positional stream: a save survives added, removed or reordered fields.
- Readable and diffable without tools.
- Independent of memory layout and pointer size.
- The slot list reads the header without parsing the body.
- One field model shared with the world snapshot, so saving, loading and hashing cannot drift apart.

## File
`saves/<slot>.json` in the user's data directory, UTF-8, with `format`, `version`, then `header` before the body:
```json
{
  "format": "obl.save", "version": 2,
  "header": {
    "saved_at": 1791561600, "scenario": "s3", "sandbox": false,
    "title": "<text key>", "title_text": "Resolved title at save time",
    "day": 12, "day_time": 0.4375, "cash": 10432.5, "guests": 92,
    "packs": [{ "id": "beachlife-2002", "content_version": "1.0.0", "pack_hash": "..." }],
    "mods": [{ "id": "my_mod", "mod_version": "1.0.0", "hash": "..." }],
    "converted_from": null
  },
  "world": { "map_id": "scenario3", "game_time": 1234.5, "game_day": 12, "script_state": 3, "income_today": 410.25 },
  "map": { "cells": [128, 128], "island_size": 9966, "areas_open": [true], "cell_state": { "terrain": [[16384, 3]] }, "heights": [0] },
  "objects": [{ "id": 17, "kind": "building", "type": "beachbar", "pos": [40, 52, 38.25], "dir": "e" }],
  "managers": { "repair": {}, "feedback": {}, "cleaning": {}, "construction": {}, "weather": {}, "ferry": {}, "events": {} },
  "view": { "camera": [1520, 2210] }
}
```
- **Version 2 only.** `map_id` is the pack-relative map (`maps/<id>/`), not a source path, and no section holds a size
  record. There is no reader for version 1 documents: the schema refuses them, and old `save<N>.dat`
  files convert directly to version 2.
- **Header first.** The writer always emits `format`, `version`, `header` first; the slot list reads with a streaming
  (SAX) parser and stops after `header`. `title_text` lets the list show a title when the text table is missing;
  `packs` names the content the save needs (a different catalog warns, a missing pack fails with the pack's name).
  The list takes a save's scenario (its menu slot and picture) from the registry entry of `scenario` and `sandbox`, so
  ids need not follow the menu order; a save of a scenario the pack lacks stays listed without a picture.
  `mods` is optional (see "Mods" below). `converted_from` is `{"format": "beachlife-1.6", "file": "save3.dat"}` for a converted old save.
- **Exact numbers.** `f32` fields use the float rule of [principles.md](principles.md#conventions): the shortest
  decimal that round-trips to the same bits, parsed from the raw token with `std::from_chars` into `float` (nlohmann's
  SAX interface passes the token text), never through `double`. `-0.0` is written as `-0.0`. Values JSON cannot hold
  (NaN, infinities, and any float whose bit pattern matters, such as uninitialized history entries of old saves) are
  written as a string `"f32:7fc00000"`. Integers above 2^53 do not occur (`u32` at most).
- **Types come from the field table**, not from JSON: the native model's serializer declares each field's name and
  type (`bool`, `i32`, `u32`, `f32`, `string`, arrays, objects) and reads exactly that type; a wrong JSON type is a load
  error naming the field.
- **Bulk data as arrays.** Per-cell grid data is one array per field (16384 entries), not one object per cell, so a
  typical save stays a few MB and loads in well under a second. No compression.
- **Map cells.** The cell words are `map.cell_state`: one run-length list of `[count, value]` per named field, in cell
  order, each covering every cell (a load refuses another total). `src/formats/cell_state.cpp` holds the table of the 32
  bits; the game keeps the words in memory, and `SlotsToRecords`/`RecordsToSlots` change the form. `terrain` stays a
  number because its bits combine (1, 2 land kinds, 4 shallow, 8 deep), `neighbours` is a byte, `grass` and `surface` are
  numbers; `margin` (a footprint value) and `unnamed` never occur in the corpus's maps. A building's `placement` and
  `work` footprint layers use the same field names, one record per cell ([game-data.md](game-data.md)).
- **Same fields as the world snapshot.** The snapshot (world hashes) emits records of section, field, type and bytes. It is the
  documented projection of the state (exclusions as in [../../testing/world-hashes.md](../../testing/world-hashes.md)),
  so the hash does not depend on how a save is stored.
- The camera, open GUI windows and other non-simulation state are their own keys (`view`, `gui`), outside the snapshot.
- References to content use keys (`"type": "beachbar"`), never catalog positions or pointers; object ids stay the object
  manager's ids. `type` is the object's content key and `created_as` the key it is created by when that differs (a
  prop variant: `flower07` for `flower`). No spelling is saved: a load's object name is `type`, name compares fold case,
  and the world hash folds case and spaces.
- Unknown keys are skipped with a log line; missing fields take documented defaults. A field whose meaning changes gets
  a new name; `version` changes only when the document structure changes.
- Determinism: the RNG state becomes part of the save once the engine owns its RNG
  ([../../testing/determinism.md](../../testing/determinism.md)); until then a loaded save continues as the source does.

## Mods
`header.mods` lists the active mods ([../../modding/reference/mods.md](../../modding/reference/mods.md)) in load order: `id`, `mod_version` and
`hash` (`pack_path::ModContentHash`, the same hash the replay header uses). The key is left out when no mod is active, so a
save written without mods is byte for byte what it was before mods existed.
- A load compares the list with the active mods (`CheckOblSaveDocument`, `OblSaveChecks::modIssues`): a mod the save names that
  is not active, another build of one (different hash), an active mod the save was written without, or another order. Each
  difference is one message that names the mod. A save without `mods` counts as "written without mods".
- Mod differences are not refusals. `QueueOblSave` asks the player (`ConfirmNotice`: a message box on Windows, `confirm` in
  the browser) and loads only on a yes; a host without a dialog, a test script (`OBL_SCRIPT`) and the headless host answer no, and
  `QueueOblSave` fails with the message.
- The game never turns mods on to match a save. The list a loaded save came with is not kept: the next save records the mods that are
  active then.
- `header.mod_options` (optional, experimental) holds the [world options](../../modding/reference/world-options.md) of the world as
  `{"<mod id>": {"<option id>": <int>}}`, written only when an active world mod declares options; a load restores them for the world's scripts.
- Presentation mods (`"scope": "presentation"`) cannot change the simulation and are not in the list (`mod_pack::Recorded`); a
  save neither records nor asks for them.
- The presentation scripts' per-game store (`obl.game_store`) lives in optional top-level `game_store` as
  `{"<mod id>": {"<key>": <boolean|number|string>}}`, written only when a mod keeps a value. A save without it stays byte-for-byte
  as before, and a load without it starts empty. It is presentation data: the snapshot, replays and world hashes never read it.
- Mod world scripts ([world-scripts.md](../../modding/reference/world-scripts.md)) store their state in `world.mod_scripts`: one
  entry per script with `mod`, `script` (the file name), `state` (the state's name), `flags`, the 32 `variables` and optional
  `named_variables` (`ModVar.<name>` map, omitted when empty). Shared cross-mod variables (`ModVar.<modId>.<name>`) live in
  optional `world.mod_variables` (omitted when empty). Arrival steering overrides (`ArrivalWeight<TYPE>`, `ArrivalBonus`, `ArrivalGenderBias`;
  [ferry.md](../../specs/ferry.md)) live in optional `world.arrival_weights`, `world.arrival_bonus` and `world.arrival_gender_bias` (omitted when unset).
  Running [effects of mod scripts](../../modding/reference/disasters.md#effects-in-the-world) live in optional `world.effects`.
  Those keys are written only when used, so other saves stay as they were; older saves without them load cleanly. On load an entry is matched by mod
  and file name, and a script without an entry (or a state name it no longer has) starts in `STATE_WORLD_STARTUP`.
- A building's experimental instance overrides live in optional `building.upgrades` inside its `objects[]` entry, one
  `{"mod": "<mod id>", "value": <integer>}` per field: `capacity`, `queue`, `appeal`, `income`, `cost` and `breakdown`.
  The key is omitted on a building without an override, so unmodded saves stay byte-identical. A field whose mod is not an
  active world mod is dropped with one log warning naming the building, field and mod, and the block disappears when no
  field is left. The values apply only to that building ([world scripts](../../modding/reference/world-scripts.md#instance-stats)).
  A saved look uses `{"mod":"my_mod","variant":"blue"}` and a name uses `{"mod":"my_mod","text":"Blue Kiosk"}`.
  Cleared fields are omitted. The name is UTF-8 and the variant key resolves against the building catalog.
- Runtime show bookings use optional `world.runtime_show_bookings` entries with a positive id, building object id, show catalog key,
  day, start hour and started flag; `world.next_show_booking_id` preserves the next id. A due booking's armed slot lives in
  optional `building.events.runtime` with its cast and waiting guests. These keys are omitted until the experimental booking API
  is used, so older save documents and saves from worlds that do not use it keep their prior form; missing keys load as no bookings.
- World scripts extend the existing `world.available_buildings` list by catalog key. `DisableBuildTree` writes the optional
  `world.build_tree_disabled` flag when used.
- Optional `world.runtime_controls` stores disaster suppression and active or queued disasters, weather overrides,
  and paused or queued arrivals from [world scripts](../../modding/reference/world-scripts.md#runtime-disasters-weather-and-arrivals).
- Scenario-set variables (`SetVar.<name>`) live in optional `world.set_variables` (`{"<name>": <int>}`, omitted when empty),
  so saves of scenarios without set variables stay byte-for-byte identical.
- Staff work areas (experimental) store optional `world.staff_work_areas`, a list of `{staff, left, top, right, bottom}` in tiles (omitted when no cleaner or mechanic has one), so saves and world hashes of worlds without them stay byte-for-byte identical.
- Guest groups (experimental) store optional `world.next_group_id` (omitted when 1) and per-guest `group` (`id`, `leader`, `order`, `shared_room`, optional `room_released`; omitted for solo guests), so saves and world hashes of worlds without groups stay byte-for-byte identical.
- A guest of an `extend_script` type that a script created (`CreateObject`, experimental) stores `script_created: true`; the key is absent on every other guest.
- Guest script takeovers (experimental) store optional per-guest `script_takeover` (`kind`, `done_mask`, `pending_missed`, `return_state`, `time_remaining`, and optional `pending_arrival_vehicle` when an arrival takeover deferred `MT_LEAVE_VEHICLE`), omitted on guests without active or completed takeovers so saves and world hashes of worlds without takeovers stay byte-for-byte identical.

## Initial schema and implementation boundary
`data/schemas/save.schema.json` defines the envelope, pack identity, scalar world state, histories, grid arrays,
object identity/placement and camera. `tests/schema_samples/save.json` is entirely hand-made; it exercises signed
zero and bit strings without carrying any source content. `schema.save_rules` tests invalid types, ranges, keys
and float encodings as well as the converted-origin header.

Object subtype state and manager fields are named; no section accepts opaque binary state. The load defines the defaults
of missing optional section fields and checks array lengths against the map size, unique object ids, object references
and pack availability ([converter/save-load-bridge.md](converter/save-load-bridge.md), "Checks" and "Defaults"). Schema validation stays strict about unknown keys for writers; a future loader
may skip them as described above. Key order and exact float token parsing are writer/reader responsibilities.

## Converting old saves
The converter reads `save<N>.dat` files in two steps: the stream and body readers ([saves-old-reader.md](saves-old-reader.md)),
then `obl-convert save`, which writes a validated `obl.save` ([saves-old-conversion.md](saves-old-conversion.md)).
