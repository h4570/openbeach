# Event records

An event record at `catalog/events/<key>.json` defines a show. Add its key to `catalog/index.patch.json`; the record follows
[`obl.event` v2](../../../data/schemas/event.schema.json).

The required fields are `format`, `version`, `key`, `cost`, `price`, and `intensity` (`[men, women]`). The optional `cast` object is
**Stability:** `experimental`

| Field | Type | Meaning |
|---|---|---|
| `kind` | `weightlifter`, `singer`, `aerobic`, `cabaret`, `catwalk`, or `wet_tshirt` | Performer category. |
| `count` | integer from 1 to 16 | Performers created at show start. |
| `random_variant` | boolean | Pick a random variant for each performer. When false, variants follow their order in the cast. |
| `sprite` | key, optional | Sprite key for the mod's performer art. The sprite must provide the animations expected by `kind`. |

When `cast` is omitted, the game selects built-in performers by event key as before.
