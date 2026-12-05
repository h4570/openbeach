# Scenery reference

A scenery mod adds a record in `catalog/scenery/<key>.json`, registers `<key>` in `catalog/index.patch.json`, and ships its sprite
like the pack's own scenery. The record is validated against `data/schemas/scenery.schema.json` (`obl.scenery` v2). The
test mod `tests/mods/l0_scenery_icon` is a worked example.

## Icon fields

Scenery icon lists scroll when they have more rows than the panel can show.

| Field | Type | Meaning |
|---|---|---|
| `icon` | integer >= 0 | Frame index in the icon sheet (default `0`). |
| `icon_sprite` | key | **Stability:** `experimental` — own sprite (`kind: "ui"`) for the scenery panel icon and the large preview (`BUILD_SCENERY_PREVIEW`), drawn at frame `icon`. Omitted: the shared thumbnail sheet of the category (`UI3_sc_thumb_*`) at frame `icon`, and the shared preview sheet (`UI3_bp_preview`) for the large preview. |

> **Stability:** `experimental` — `icon_sprite` on scenery records may change before stabilizing.

- A path or grass record (category `paths`) with `icon_sprite` shows that sprite in the surface list instead of the path or grass
  thumbnail, at frame `icon`.
- Create a 48x48 icon with `tools/make_sprite.py --kind ui`, as for building icons ([buildings.md](buildings.md#sprites-and-icons)).
- The icon changes only the panel and the preview. The placed object, its sprite, cost and behavior stay the same.
- Saves and replays refer to a scenery record by its key and do not store the icon, so a mod's icon never changes them.
  Without `icon_sprite` the panel draws exactly as before.

The mod that uses the field must be active to load the record, as for any catalog record; a save that needs it is refused
without the mod and names it.
