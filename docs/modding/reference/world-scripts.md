# World scripts

A world mod (`"scope": "world"`, the default) may ship world scripts as `scripts/world/*.wsc`. They use the DSL of a scenario's
own `scenarios/<id>/world.wsc`, start with `#obl-script 1 world`, and run in every scenario of the pack beside the scenario's
script. A rule that should hold everywhere (an easier economy, a bonus each day, a storm each week) is one mod script instead of
a patched copy of every scenario. A presentation mod may not ship `scripts/world/` (the start-up check refuses it, see
[mods.md](mods.md#start-up-check)). Guide: [world-rule.md](../guides/world-rule.md).

See [Mod API and format versions](api-versions.md) for the world script header and the compatibility policy.

## Load order and execution
- The scripts load from the active world mods in load order (`[Mods] Active` / `OBL_MODS`); within one mod, in ASCII order of
  the file names.
- On a new game the scenario's script starts first, then each mod script enters its own `STATE_WORLD_STARTUP` and runs its
  `OnEntry`.
- On every tick the scenario's `OnUpdate` list runs first, then each mod script's, in load order.
- World messages (`Message MT_x ... OnReceipt`) reach the scenario's handlers first, then each mod script's.
- Each mod script has its own state table (at most 10 states, like a scenario), its own `Flag0`..`Flag31`, its own
  `Var0`..`Var31` and its own named variables (`ModVar.<name>`). Shared variables (`ModVar.<modId>.<name>`) are readable and
  writable by any mod script in load order. `ChangeState`, `Flag<n>`, `Var<n>` and `ModVar.<name>` in a mod script never touch
  the scenario's script or another mod's.
- On a save load every script's `STATE_WORLD_STARTUP` `OnEntry` runs again with `ChangeState` silenced (as for the scenario's
  script); then the save restores each mod script's state, flags, variables and named variables, the shared mod variables, and
  the world values the save holds.

## Structure
```text
#obl-script 1 world
State STATE_WORLD_STARTUP
    OnEntry
        ChangeState STATE_PAYING;
    End
    OnUpdate
    End
    OnExit
    End
End

State STATE_PAYING
    OnEntry
    End
    OnUpdate
    End
    OnEvent DayStarted
        Add PlayerCash 1000;
    End
    OnExit
    End
End
```
A state may hold `OnEntry`, `OnExit`, `OnUpdate`, `Message <MT_NAME> OnReceipt ... End` and `OnEvent <Event> [Filter] ... End`
blocks. Every mod script needs `STATE_WORLD_STARTUP`.

## World events
> **Stability:** `experimental` — The `OnEvent` blocks, their event list and the event argument values are experimental and may change before stabilizing, until a real mod (official or ported) uses them.

An `OnEvent <Event> [Filter] ... End` block runs when the event happens while the script is in that state. Events reach the mod
scripts in load order at a fixed point of the tick, so they are as deterministic as the rest of the simulation. Scenario scripts
do not get them.

An optional `<Filter>` token on the same line (for example `OnEvent BuildingFinished KIOSK`) runs the block only when `EventKey`
matches the filter (ignoring ASCII case). A state may hold several `OnEvent` blocks for the same event (with different filters or
none); every matching block runs in script order.

Inside an `OnEvent` block, read-only values carry the event's arguments (outside `OnEvent`, `EventKey` is `""`,
`EventObjectId` is `-1`, `EventValue` is `0` and `EventLeaveReason` is `""`):
- `EventKey`: primary key or kind (building key, guest type, weather kind, disaster kind, show key, beer key, `"BUS"`/`"FERRY"`).
  Compare it with `If ( EventKey == "KIOSK" )`.
- `EventObjectId`: the relevant object's id, or `-1` when there is no single object.
- `EventValue`: event-specific integer (see the table).
- `EventObjectId2`: the second object's id, or `-1` when absent.
- `EventDetailKey`: an additional catalog key, or `""` when absent. In `Purchase`, this is the commodity key.
- `EventLeaveReason`: the reason a guest is leaving during `GuestLeft`; it is empty for other events. The values are `"holiday_over"`,
  `"unhappy"`, `"no_bed"`, `"safety"` and `"other"`. `EventValue` remains `1` for a guest marked as leaving early and `0` otherwise.
  The reason comes from existing departure flags and recent thoughts; the engine stores no additional state for it.
- `EventText`: the text of a `ModAction` sent with `text` (experimental), or `""` when absent.

`EventObjectId2` and `EventDetailKey` default to `-1` and `""` for earlier events and outside an event handler.

