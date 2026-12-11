# Your first guest mod

This walkthrough adds a new guest type — a busker — with its own object script, following the worked example in `tests/mods/l0_busker/`. The guest arrives on L0, walks to a spot on the beach, plays an animation while waiting on a custom mod message, and then leaves.

## Folder layout

Place the mod in `<game dir>/mods/l0_busker/`:

```text
l0_busker/
├── mod.json
├── guests/
│   └── l0.patch.json
├── scripts/
│   ├── object_vocabulary.patch.json
│   └── object/
│       └── busker.obs
└── text/
    └── en.patch.json
```

## 1. Manifest (`mod.json`)

Object scripts run inside the simulation tick, so `scope` is `"world"`:

```json
{
  "format": "obl.mod",
  "version": 1,
  "id": "l0_busker",
  "title": "L0 Busker",
  "author": "Your Name",
  "mod_version": "1.0.0",
  "pack": "l0",
  "scope": "world"
}
```

## 2. Declare states and messages (`scripts/object_vocabulary.patch.json`)

List the new state (`STATE_*`) and message (`MT_*`) names your script uses. The engine assigns their numeric ids after the pack's in mod load order and refuses collisions with the pack or earlier mods:

```json
{
  "format": "obl.object_script_vocabulary_patch",
  "version": 1,
  "states": [
    "STATE_BUSKER_WALK",
    "STATE_BUSKER_PERFORM"
  ],
  "messages": [
    "MT_BUSKER_DONE"
  ]
}
```

## 3. Write the object script (`scripts/object/busker.obs`)

Start with `#obl-script 1 object`. `STATE_NULL`, `STATE_STARTUP`, and `STATE_GUEST_LEAVING_WORLD` come from the pack's vocabulary (leaving in `STATE_GUEST_LEAVING_WORLD` counts the departure in the resort totals); the two busker states and `MT_BUSKER_DONE` come from the patch above:

```text
#obl-script 1 object
State STATE_NULL
	OnUpdate
	End
	OnEntry
		Set WalkAnimation "D_WALK_NORMAL";
		Set StandAnimation "D_STAND_NORMAL";
		Set WalkSpeed 60;
		ChangeState STATE_STARTUP;
	End
End

State STATE_STARTUP
	OnUpdate
	End
	OnEntry
		ChangeState STATE_BUSKER_WALK;
	End
	OnExit
		PlayAnimation WalkAnimation;
	End
End

State STATE_BUSKER_WALK
	OnEntry
		PlayAnimation WalkAnimation;
		Message MT_MOVE2POINT Me 62 62;
	End
	Message MT_MOVEIMHERE
		OnReceipt
			ChangeState STATE_BUSKER_PERFORM;
		End
	End
	Message MT_PATHBLOCKED
		OnReceipt
			Message MT_MOVE2POINT Me 62 62;
		End
	End
End

State STATE_BUSKER_PERFORM
	OnEntry
		PlayAnimation StandAnimation;
		Message MT_BUSKER_DONE Me 0 0 Time 4;
	End
	Message MT_BUSKER_DONE
		OnReceipt
			ChangeState STATE_GUEST_LEAVING_WORLD;
		End
	End
End

State STATE_GUEST_LEAVING_WORLD
	OnEntry
		Function ClearMyDelayedMsgs;
		Message MT_KILLOBJECT -2 Me 0;
	End
End
```

See [object-scripts.md](../reference/object-scripts.md) for the full list of commands, functions, and values.

## 4. Add the guest type (`guests/l0.patch.json`) and text (`text/en.patch.json`)

Append the new guest type to the scenario's guest set using a JSON patch ([data-patches.md](../reference/data-patches.md)), naming the script stem in `"script"`:

```json
{
  "format": "obl.json_patch",
  "version": 1,
  "ops": [
    {
      "op": "append",
      "path": "/types",
      "items": [
        {
          "key": "busker",
          "name": "BUSKER",
          "gender": "m",
          "sprite": "dummy",
          "script": "busker",
          "money": 0,
          "nights": [1, 1],
          "sleep_time": [22, 24],
          "wake_time": [7, 9]
        }
      ]
    }
  ]
}
```

Add the display name in `text/en.patch.json`:

```json
{
  "format": "obl.text_patch",
  "version": 1,
  "entries": {
    "BUSKER": "Busker"
  }
}
```

## 5. Run and test on L0

