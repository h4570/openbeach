# Format schemas

These are the JSON schemas shipped with OpenBeach. The schemas describe pack data a mod can supply or patch, alongside
the schemas for recipes and object vocabulary patches.

- [asset recipe](../../../data/schemas/asset_recipe.schema.json)
- [beer](../../../data/schemas/beer.schema.json)
- [building](../../../data/schemas/building.schema.json)
- [campaign](../../../data/schemas/campaign.schema.json)
- [catalog index](../../../data/schemas/catalog_index.schema.json)
- [catalog index patch](../../../data/schemas/catalog_index_patch.schema.json)
- [commodity family](../../../data/schemas/commodity_family.schema.json)
- [commodity](../../../data/schemas/commodity.schema.json)
- [common](../../../data/schemas/common.schema.json)
- [credits](../../../data/schemas/credits.schema.json)
- [desire slot](../../../data/schemas/desire_slot.schema.json)
- [desire](../../../data/schemas/desire.schema.json)
- [disaster](../../../data/schemas/disaster.schema.json)
- [event](../../../data/schemas/event.schema.json)
- [feedback vocabulary](../../../data/schemas/feedback_vocabulary.schema.json)
- [fine](../../../data/schemas/fine.schema.json)
- [font](../../../data/schemas/font.schema.json)
- [game parameters](../../../data/schemas/game_parameters.schema.json)
- [guest need](../../../data/schemas/guest_need.schema.json)
- [guest set](../../../data/schemas/guest_set.schema.json)
- [gui layout patch](../../../data/schemas/gui_patch.schema.json)
- [gui layouts](../../../data/schemas/gui_layouts.schema.json)
- [image](../../../data/schemas/image.schema.json)
- [JSON data patch](../../../data/schemas/json_patch.schema.json)
- [map props](../../../data/schemas/map_props.schema.json)
- [map](../../../data/schemas/map.schema.json)
- [mod catalog](../../../data/schemas/mod_catalog.schema.json)
- [mod manifest](../../../data/schemas/mod.schema.json)
- [object browser](../../../data/schemas/object_browser.schema.json)
- [object script vocabulary patch](../../../data/schemas/object_script_vocabulary_patch.schema.json)
- [object script vocabulary](../../../data/schemas/object_script_vocabulary.schema.json)
- [opening hours](../../../data/schemas/opening_hours.schema.json)
- [pack](../../../data/schemas/pack.schema.json)
- [palette modifiers](../../../data/schemas/palette_modifiers.schema.json)
- [save](../../../data/schemas/save.schema.json)
- [scenario set](../../../data/schemas/scenario_set.schema.json)
- [scenario](../../../data/schemas/scenario.schema.json)
- [scenery](../../../data/schemas/scenery.schema.json)
- [screen backdrop](../../../data/schemas/screen_backdrop.schema.json)
- [sound script](../../../data/schemas/sound_script.schema.json)
- [sprite](../../../data/schemas/sprite.schema.json)
- [staff](../../../data/schemas/staff.schema.json)
- [table](../../../data/schemas/table.schema.json)
- [text](../../../data/schemas/text.schema.json)
- [text patch](../../../data/schemas/text_patch.schema.json)
- [vehicle](../../../data/schemas/vehicle.schema.json)
- [water anim](../../../data/schemas/water_anim.schema.json)
- [weather parameters](../../../data/schemas/weather_parameters.schema.json)
- [world script vocabulary](../../../data/schemas/world_script_vocabulary.schema.json)

These formats are checked by their dedicated readers. Their references describe the required fields and validation rules.

- [Mod manifest, text patches and catalog index patches](mods.md)
- [JSON data patches](data-patches.md)
- [GUI layout patches](gui-patches.md)
- [Mod catalogs](../catalogs.md)
- [Object scripts](object-scripts.md) and [world scripts](world-scripts.md)

## Format versions

| File or document | Current marker |
|---|---|
| [Mod manifest](mods.md#modjson) | `obl.mod` version 1 |
| [Text and catalog index patches](mods.md#text-patches) | `obl.text_patch` and `obl.catalog_index_patch` version 1 |
| [JSON data patches](data-patches.md) | `obl.json_patch` version 1 |
| [GUI layout patches](gui-patches.md) | `obl.gui_patch` version 1 |
| [Mod catalogs](../catalogs.md) | `obl.mod_catalog` version 1 |
| Pack records and other JSON formats | The `version` declared in each schema above, where present |

See [Mod API and format versions](api-versions.md) for when to change a marker and how to retire an older version.
