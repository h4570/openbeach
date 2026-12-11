# First island

This guide walks from nothing to a playable custom island in a mod: painting a 128 x 128 terrain grid and optional heightmap, supplying terrain tiles (either your own PNGs or [asset recipes](../reference/recipes.md) against `base`), rendering `color.png`, `depth.png`, `radar.png`, and `map.json` with `tools/make_map.py`, and wiring up a playable scenario.

A working L0 example lives in `tests/mods/l0_island/` (built from `tests/mods/l0_island/island_src/map_spec.json`).

## 1. Create the mod folder and manifest

Create `mods/coral_atoll/mod.json`:

```json
{
  "format": "obl.mod",
  "version": 1,
  "id": "coral_atoll",
  "title": "Coral Atoll",
  "author": "Your Name",
  "mod_version": "1.0.0",
  "scope": "world",
  "api": 1,
  "packs": ["base"]
}
```

Choose a map ID made of lowercase ASCII letters, digits, and underscores only (for example `coral_atoll_map`). Every scenario ID and set ID in the mod must start with the mod ID (`coral_atoll`).

## 2. Paint the terrain and height maps

Create a 128 x 128 PNG at `art/terrain.png`. You can paint it either as an 8-bit indexed (`P`) / grayscale (`L`) image using indices `0..6`, or as an RGB image using the canonical terrain legend:

| Index | Terrain type | Canonical RGB |
|---|---|---|
| `0` | `grass` | `(65, 130, 55)` |
| `1` | `sand` | `(235, 210, 140)` |
| `2` | `shallow_water` | `(65, 175, 205)` |
| `3` | `deep_sea` | `(20, 60, 145)` |
| `4` | `shoreline` | `(210, 190, 130)` |
| `5` | `rock` | `(90, 90, 90)` |
| `6` | `path` | `(200, 40, 200)` |

Leave at least a 2-cell border of sea or rock around the outer edge (the engine marks border cells as rock).

Optionally, create an 8-bit grayscale `art/height.png` (for example 128 x 128) where `0` is sea level and brighter values raise the terrain. Omit `--height` for a flat island (`height_scale: 0.0`).

## 3. Provide terrain tiles

`tools/make_map.py` fills each terrain type from a seamless tile texture and falls back to the canonical legend color for any terrain type without a tile. You have two options:

### Option A: ship your own tile PNGs

Place tile PNGs (any positive size, such as 32 x 32 or 64 x 64) in `art/tiles/` named after the terrain types: `grass.png`, `sand.png`, `shallow_water.png`, `deep_sea.png`, `shoreline.png`, `rock.png`, `path.png`.

### Option B: derive tiles from `base` with asset recipes

Mods targeting `base` must not redistribute art from the player's copy. Instead, write [`obl.asset_recipe`](../reference/recipes.md) files under `mods/coral_atoll/recipes/` that crop or scale patches from the player's converted pack, for example `mods/coral_atoll/recipes/tile_grass.json`:

```json
{
  "format": "obl.asset_recipe",
  "version": 1,
  "source": "maps/scenario1/color.png",
  "output": "tiles/grass.png",
  "operations": [
    { "op": "crop", "x": 1920, "y": 1920, "width": 64, "height": 64 },
    { "op": "scale", "width": 32, "height": 32, "filter": "bilinear" }
  ]
}
```

Pass `--pack packs/base --recipes mods/coral_atoll/recipes` to `tools/make_map.py`; any recipe whose output stem matches `<terrain_type>` (or `tile_<terrain_type>`) is evaluated with deterministic integer math and used for that terrain type.

## 4. Render the map and radar

Run `tools/make_map.py` to generate `maps/coral_atoll_map/` (`map.json`, `terrain.png`, `height.png`, `color.png`, `depth.png`, `radar.png`), validate `map.json` against `data/schemas/map.schema.json`, and build the UI radar sprite via `tools/make_sprite.py`:

```powershell
python tools/make_map.py `
  --name coral_atoll_map `
  --terrain art/terrain.png `
  --height art/height.png --height-scale 0.25 `
  --tileset art/tiles `
  --out mods/coral_atoll/maps `
  --radar-sprite coral_atoll_radar `
  --sprites-out mods/coral_atoll/sprites
```

You can also store these options in a JSON spec file and run `python tools/make_map.py --spec art/map_spec.json --out mods/coral_atoll/maps`. Pass `--radar-size W H` so the radar fits inside the target pack's scanner panel (for example `128 128` on `base`, or `32 32` on `l0`). Output bytes are identical on Windows and Linux.

## 5. Add a scenario on the island

Create the scenario set `mods/coral_atoll/scenarios/sets/coral_atoll.json`, the scenario `mods/coral_atoll/scenarios/coral_atoll_cove/scenario.json`, `world.wsc`, and `text/en.patch.json` just as in [First scenario](first-scenario.md), pointing `"map"` at your map ID and `"radar"` at the generated sprite:

```json
{
  "format": "obl.scenario",
  "version": 1,
  "id": "coral_atoll_cove",
  "kind": "campaign",
  "title": "CORAL_ATOLL_COVE_TITLE",
  "description": "CORAL_ATOLL_COVE_DESC",
  "map": "coral_atoll_map",
  "start_view": [2048, 2048],
  "catalog": "catalog/index.json",
  "guests": "s1",
  "available_buildings": ["loo", "kiosk", "hut"],
  "tilesets": { "pavement": "pathtile_01" },
  "radar": { "image": "coral_atoll_radar", "pos": [9, 0] },
  "progress_dialog": "ScenarioProgress",
  "script": "world.wsc"
}
```

In `world.wsc`, place starting buildings and the `Beach` area on grass/sand cells of your 128 x 128 terrain grid (see [scenarios.md](../reference/scenarios.md) and [world-scripts.md](../reference/world-scripts.md)).

## 6. Check and play

Validate the mod before launching:

```powershell
OpenBeach.exe --check-mods mods/coral_atoll
```

Enable `coral_atoll` in the **Mods** screen, open **Play**, click **More scenarios**, select your scenario, and click **Play**.