Activate the mod with `OBL_PACK=l0` and `OBL_MODS=l0_busker` (or `[Mods] Active = l0_busker` in `openbeach.ini`). Any syntax error, unknown state/message, or name collision stops start-up naming the mod, file, and line.

The worked game tests `tests/l0_mod_object_script.txt` and `tests/l0_mod_object_script_replay.txt` verify determinism across runs, mid-script save/reload in `STATE_BUSKER_PERFORM`, and replay playback with `l0_busker`.

To add custom behaviors to a guest type **without** replacing the scenario's default `GuestLogic`, use `"extend_script"` and `"script_takeovers"` instead of `"script"` (experimental; see [Extending a guest type](../reference/object-scripts.md#extending-a-guest-type-extend_script-and-script_takeovers)).

## Guest groups (experimental)

> **Experimental:** `groups` in `obl.guest_set` and the group object script functions (`FollowObject`, `GroupLeader`, `GroupSize`, `GroupMember`, `SendToGroup`) may change before stabilizing.

To have guests arrive as families, couples, or tour groups on one boat or bus, add a `"groups"` array to `guests/<set>.json` (or via a `guests/<set>.patch.json` mod patch):

```json
{
  "groups": [
    {
      "key": "family",
      "members": [
        { "type": "parent", "count": [1, 2] },
        { "type": "kid", "count": [1, 3] }
      ],
      "weight": 1
    }
  ]
}
```

- Each group arrives together on one vehicle. The first member is the initial leader; followers sync their nights, bed/wake times, and departure time to the leader.
- When the group claims lodging (`FindSomeWhereToStay`), all members share one room slot in the leader's hotel or accommodation block.
- When the leader enters `STATE_GUEST_LEAVING_WORLD`, all other members transition to leave with them. If the leader is removed or dies early, the next surviving member in join order becomes the leader, takes over the shared room slot, and any followers of the old leader redirect to the new leader (or behave alone if they became the leader).
- Object scripts can query and coordinate groups with `GroupLeader`, `GroupSize`, `GroupMember`, `SendToGroup`, and `FollowObject` ([object-scripts.md](../reference/object-scripts.md)).
- Saves and world hashes record group membership (`world.next_group_id` and `guest.group`) only when groups exist, so worlds without group definitions stay byte-identical.

## Guest sprite animations

When shipping a custom guest sprite (`sprites/<key>.json`, `obl.sprite` v1), provide the animation names expected by the guest's script and by engine functions:

### Required for default `GuestLogic` and L0

| Animation name | Used for |
|---|---|
| `D_WALK_NORMAL` | Default `WalkAnimation` (walking along paths, heading to buildings, entering/exiting) |
| `D_STAND_NORMAL` | Default `StandAnimation` (queuing, idling, standing at serve points; fidget variants hang on the `D_STAND` prefix) |

### Additional animations referenced by engine functions

If the guest uses the full default guest logic (not a minimal custom script), the engine's built-in guest functions also reference these animation names when the corresponding activity occurs:

| Animation name | Trigger |
|---|---|
| `D_WALK_DESPERATE` | Walking when bladder/toilet urgency is high |
| `D_STAND_DESPERATE1`, `D_STAND_DESPERATE2` | Standing while urgent (alternated by parity) |
| `D_WALK_HOLDHAND_LEFT`, `D_WALK_HOLDHAND_RIGHT` | Walking hand-in-hand with a flirt partner |
| `D_WALK_DRINK`, `D_STAND_DROPDRINK` | Carrying or dropping a drink (litter spawn) |
| `D_STAND_DROPICE` | Dropping an ice cream (litter spawn) |
| `D_WALK_BURGER`, `D_STAND_DROPBURGER` | Carrying or dropping a burger (litter spawn) |
| `D_STAND_VOMIT` | Sickness / vomiting (litter spawn) |
| `D_WINDSURF_TURNL` | Turning on a windsurf board |

### Playing custom animations on any guest (attached sprites)

A building's `guest_use_script` or a guest's `extend_script` can play animations from a mod's own sprite even on pack guests whose sprite does not contain those animation names by attaching a sprite:

```text
Set AttachedSprite "my_attraction_fx";
Set AttachedAnimation "ride_spin";
Set AttachedDirection "MyDir";
```

Prefixing `AttachedAnimation` with `Reverse_` plays the animation backwards; `Clamp_` stops on the last frame. Set `AttachedSprite` to `"NONE"` to detach it. On L0, the placeholder `dummy` sprite has a single `dummy` animation and falls back cleanly when a requested animation name is absent.
