# Vehicle records

A vehicle record at `catalog/vehicles/<key>.json` defines a vehicle operated by a building. Add its key to `catalog/index.patch.json`;
the record follows [`obl.vehicle` v2](../../../data/schemas/vehicle.schema.json).

The schema requires `format`, `version`, `key`, `name`, `sprite`, `size`, `capacity`, and `move_type`. Records also declare `max_speed`,
`force`, `mass`, `towed`, and `creation_point`; `anim_set` and `staff` are optional.

The optional `behavior` field is experimental. It selects the handling type independently of the catalog key:
`jetski`, `speedboat`, `ferry`, `banana`, `pedaloe`, `coach`, or `fishboat`. Omit it to keep key-based selection.

`banana` has no boarding or ride animation; guests still board and ride it, and the game skips those animations. The `ferry`
and `coach` keep their own boarding and unboarding handling.