| Event | When | `EventKey` | `EventObjectId` | `EventValue` |
|---|---|---|---|---|
| `DayStarted` | The clock passes midnight, on the tick that sends the new day to buildings, staff and guests. | `""` | `-1` | `GameDay` |
| `HourStarted` | The integer game hour changes (`MT_NEW_HOUR`). | `""` | `-1` | Current hour (`0`..`23`) |
| `NightStarted` | The clock crosses 19:00. | `""` | `-1` | `GameDay` |
| `DayLightStarted` | The clock crosses 7:00. | `""` | `-1` | `GameDay` |
| `BuildingFinished` | The builders leave a finished construction site. | Building key | Building id | `0` |
| `BuildingBroken` | A building breaks down (wear, lightning or scripted break). | Building key | Building id | `0` |
| `BuildingRepaired` | A mechanic finishes repairing a worn or broken building. | Building key | Building id | `1` if broken, `0` otherwise |
| `BuildingDemolished` | The builders finish demolishing a building. | Building key | Building id | `0` |
| `Vandalism` | A scenery object is vandalised. | Scenery key | Scenery id | `0` |
| `GuestArrived` | Each guest getting off a bus or ferry, after `GuestCount` grew. | Guest type key | Guest id | `0` |
| `GuestLeft` | A departing guest leaves the world. Read its final happiness, opinions and parameters using its id during this event. | Guest type key | Guest id | `1` if leaving early, `0` otherwise |
| `GuestDrowned` | A guest drowns. | Guest type key | Guest id | `0` |
| `GuestEaten` | A guest is eaten by a shark. | Guest type key | Guest id | `0` |
| `WeatherChanged` | The weather update switches to another kind. | Weather kind (`heat_wave`, `normal`, `overcast`, `light_rain`, `heavy_rain`, `thunderstorm`) | `-1` | Weather index |
| `DisasterStarted` | A scheduled or scripted disaster starts. | Disaster kind (`sharks`, `water_contamination`, `beer_shortage`, `lightning`, `strike`, or a [mod kind](disasters.md)'s key) | `-1` | Disaster index |
| `DisasterFinished` | An active disaster finishes. | Disaster kind | `-1` | Disaster index |
| `StaffHired` | A staff member is hired at a home building. | Building key | Building id | `0` |
| `StaffFired` | A staff member is dismissed from a home building. | Building key | Staff id | `0` |
| `FerryArrived` | A ferry finishes unloading guests. | `"FERRY"` | Vehicle id | Arrived guest count |
| `BusArrived` | A bus finishes unloading guests. | `"BUS"` | Vehicle id | Arrived guest count |
| `ShowStarted` | A scheduled stage show starts. | Show key | Building id | Show id |
| `BeerChanged` | A building's beer type changes after start-up. | Beer key | Building id | Beer id |
| `ModAction` | The player's `mod-action` command for this mod executes ([below](#player-actions-mod-action)). Only the owning mod's scripts hear it. | Action id | `-1` | The value sent |
| `VehicleLoading` | A due ferry or bus is about to load its guests (before guest count and types are chosen), so a script can adjust `ArrivalWeight<TYPE>`, `ArrivalBonus` or `ArrivalGenderBias` for that vehicle. | `"FERRY"` or `"BUS"` | `-1` | Base guest count (`0` for keyword boats) |
| `CoupleFormed` | A guest positions its accepted partner for their kiss. | First guest's type key | First guest id | `0` |
| `FightStarted` | An attacker engages another guest and the defender enters the fighting state. | Defender's type key | Defender id | `0` |
| `FightEnded` | The defender exits that fighting state, including when removed. | Defender's type key | Defender id | `0` |
| `Purchase` | A building books and processes a guest sale. | Building key | Buyer id | Booked price in cents, rounded to the nearest cent |

For `CoupleFormed`, `EventObjectId2` is the partner. For both fight events it is the attacker. For `Purchase` it is the seller.
`StaffHired` names the home building because the new member's object id exists only after the spawn message runs; `StaffFired`
names the member, which is already present. `Purchase` keeps cents in `EventValue` because an event value is an integer and a
price can have cents; divide by 100 to show the whole units the other money calls take.
The header filter always matches `EventKey`. For `WeatherChanged`, `DisasterStarted` and `DisasterFinished`, `EventKey` uses the canonical `snake_case` names (`heat_wave`, `normal`, `overcast`, `light_rain`, `heavy_rain`, `thunderstorm`; `sharks`, `water_contamination`, `beer_shortage`, `lightning`, `strike`), and `OnEvent` filters also accept the pre-1.18 PascalCase names (`HeatWave`, `LightRain`, `HeavyRain`, `WaterContamination`, `BeerShortage`) as aliases. A fight already tracked for `FightEnded` keeps its participants across a save and reload.

Delivery is synchronous in simulation order, with mods and handlers visited in their usual order. There is no separate per-tick
purchase limit. A cached subscription bit skips purchase dispatch when no script declares it. When a script declares it, the engine checks active
states and filters before building the payload.

## Player actions (`mod-action`)
> **Stability:** `experimental` — `world_actions`, the `mod-action` command, `OnEvent ModAction` and the `ModWorld:` button action may change before stabilizing, until a real mod (official or ported) uses them.

A world script cannot see the player's mouse, so a decision of the player ("take a loan", "start a party tonight", "pick a branch")
reaches it as a command. The mod declares its actions in `mod.json`, each with an integer range:
```json
{ "world_actions": [ { "id": "loan", "min": 1, "max": 3 } ] }
```
The command `mod-action mod=<mod id> action=<id> value=<n>` ([commands.md](../../architecture/commands.md#command-set-format-version-1))
runs the `OnEvent ModAction <id>` blocks of that mod's scripts, on the tick the command executes, with `EventKey` the action id
and `EventValue` the value (`EventObjectId` is `-1`). The header filter is the action id, so a script writes one block per action:
```text
OnEvent ModAction loan
    Set Var0 EventValue;
    Multiply Var0 1000;
    Add PlayerCash Var0;
End
```
The executor refuses the command, like any other, when the mod is not an active world mod, does not declare the action, the
value lies outside `min`..`max`, or the mod has no world script. It is recorded in replays with the tick it executed, so a replay
replays the choice, and a replay that holds it is refused without the mod (the `mods` line). Nothing is sent to other mods.

The command may carry an optional `object=<building id>`; the executor refuses an id that is not a live building and sets
`EventObjectId` to it. Test scripts and Lua send the field; the `ModWorld:` button form has no selected-building suffix yet.

Three sources submit it:
- **A GUI patch button**, without Lua: a `Button` whose left or right action is `ModWorld:<mod id>.<action>=<value>`
  ([gui-patches.md](gui-patches.md#mod-button-actions-and-runtime-control)). A patch that names an inactive mod is refused at load.
- **Presentation scripts**: `obl.command("mod-action", { mod = "my_mod", action = "loan", value = 2 })` ([scripting.md](scripting.md#commands)).
- **Test scripts and bots**: `command mod-action mod=my_mod action=loan value=2`.

### Asking the player
A world script opens a dialog that the mod's own GUI patch added (`add_dialog`) with `ShowMenu <Dialog>;`, so a decision with
several answers is a dialog whose buttons each carry a `ModWorld:` action:
```text
OnEvent ModAction ask
    ShowMenu LoanDialog;
End
```
```json
{ "op": "add_dialog", "dialog": "DialogItem LoanDialog(210, 120, 590, 380, l0_play_panel, 0, 1) { Button(12, 35, 112, 59, l0_play_button, L0_PLAY_BUILDLIST, ModWorld:my_mod.loan=2, None, L0_PLAY_BUILDLIST) id=loan2_btn }" }
```
A button of the HUD (an `add_control` on `MainItem`) with `ModWorld:my_mod.ask=0` opens it. The dialog is presentation: the choice
enters the simulation only when a button submits `mod-action`. The L0 test mod `tests/mods/l0_loan` does exactly this.

## Effects on the resort
> **Stability:** `experimental` — The effect functions below, the registers `Arg1`..`Arg4` and `Result`, the guest selection and the labelled money lines may change before stabilizing, until a real mod (official or ported) uses them.

A mod world script (never the scenario's own script: the start-up check refuses them there) can change the whole resort with generic
functions, in the way the [object functions](object-scripts.md#generic-functions-for-mod-characters) change what is around a character.
A function reads its arguments from the registers `Arg1`, `Arg2`, `Arg3` and `Arg4` and leaves its answer in `Result`:
```text
OnEvent DayStarted
    Set Arg1 "visitor";
    Function SelectGuests;
    Set Arg1 0.1;
    Function ChangeSelectedGuestsHappiness;
    Set ModVar.cheered Result;
End
```
- The registers and the guest selection belong to one run of a script (a tick's `OnUpdate`, one event, one message). Each run starts with
  them empty, so nothing is saved and a reload goes on the same. An event a function raises (`BuildingBroken`) runs the handlers with registers of
  their own and leaves the caller's alone.
- A text argument is a quoted string. A tile is two numbers (column, row). An optional argument that is not written is `0` (and `Set ArgN 0;`
  clears a register back to omitted for later calls in the same run).
- Negative numbers cannot be written in a script: a change of -0.2 is `Set Arg1 0; Minus Arg1 0.2;`.
- The simulation effects draw only on the simulation's random numbers, so replays stay exact. `RandomInt` draws only when the function is called,
  once for a valid call and not at all for an invalid count. Functions do nothing while a save loads (the start-up state runs again then), so an
  effect never happens twice. `PlayMusic` is presentation-only and does not change simulation state.
- A wrong argument or a call over a limit stops the game with a message that names the mod, the script, the line and the function.

World functions whose object-script names would collide have distinct names: `BookIncome`/`BookCost` (the object functions
`PayMoney`/`ChargeMoney` have no label), `CreateGuest` (an object's `CreateObject` places at an object) and `PlayEffectAt` (an
object's `PlayEffect` plays on the caller). The `...SelectedGuests...` names work on the selection, not on a radius like the object
functions of the same base name.

| Function | Arguments | Answer in Result | What it does |
|---|---|---|---|
| `SelectGuests` | Arg1: guest type key (text, optional) | none | The guests the next effect functions of this run change: every guest, or the ones of that type. |
| `SelectGuestsAround` | Arg1: tile column, Arg2: tile row, Arg3: radius in tiles, Arg4: guest type key (optional) | none | The same for the guests whose tile lies within the radius of that tile. |
| `ChangeSelectedGuestsHappiness` | Arg1: change from -1 to 1 | guests changed | Adds the change to the happiness of the selected guests, kept between 0 and 1. Without a selection: every guest. |
| `ChangeSelectedGuestsDesire` | Arg1: desire or need key (text), Arg2: change | guests changed | The same for one desire (such as "SNACKS") or a mod [guest need](guest-needs.md) (only guests whose type names the need). |
| `ChangeSelectedGuestsOpinion` | Arg1: opinion key, Arg2: delta (-1..1) | guests affected | **Stability:** `experimental` — adds the delta to the named [opinion](object-scripts.md#generic-functions-for-mod-characters) of the selected guests, clamped to 0..1. |
| `MakeGuestsIll` | none | guests newly ill | **Stability:** `experimental` — gives the selected guests who are not ill yet the normal stomach illness. |
| `CureSelectedGuests` | Arg1: target count (1 to 16) | guests treated | **Stability:** `experimental` — clears food illness for up to this many selected guests, in ascending object id order. |
| `SoberSelectedGuests` | Arg1: target count (1 to 16), Arg2: reduction above 0 and at most 1 | guests treated | **Stability:** `experimental` — reduces drunkenness for up to this many selected guests, in ascending object id order. |
| `CureGuest` | Arg1: guest id | 0 or 1 | **Stability:** `experimental` — clears one guest's food illness anywhere in the resort. |
| `SoberGuest` | Arg1: guest id, Arg2: reduction above 0 and at most 1 | 0 or 1 | **Stability:** `experimental` — reduces one guest's drunkenness anywhere in the resort. |
| `RepairBuilding` | Arg1: building id | 0 or 1 | **Stability:** `experimental` — restores one building's condition. |
| `CleanDirtyToilet` | Arg1: toilet id | 0 or 1 | **Stability:** `experimental` — cleans one toilet. |
| `EmptyBin` | Arg1: bin id | 0 or 1 | **Stability:** `experimental` — empties one working bin. |
| `SetBuildingStat` | Arg1: building id, Arg2: stat key, Arg3: value | none | **Stability:** `experimental` — sets one instance stat of that building (see [instance stats](#instance-stats)). Zero removes the field; a value outside the stat's bounds stops the game naming the script line. |
| `SetBuildingLook` | Arg1: building id, Arg2: variant key | none | **Stability:** `experimental` — shows a catalog look variant on that building; an empty key restores the base sprite (see [instance look and name](#instance-look-and-name)). |
| `SetBuildingName` | Arg1: building id, Arg2: name | none | **Stability:** `experimental` — gives that building its own name; an empty name restores the catalog text (see [instance look and name](#instance-look-and-name)). |
| `GetGuestHappiness` | Arg1: guest id | happiness (0..1) | **Stability:** `experimental` — reads the guest's current happiness. |
| `GetGuestOpinion` | Arg1: guest id, Arg2: opinion key | opinion (0..1) | **Stability:** `experimental` — reads the named opinion. |
| `GetGuestDesire` | Arg1: guest id, Arg2: desire or need key (text) | value (0..1, `0` for a need the type does not name) | **Stability:** `experimental` — reads one pack desire or mod [guest need](guest-needs.md) of the given guest. |
| `GetObjectParam` | Arg1: object id, Arg2: mod id, Arg3: parameter key | integer parameter value | **Stability:** `experimental` — reads a declared [object parameter](object-scripts.md#object-parameters). |
| `SetObjectParam` | Arg1: object id, Arg2: mod id, Arg3: parameter key, Arg4: whole number | none | **Stability:** `experimental` — sets a declared object parameter of any object (the object-script function is limited to the caller and a staff member's home). |
| `GetBuildingStat` | Arg1: building id, Arg2: stat key | the stored value, `0` when unset | **Stability:** `experimental` — reads the instance stat field `SetBuildingStat` writes, not the effective catalog value. |
| `BreakBuilding` | Arg1: building id | 1 if it broke, else 0 | The building breaks down at once through the normal breakdown (the notice, the repair job, then `BuildingBroken`). A building that is not working (broken, a site, demolished) is left as it is. |
| `DamageBuildings` | Arg1: tile column, Arg2: tile row, Arg3: radius, Arg4: chance from 0 to 1 | buildings broken | Each building within the radius breaks as above with that chance. The draws use the game's random numbers, in the order of the building ids. |
| `FindBuildingByKey` | Arg1: building catalog key | building id, or -1 | **Stability:** `experimental` — the working building of that key with the lowest id (built and not broken), closed ones included. The answer is a float, not a whole number, because `If` compares whole numbers unsigned; `-1.0` is thus below zero, so `If (Result >= 0)` tells whether one was found. |
| `AllowBuilding` | Arg1: building catalog key | 1 if added, 0 if already present | **Stability:** `experimental`. Adds one building to the running world's pool and keeps its prerequisite. |
| `UnlockAllBuildings` | none | number added | **Stability:** `experimental`. Adds all catalog buildings with a build-panel category and a named catalog prerequisite. The active build tree still applies. |
| `DisableBuildTree` | none | 0 | **Stability:** `experimental`. Drops all prerequisites in the running world, as with `build_tree: "none"`. |
| `PlayMusic` | Arg1: playlist filename | none | **Stability:** `experimental`. Cues that playlist track when audio is available; a headless run, or a name that is not exactly one playlist track, does nothing. It does not affect the world hash or replay. |
| `DamageRandomBuildings` | Arg1: number (0..16), Arg2: building catalog key (optional) | buildings broken | **Stability:** `experimental` — draws that many different working buildings anywhere on the map (of that key, if given) and breaks them as `BreakBuilding` does. |
| `RandomInt` | Arg1: count (whole number, 1..32768) | integer from 0 to count - 1 | **Stability:** `experimental` — consumes one simulation random draw and returns it modulo count. |
| `ScheduleShow` | Arg1: building id, Arg2: catalog show key, Arg3: in-game day, Arg4: start hour | positive booking id, or `0` when refused | **Stability:** `experimental` — books a show at a finished stage building. See [runtime show bookings](#runtime-show-bookings). |
| `CancelShow` | Arg1: booking id | `1` when canceled, `0` when refused | **Stability:** `experimental` — cancels a pending booking. See [runtime show bookings](#runtime-show-bookings). |
| `SetBuildingPrice` | Arg1: building id, Arg2: zero-based commodity slot, Arg3: price | none | **Stability:** `experimental` — sets the price of a commodity slot (0..999.99), like the player's price control. |
| `SetBeerPrice` | Arg1: building id, Arg2: price | none | **Stability:** `experimental` — sets the price of the building's beer slot (0..999.99); a building that sells no beer is refused. |
| `SpawnLitter` | Arg1: count (0..20), Arg2/Arg3: tile column and row (optional), Arg4: litter scenery key (optional) | items placed | **Stability:** `experimental` — drops litter on walkable tiles within one tile of the given point. With no coordinates it samples walkable tiles occupied by guests. With no key it uses the first litter entry in the scenery catalog. The normal resort litter settings and global cap apply. |
| `BookIncome` | Arg1: amount, Arg2: text key of the line | none | Adds resort income and shows the labelled amount on the Income tab. |
| `BookCost` | Arg1: amount, Arg2: text key of the line | none | Adds a resort cost and shows the labelled amount on the Costs tab. |
| `NotifyPlayer` | Arg1: text key, Arg2: object id (optional) | none | A line in the game's message list; with an object the player can jump to it. |
| `CreateGuest` | Arg1: guest type key, Arg2: tile column, Arg3: tile row (both optional) | the new id | Creates a guest of a type with `script` or `extend_script` (experimental) on that tile, or at the arrival point (where the bus or ferry guests step off) when no tile is given. |
| `CountGuests` | Arg1: guest type key (optional) | guests | The guests in the resort, or of that type. |
| `SelectGuestsInWater` | Arg1: guest type key (optional) | none | **Stability:** `experimental` — selects the guests on a sea tile ([disasters](disasters.md#effects-in-the-world)). |
| `PlayEffectAt` | Arg1: sprite, Arg2: column, Arg3: row, Arg4: minutes | none | **Stability:** `experimental` — a [sprite effect](disasters.md#effects-in-the-world) at a tile. |
| `PlayEffectOn` | Arg1: sprite, Arg2: object id, Arg3: minutes | none | **Stability:** `experimental` — a sprite effect on an object. |
| `TintScreen` | Arg1: colour, Arg2: strength, Arg3: minutes | none | **Stability:** `experimental` — a screen colour. |
| `FlashScreen` | Arg1: colour, Arg2: strength, Arg3: minutes | none | **Stability:** `experimental` — a screen colour that fades out. |

### Runtime show bookings

> **Stability:** `experimental` — `ScheduleShow` and `CancelShow` may change before stabilizing, until a real mod (official or ported) uses them.

`ScheduleShow` takes the building's object id in `Arg1`, an available catalog show key in `Arg2`, a non-negative `GameDay`
in `Arg3`, and a start hour in `Arg4`. The venue must be a finished building with the `stage` behavior. The show lasts 2.5
in-game hours, so its start must be before 21.5 and its end must be before midnight. The requested time must still be in the
future. The function refuses an invalid venue, unavailable or unknown show, invalid time, or a time that overlaps one of the
venue's regular daily shows or another booking for that venue on that day. A refused call logs its reason and puts `0` in
`Result`; a successful call returns a positive booking id that scripts can store in `ModVar.<name>`.

`CancelShow` takes that positive id in `Arg1`. It returns `1` when it removes a pending booking and `0` with a log entry for
an invalid or unknown id, an already-started show, or a booking whose venue is no longer available. A script can cancel a
booking at one stage and book it again at another compatible stage. A pending booking is dropped if its venue starts being
demolished or disappears. If a venue is closed at the scheduled hour, the show can start while the venue is open within its
2.5-hour window; after that window the engine drops the booking.

A booked show follows the same cast, guest attendance, live-event admission, and finance path as a scheduled show.
`ShowStarted` reports the show key in `EventKey` and the actual host building's object id in `EventObjectId`. Pending bookings,
the next booking id, and any armed runtime show slot are stored in optional save fields. Older saves without these fields load
with no bookings. Replays record the script actions and check the same deterministic world state. The optional fields and
world-hash records are absent when no script uses this API, so existing unmodded saves, replays, and hashes keep their prior
form.

A guest that `CreateGuest` makes did not arrive on a bus or ferry. If its `GuestLogic` is still in `STATE_GUEST_ENTERING_WORLD` after that state's entry runs (an arrival takeover that ended normally counts), the engine shows the guest and moves it to `STATE_GUEST_SEARCH_DESIRE`, so the visit starts where the script placed it. A `GuestLogic` that needs a different start can change state in its entering-world entry or in an arrival takeover (`extend_script`).

A text key (of `BookIncome`, `BookCost` and `NotifyPlayer`) is a key of the text table, following the text key [name rules](mods.md#names); a mod adds it with a text patch.
The selection of `SelectGuests` / `SelectGuestsAround` stays for the rest of the run; call one again to change it.

### Instance look and name

**Stability:** `experimental`

- `SetBuildingLook` takes the building id in `Arg1` and a [catalog variant key](buildings.md#instance-look-variants)
  in `Arg2`. An empty string restores the base sprite. The building keeps its rotation.
- `SetBuildingName` takes the building id in `Arg1` and a name in `Arg2`. Names use up to 31 UTF-16 code units
  and exclude control characters. An empty string clears the name and restores the catalog text. The instance name
  is stored in UTF-8 and appears through `BUILDING_NAME` in building dialogs.

A `mod-action` with a building `object` may carry optional `text` alongside its bounded integer `value`.
The text uses the same limits as the name and reaches the event handler in `EventText`. An omitted text field
yields an empty string. The recording stores the concrete object id, action, integer value and text, with the
usual command string escaping. A handler can use the payload like this.

```text
OnEvent ModAction rename
    Set Arg1 EventObjectId;
    Set Arg2 EventText;
    Function SetBuildingName;
End
```

For a player-entered name, submit this action when a [TextField](gui-patches.md#text-field) confirms in Lua.
Both fields are saved with their writer mod and are excluded from the world hash.

### Instance stats

**Stability:** `experimental`
`SetBuildingStat` changes one building beside its catalog definition. The stat names are the save and hash keys:

| Arg2 | Arg3 | Applied to |
|---|---|---|
| `capacity` | -32..64 | The definition's guest capacity; the effective value stays in 1..255. |
| `queue` | -32..64 | The definition's queue length; the effective value stays in 0..255. A queue that shrinks keeps its waiters and refuses new ones. |
| `appeal` | -50..100 | The provider scores of the building, as a percentage; the stored commodity intensities stay as they are. |
| `income` | -50..100 | The booked sale income, as a percentage of the agreed price; the guest's price does not change. |
| `cost` | -50..100 | The booked sale cost, as a percentage. |
| `breakdown` | -50..100 | The failure chance after `fail_age * age + fail_percent`, as a percentage, capped at 90. |

`0` removes the field and restores the definition's value. The record itself goes when its last field does. A script sets
the arguments and calls the function from an `OnEvent ModAction` block, usually with `EventObjectId`:
```text
OnEvent ModAction upgrade
    Set Arg1 EventObjectId;
    Set Arg2 "capacity";
    Set Arg3 4;
    Function SetBuildingStat;
End
```
A value outside the table stops the game with the mod, script, line and function. Each field remembers the active world
mod that wrote it; two mods writing the same field replace each other and do not stack. **Stability:** `experimental` — saves
store them in optional `building.upgrades` ([saves](../../architecture/data-formats/saves.md#mods)) and the world hash
emits one `building.upgrade.<stat>` record per field ([world-hashes](../../testing/world-hashes.md#model-emitter)).

Building pool additions and the runtime build-tree override survive save and reload. An open build panel closes when its
availability changes and shows the updated list when reopened.

The repair and cleaning effects use the eligibility rules of [object scripts](object-scripts.md#character-work)
and can reach a target anywhere in the resort. The single-target effects return 1 when work was done.

### Runtime disasters, weather and arrivals

**Stability:** `experimental` — These world-script functions work in `OnUpdate` and event blocks, including `OnEvent ModAction`.
Durations are game hours above 0 and up to 720. Kind keys ignore ASCII case.

| Function | Arguments | Result | Effect |
|---|---|---|---|
| `StartDisaster` | Arg1: disaster kind, Arg2: hours | 1 if queued, 0 if suppressed or already pending or active | Starts a [disaster](disasters.md#runtime-controls) during the disaster update. |
| `SuppressDisaster` | Arg1: disaster kind, Arg2: 1 to suppress, 0 to allow | none | Skips due events of that kind and ends active ones during the disaster update. |
| `SetWeather` | Arg1: weather kind, Arg2: hours | none | Switches on the weather update and holds the schedule until the override expires. A new call replaces the override. |
| `SetWeatherPaused` | Arg1: 1 to pause, 0 to resume | none | Holds scheduled transitions. On resume, due transitions catch up after any override. |
| `SpawnArrival` | Arg1: base guest count (1..300) | 1 if queued, 0 if the queue has 16 requests | Dispatches a ferry or bus according to the map, even while scheduled arrivals are paused. Arrival steering applies. |
| `SetArrivalsPaused` | Arg1: 1 to pause, 0 to resume | none | Holds scheduled arrivals. Vehicles already in the world continue their routes. |

`SetWeather`, `StartDisaster` and `SuppressDisaster` use the `snake_case` keys listed under [world events](#world-events) and also accept the pre-1.18 PascalCase names (`HeatWave`, `LightRain`, `HeavyRain`, `WaterContamination`, `BeerShortage`) as aliases. `SetWeather` preserves the scheduled guest desire modifiers. When the override expires, weather returns to the kind it replaced, then applies any due scheduled transitions if the schedule is running. Lighting, rain and `WeatherChanged` follow the weather update as usual.

Pending requests, active overrides and pause or suppression settings survive reload in `world.runtime_controls`. The save
and world hash omit the field when the controls have no state to preserve. Replays run the same scripts and record the
player's `mod-action` commands.

### Labelled money lines
`BookIncome` and `BookCost` book the amount on the line of the key for the current game day, as cents in the named variables `fin.day`,
`fin.i.<key>` (income) and `fin.c.<key>` (cost) of the script (`mod-world-script-report` lists them). These entries are saved when a script
uses them.

The Income and Costs tabs show today's labelled amounts below the standard rows, using the active language's text for each key.
Scripts that use the same key contribute to the same line on that tab. Click the page number to see further lines when the list spans
more than one page. The amounts are included in the existing attraction income and daily cost totals.

### Limits
| Limit | Value |
|---|---|
| Radius | 0 to 16 tiles |
| Amount of one `BookIncome` or `BookCost` call | above 0, up to 10000 |
| Change of a happiness or desire | -1 to 1 |
| Chance of `DamageBuildings` | 0 to 1 |
| Buildings of one `DamageRandomBuildings` call | 0 to 16 |
| Items of one `SpawnLitter` call | 0 to 20 (and the resort holds at most 500 pieces of litter) |
| Price of `SetBuildingPrice` and `SetBeerPrice` | 0 to 999.99 |
| Distinct money line keys of one script in a day, shared by income and costs | 16 |
| Objects of mod types created a day, and of one mod type | 20 and 40, counted as for the [object functions](object-scripts.md#limits) |

The L0 test mod `tests/mods/l0_world_effects` runs every function.

## Named and shared mod variables
> **Stability:** `experimental` — The named variables `ModVar.<name>` and the shared variables `ModVar.<modId>.<name>` (with their save fields) are experimental and may change before stabilizing, until a real mod (official or ported) uses them.

Besides `Var0`..`Var31`, mod world scripts may use any number of named 32-bit integer variables:
- `ModVar.<name>` belongs to the script itself (no 32-slot limit). Unset variables read as `0`.
- `ModVar.<modId>.<name>` is shared across all scripts of `<modId>` and readable/writable by any other mod script. Because mod
  scripts run in load order, a later mod sees values written by earlier mods and wins when both write the same shared variable.
- `SetVar.<name>` is shared across the scenarios of the active [scenario set](scenarios.md#scenario-scripts-and-set-variables) and persisted in `progress.json` and saves; outside a set it reads `0` and ignores writes.

See the [name rules](mods.md#names) for the variable name and mod ID. Named and shared variables work in `Set`, `Add`,
`Minus`, `Divide`, `Multiply` and `If`.

## World options
> **Stability:** `experimental` — `ModOption.<id>` is experimental, see [world-options.md](world-options.md).

A world mod that declares `world_options` in `mod.json` reads the value chosen for the new game as `ModOption.<id>` (see the [name rules](mods.md#names)) (a toggle `0`/`1`,
a choice its index, a number as it is). It is read-only and fixed for the life of the world.

## Refused calls
The scenario keeps the last word on winning and losing. Before the game starts, every active mod's `scripts/world/*.wsc` is
parsed and checked, and the game stops with a message naming the mod, the file and the reason when a script contains:
- `Function UnlockNextScenario;`
- `ShowMenu ScenarioWon`
- `ShowMenu GameWon`
- `ShowMenu ScenarioLost`

or has no `STATE_WORLD_STARTUP`, more than 10 states, or a syntax error. Every other function (the [effect functions](#effects-on-the-resort) among them, `PauseGame`, `ResumeGame`,
`LockMap`, `UnlockMap`, `NoBreakDowns`, `AllowBreakDowns`, `NoLitter`, `Debug`) and every other `ShowMenu` dialog is allowed.

## Values and commands
- `If` operators are `==`, `!=`, `<`, `>`, `<=` (also `=<`), `>=` (also `=>`), `&&` and `||`.
- Read in `If ( <left> <op> <right> )` and on the right of `Set`, `Add`, `Minus`, `Divide`, `Multiply`: the script's own
  `Flag<n>`, `Var<n>` and `ModVar.<name>`, shared `ModVar.<modId>.<name>`, the event arguments `EventKey`, `EventObjectId` and
  `EventValue`, `EventLeaveReason`, `EventText`, and the world's values (`GameDay`, `GameTime`, `PlayerCash`, `IncomeToday`, `ProfitToday`, `GuestCount`,
  `ResortRating`, `BuildingCount<KEY>`, `ScenarioObj<n>`, ... as listed in the pack's `scripts/world_vocabulary.json`).
- Written: `Flag<n>`, `Var<n>`, `ModVar.<name>`, `ModVar.<modId>.<name>`, `PlayerCash`, `GameTime` (only in
  `STATE_WORLD_STARTUP`), `DemoTime`, `ScenarioObj<n>` (the objective marks the player sees; they do not win),
  `BeerActive<BEER>`, `DefaultBeer<BUILDING>`, `EventActive<SHOW>`, `WeatherDayOffset`, `DisasterDayOffset`,
  `ArrivalWeight<TYPE>` (0..1000; **Stability:** `experimental`), `ArrivalBonus` (-100..500 percent; **Stability:** `experimental`).
- `Random<n>` and `RandDWORD<n>` are legacy value prefixes with no random draw: the interpreter reads them as a value of an
  unknown kind, so `If ( Random100 < 20 )` is never a chance. In a mod world script, use `Function RandomInt` with `Arg1`
  as the count and read `Result` instead. `--check-mods` and the start-up log name the mod and file when a mod world
  script uses either prefix.
- `ArrivalGenderBias` (**Stability:** `experimental`) is a saved percentage clamped to -100..100, with 0 for normal arrivals.
  Positive values reduce the weight of male guest types, and negative values reduce the weight of female guest types.
  At either extreme the other gender's solo weight is zero. This also biases the solo gender mix of rating-based arrivals.
  Group membership and boats with explicit guest lists keep their configured types.
- Commands: the scenario's DSL (`If`/`Else`/`End`, `Set`, `Add`, `Minus`, `Divide`, `Multiply`, `ChangeState <state> [Time t];`,
  `Function`, `ShowMenu`, `PlaySound`, `MoveCamera`, `Message`, `Create`, `Path`, `Grass`, `Area`, `BoatPoint`, `BoatEntry`,
  `BoatExit`, `BoatEvent`, `CircuitPoint`, `Disaster`, `Weather`).

### Built-in condition values

`GuestCount`, `BreakdownCount`, `VandalismCount`, `CleanerCount`, `MechanicCount`, `SecurityCount`, `LifeGuardCount`,
`RepCount`, `DemoTime`, `SandBox`, `LitterCount`, `UnHappyLeavers`, `ProfitToday`, `ConstructCount`,
`AllBuildingsOperating`, `GuestPartyCount`, `GuestTottyLevel`, `GuestBeautyLevel`, `DiffConstructCount`, `BuildTreeExist`,
`GuestsEaten`, `GuestsDrowned`, `FinesCollected`, `GuestShagCount`, `GuestPissedCount`, `WeatherDayOffset`, `IncomeToday`,
`GuestSafetyLevel`, `BarsBuilt`, `DisasterDayOffset`, `Me`, `GameTime`, `ResortRating`, `GameDay`, `PlayerCash`, `EventKey`,
`EventObjectId`, `EventValue`, `EventObjectId2`, `EventDetailKey`, `EventLeaveReason`, `EventText`, `ArrivalBonus`, `ArrivalGenderBias`.

## Saves and replays
Mod scripts are simulation, so their mod is recorded in saves and replays ([mods.md](mods.md#saves-and-replays)). A save stores
each mod script's state name, flags, variables and optional `named_variables` in `world.mod_scripts`, shared variables in
optional `world.mod_variables`, and arrival steering overrides in optional `world.arrival_weights`, `world.arrival_bonus` and
`world.arrival_gender_bias`
([saves](../../architecture/data-formats/saves.md#mods)); when unset those keys are not written, and saves, replays, world
hashes and goldens stay as they were. Older saves without those keys continue to load. The world hash has a `ModWorldScripts`
class (and `ModSharedVariables` when shared variables are set, `ArrivalSteering` when arrival weights, bonus or gender bias are set) only
when active.

## Tests
- Unit: `world_script_mod_test` (the scenario's script and two mod scripts in order on one tick, a state budget per script,
  refused calls, `OnEvent` blocks, this page against the code), `guest_leave_reason_test` (the reason mapping),
  `guest_query_details_test` (guest name and thought text), and
  `world_receive_test` (a mod script's `ChangeState` stays in that mod; messages reach the scenario, then the mods).
- Game, L0, experimental script effects: `tests/l0_mod_script_vip.txt` and `tests/l0_mod_script_vip_limits.txt` (`tests/mods/l0_script_vip`: a guest with `extend_script` created, read, graded and made ill; the creation limit), `tests/l0_mod_script_disaster.txt` (`tests/mods/l0_script_disaster`: found and damaged buildings, prices, litter), `tests/l0_mod_script_queue_host.txt` (`tests/mods/l0_script_host`: a custom staff member walks to the busiest ride) and `tests/replay_l0_script_resort_effects.txt` (these effects recorded and replayed).
- Game, L0, runtime show bookings: `tests/l0_mod_show_booking.txt` (`tests/mods/l0_show_booking`: cancellation and rebooking across two stages, invalid calls, demolition, save/load, one cast and `ShowStarted` at the new venue, and live-event admission accounting), `tests/replay_l0_mod_show_booking.txt` (pending booking state recorded and replayed with matching hashes).
- Game, L0: `tests/l0_mod_arrival_steering.txt` (`tests/mods/l0_arrival_steering`: `arrival_weight`, `ArrivalWeight<TYPE>`, `ArrivalBonus`, `ArrivalGenderBias`, `OnEvent VehicleLoading` and save/load), `tests/l0_mod_world_effects.txt` (every effect function, a save reloaded), `tests/l0_mod_world_effects_bad_*.txt` (wrong arguments stop the game naming the line), `tests/replay_l0_mod_world_effects.txt` and its `_refused` twin, `tests/l0_mod_world_script.txt` (the mod `tests/mods/l0_world_script` pays 5000 each day: checked after two days
  and after a save written before midnight), `tests/replay_l0_mod_world_script.txt` and
  `tests/replay_l0_mod_world_script_refused.txt` (the replay recorded with the mod matches with it and is refused without it),
  `tests/l0_mod_world_random_operand_warn.txt` (a mod script with the legacy `Random<n>`/`RandDWORD<n>` operands warns and
  names `RandomInt`), `tests/l0_world_music_hint.txt` (`PlayMusic` cues the synthetic L0 track without moving the unmodded world-hash golden),
  `tests/l0_mod_world_events.txt` (`tests/mods/l0_world_events` counts each event), `tests/l0_mod_world_events_ext.txt`
  (`tests/mods/l0_world_events_ext` covers all world events, header filters, `EventKey`/`EventObjectId`/`EventValue`/`EventLeaveReason` and
  save/load), `tests/l0_mod_world_vars.txt` (`tests/mods/l0_world_vars_a` and `l0_world_vars_b` cover >32 `ModVar.<name>`
  variables, cross-mod `ModVar.<modId>.<name>`, load-order precedence and save/load), `tests/l0_mod_world_script_refused.txt`
  (`tests/mods/l0_world_refused` opens `ScenarioWon` and stops the start), `tests/l0_mods_world_scripts.txt` (two world
  mods with scripts at once, saved and loaded). `tests/l0_mod_loan.txt` (`tests/mods/l0_loan`: `mod-action` loans, refusals of an
  undeclared action, a value out of range and an inactive mod, repayment on the next day, a save keeping the debt),
  `tests/l0_mod_loan_gui.txt` (the patch's HUD button, and the dialog opened by `ShowMenu` whose buttons answer with `mod-action`) and
  `tests/replay_l0_mod_loan.txt` / `tests/replay_l0_mod_loan_refused.txt` (the replay `l0_loan.replay` matches with the mod and is
  refused without it). `mod-world-script-report <mod>/<file>` reports a mod script's
  `state=`, `flags=`, `var0=`..`var7=` and named variables; `mod-var-report <mod>` reports shared variables.
- Game, L0, experimental instance stats: `tests/l0_mod_building_upgrade.txt` (`tests/mods/l0_building_upgrade`: two kiosks, one
  upgraded through `mod-action object=...`, save and reload, `world-hash expect-same`, zero removes the fields),
  `tests/l0_mod_building_upgrade_bad_value.txt` (an out-of-bounds value stops the game naming the script line) and
  `tests/replay_l0_mod_building_upgrade.txt` (the recorded replay of the two placed kiosks and the upgrade).
- Game, L0, experimental guest events: `tests/l0_mod_guest_events.txt` and `tests/replay_l0_guest_events.txt` use a test guest script to stage the couple and fight, and the kiosk to serve an arriving guest. The save round trip covers an in-progress fight.
