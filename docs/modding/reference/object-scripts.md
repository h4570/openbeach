# Object scripts

Object scripts (`scripts/object/<name>.obs`) drive guests and staff inside the simulation tick. Because they change the world state, a mod that ships object scripts or vocabulary patches is a **world mod** (`"scope": "world"` or omitted in `mod.json`); presentation mods are refused at start-up if they contain files under `scripts/object/` or `scripts/object_vocabulary.patch.json`.

See [Mod API and format versions](api-versions.md) for the object script header and the compatibility policy.

## File format and header

Every object script starts with the header line `#obl-script 1 object` (LF or CRLF) followed by `State` blocks. Comments begin with `//` (or `/`) and run to the end of the line. Statements end with `;`.

```text
#obl-script 1 object
State STATE_NULL
	OnEntry
		Set WalkAnimation "D_WALK_NORMAL";
		Set StandAnimation "D_STAND_NORMAL";
		Set WalkSpeed 60;
		ChangeState STATE_STARTUP;
	End
End
```

All `scripts/object/*.obs` files shipped by active mods are parsed in **strict mode** at start-up: any unknown command, function, value, state, or message (including in `ChangeState`, `ExitState`, and `EndMessage`), or any parse error, stops the start naming the mod id, file path, and 1-based line number.

## Mod states and messages (`scripts/object_vocabulary.patch.json`)

Mods never pick numeric ids for their own states or messages. Instead, declare new names in `scripts/object_vocabulary.patch.json` (`obl.object_script_vocabulary_patch` v1):

```json
{
  "format": "obl.object_script_vocabulary_patch",
  "version": 1,
  "states": ["STATE_BUSKER_WALK", "STATE_BUSKER_PERFORM", "STATE_BUSKER_LEAVE"],
  "messages": ["MT_BUSKER_DONE"]
}
```

- State names must match `^STATE_[A-Za-z0-9_]+$`; message names must match `^MT_[A-Za-z0-9_]+$`.
- The engine assigns sequential ids after the pack's maximum id, walking active mods in load order and sorting names alphabetically within each mod. Because saves and replays record the active world mods in load order, ids match on every load.
- Any name that collides with the pack or with an earlier mod is refused at start-up, naming both sides.
- `obl.save` writes `base.state` by name using the merged vocabulary, so saving mid-script in a mod state reloads into the same state.

## Attaching a script to guests and staff

- **Guest types (`guests/<set>.json`, `obl.guest_set` v2):** add an optional `"script": "<stem>"` field on a guest type entry (for example via `guests/l0.patch.json`) to replace the scenario's default `GuestLogic` with `scripts/object/<stem>.obs`. To add states, message handlers, and lifecycle takeovers on top of `GuestLogic` without replacing it, use `"extend_script"` and `"script_takeovers"` instead (experimental; see below). Omitting both keeps the scenario's default `GuestLogic`.
- **Buildings (`catalog/buildings/<key>.json`, `obl.building` v2):** add an optional `"object_script": "<stem>"` to run a script on the building itself, or `"guest_use_script": "<stem>"` (experimental; see below) to run a mod script on guests while they visit the building.
- **Staff records (`catalog/staff/<key>.json`, `obl.staff` v2):** `"script"` selects the staff profession class (`BUILDER`, `CLEANER`, `MECHANIC`, `LIFEGUARD`, `REP`, `SECURITYGUARD`, `SERVE`, or `CUSTOM`). Add an optional `"object_script": "<stem>"` field to override that profession's default object script with `scripts/object/<stem>.obs`.
  - **`"script": "CUSTOM"`** creates a first-class custom staff profession (`ObjectType::CustomStaff`) and **requires** `"object_script"`. Custom staff do not affect built-in profession counters, scenario checks, or built-in staff browser tabs, while remaining included in general staff totals, wages, and building `operation.staff` slots. Apply-to-all wage/shift actions and prev/next staff browsing stay scoped to the custom staff's catalog `key` (or its optional `"profession_group"` key in `obl.staff`, e.g. to group male/female variants of one profession). Custom staff save and reload in `obl.save` with `"class": "custom"`, their catalog `type`, and their merged object-script state name. Hire them with the `hire-staff` command (`profession=<staff_key>`) or a `HireStaff:<staff_key>` GUI button action ([gui-patches.md](gui-patches.md#mod-button-actions-and-runtime-control)).

## Blocks and commands

- **State block:** `State <STATE_...> ... End` containing `OnEntry ... End`, `OnExit ... End`, `OnUpdate ... End`, and `Message <MT_...> ... End` (with `OnReceipt ... End` and/or `OnSend ... End`).
- **Commands:**
  - `ChangeState <STATE_...> [Time <seconds>];` — switch state immediately or after a delay.
  - `Message <MT_...> <receiver> <data> <flags> [Time <sec>] [MaxTime <sec>] [FloatData <v>] [State <v>] [SendFrom <v>];` — send a message.
  - `PlayAnimation <name> [Finish <anim>] [NotLooped] [Reverse] [ExitState <STATE_...>] [MaxTime <sec>] [EndMessage <MT_...>];` — play an animation.
  - `PlaySound <name>;` — play a 3D sound at the object's position.
  - `Function <name>;` — call a built-in engine function (case-insensitive).
  - `Set <target> <value>;`, `Add <target> <value>;`, `Minus <target> <value>;`, `Multiply <target> <value>;`, `Divide <target> <value>;` — update a variable.
  - `If (<left> [<op> <right>]) ... [Else ...] End` — branch; operators are `==`, `!=`, `<`, `>`, `<=`, `=<`, `>=`, `=>`, `&&`, `||` (separated by spaces).
  - `Switch (<value>) Case <v>: ... End` — multi-way branch.
- **Operands:** built-in value names (case-insensitive), numbers, `"quoted strings"`, `STATE_*` names, `Random<n>`, and `RandDWORD<n>`.

## Functions

The engine's fixed list of `Function <name>;` targets (matched ignoring ASCII case; kept in step with `src/game/objects/script_program_api.cpp` by a unit test):

- **Guest desires & opinions:** `UpdateDesires`, `UpdateOpinions`, `SearchDesire`, `AlterDesires`, `MissedDesire`, `ImproveOpinions`, `AlterPriceOpinion`, `AlterQueueOpinion`, `AlterSafetyOpinion`, `BadSafetyOpinion`, `IncrementOpinions`, `DecrementOpinions`, `DoSpotOpinion`, `UpdatePurchaseOpinion`, `UpdatePriceScore`, `ShowThumbsOverlay`, `ShowThumbsDown`, `SetupStartValues`, `AddRide`, `RandomisePallete`, `RandomiseAttachedPallete`, `SetVisible`, `SetInvisible`, `Lit`, `UnLit`, `FaceSender`, `FaceEachOther`, `FaceCamera`, `ClearMyDelayedMsgs`, `KillMe`, `Debug`
- **Guest movement & areas:** `GetConsumePoint`, `GotoDancePoint`, `WalkToBeach`, `FindWalkPoint`, `WalkAlongPath`, `WanderBeach`, `GetonPath`, `HeadForBin`, `LookForBench`, `HeadForShore`, `LookForIllPoint`, `HuddleComplaintsOffice`, `HuddleWharf`, `HeadForEntryPoint`, `GotoWorldUnloadPoint`, `SetSurfacePoint`, `GenerateBlockedMessage`, `AlertGuests`
- **Guest hotel, social & misc:** `FindSomeWhereToStay`, `WakeUpTime`, `LeaveHotel`, `ReleaseHotel`, `DemolishedAsleep`, `NoPathToAccomadation`, `LookForTotty`, `DoIFancySender`, `MoveActionPerson`, `SetupSnogOffset`, `FindFightPoint`, `FindFightPerson`, `SendOutFightingMsgs`, `SetupFightTime`, `CreateLitter`, `LookForVandalItem`, `VandaliseBin`, `ReleaseBin`, `PlayToiletSound`, `CheckToiletStench`, `SendOutToplessMessages`, `RandomCrowdAnim`, `Sunburn`, `SendOutDeathMessage`
- **Guest thoughts:** `AddPulledThought`, `AddSexThought`, `AddDumpedThought`, `AddOffThought`, `AddDrowningThought`, `AddBadLeaveThought`, `AddBuildingFullThought`, `AddThoughtIDidnt`, `AddThoughtIDidIt`, `AddCommodBeachClosed`, `AddIllPurchaseThought`
- **Swimming & water sports:** `UpdateDrowning`, `DecideSwimAction`, `SurfPaddlePoint`, `SurfToBeach`, `GiveBackBoard`, `GiveBackLilo`, `GetNextPoolPoint`, `ChooseFunSlideAction`, `SetupFunPoolSwim`, `GetSeaEntry`, `WindSurfStraight`, `WalkToWindSurf`
- **Builder:** `ResetBuilderIdle`, `FindNearestValidTile`, `MakeStartEndCellValid`, `MakeStartEndCellBuilding`, `CheckForFemaleGuests`, `ResetNumBuildersWhistling`, `FaceGuestWhistling`, `RemoveBuilding`, `RemoveCostPoint`, `FreeBuilderOfJob`, `FreeBuilderOfJobNoBuildCallCheck`, `ReallocateBuilders`, `DeterminWhenToGoOnBreak`, `BuilderWasASleep`, `CheckForJobs`, `SetDrawPosBuild`, `SetDrawPosServe`
- **Cleaner:** `FindLitter`, `FindBinToClean`, `FindToiletToClean`, `FindUrgentClean`, `RemoveLitter`, `GoToBinFront`, `FaceBin`, `CleanBin`, `CleanToilet`, `ResetIdle`, `FaceLitter`, `FindWanderPos`, `DidNotClean`, `StartedCleaning`, `IdleThought`, `DirectedThought`, `StrollThought`, `CleanToiletTime`, `FindBestScoredJob`
- **Security:** `FindMisdemeanour`, `IncNumSeriousFines`, `IncNumMinorFines`, `IncNumJailed`, `IncNumCautioned`, `GoToFineOffsetAtHut`, `SetFacingDir`, `ChooseAction`, `SendDetainTickerMsg`, `Move2Hotel`
- **Lifeguard:** `Move2Tower`, `FindBeachPoint`, `FnMove2SeaEntry`, `Move2SeaEntryPoint`, `SearchForGuests`, `PullGuest`, `FaceLadder`, `FindBeach`, `GuestDrowned`, `GuestSaved`, `IsInMyArea`, `OffsetAfterRescue`, `SetGuestInvisible`, `SetGuestVisible`, `CheckGuestStillAlive`
- **Mod characters (mod scripts only):** `FindNearestBuilding`, `FindNearestCommodity`, `FindBusiestBuilding`, `WalkToObject`, `ChangeGuestsHappiness`, `ChangeGuestsDesire`, `ChangeGuestsOpinion`, `PayMoney`, `ChargeMoney`, `CreateObject`, `RemoveObject`, `SendToNearby`, `GetGuestDesire`, `EndBuildingUse`, `EndGuestTakeover`, `GetObjectParam`, `SetObjectParam`, `GetGuestHappiness`, `GetGuestOpinion`, `FollowObject`, `GroupLeader`, `GroupSize`, `GroupMember`, `SendToGroup`, `PlayEffect` (details in the sections below)
- **Character work (mod scripts only)** `FindNearestIllGuest`, `FindNearestDrunkGuest`, `FindNearestBrokenBuilding`, `FindNearestLitter`, `FindNearestOffender`, `CureGuest`, `SoberGuest`, `RepairBuilding`, `CleanDirtyToilet`, `EmptyBin`, `FineGuest`, `CureGuests`, `SoberGuests`, `RemoveNearbyLitter`
- **Mechanic & rep & shared staff:** `FindJob`, `LookForBetterJob`, `LookWatering`, `DidNotRepair`, `FinishedRepairs`, `Repairing`, `GetWateringPos`, `FacePlant`, `MoveToNextBuilding`, `LookForGuests`, `ArrivedAtGuest`, `AddToBoostTotal`, `PatrollingThought`, `AddOpinionData`, `DecIdleTime`, `ResetDirectingStaff`, `SendToJob`, `StartShift`, `EndShift`, `DrawAttention`, `GotAttention`, `ForgetAttention`

## Values

The engine's fixed list of script variables and constants (matched ignoring ASCII case; kept in step with `src/game/objects/script_program_api.cpp` by a unit test):

- **Core & message operands:** `Me`, `Sender`, `Owner`, `NO_OBJECT`, `true`, `false`, `Default`, `State`, `GameTime`, `WorldStarted`, `WorldX`, `WorldY`, `Moving`, `DestObject`, `DestObjectEntranceX`, `DestObjectEntranceY`, `DrawOffsetX`, `DrawOffsetY`, `MessData`, `MessFloatData`, `MessFlags`, `MessState`, `MsgChar`, `DebugInfo`, `NeedsAttention`, `CurWeather`, `WthrLightRain`, `CurEvent`, `EventID`
- **Guest desires:** `DesireCommodFam`, `DesiredCommod`, `DesiredCommodText`, `DesiredCommodSeaClosed`, `DesireStroll`, `DesireSunbathing`, `DesireSwimming`, `DesireAccomodation`, `DesireAlcohol`, `DesireAmusement`, `DesireFirstAid`, `DesireHeadAche`, `DesireMeals`, `DesirePartyFun`, `DesireShower`, `DesireSnacks`, `DesireSoftDrinks`, `DesireSouvenirs`, `DesireSportsFun`, `DesireToilet`, `DesireWaterSportsFun`, `DesireLeaveResort`, `DesireVandalise`, `DesireFight`, `DesireFlirt`, `DesireUmbrellas`, `DesireSunTanLotion`, `DesireHardSex`, `DesireSleep`, `DesireScared`
- **Guest state & attributes:** `Cash`, `CommodPrice`, `MaxPrice`, `Happiness`, `Drunk`, `Oxygen`, `ImMale`, `Topless`, `FoodIll`, `ImIll`, `FoodIllDecay`, `SunburnLevel`, `ApplyLotion`, `AppliedLotion`, `AmountLotion`, `LeavingEarly`, `MissedPurchase`, `JustLittered`, `LitterInBin`, `WaitingForDeath`, `Vehicle`, `WharfID`, `HotelID`, `StayingAt`, `ComplaintsHut`, `IceDropScore`, `MySeaArea`, `StageDirection`, `IsEntryPointClear`, `OpinionBeauty`, `OpinionCost`, `WorstOpinion`, `WorstOpinionVal`, `BestOpinion`, `BestOpinionVal`, `MyOffence`, `NoOffence`, `FightPerson`
- **Movement & animation:** `Walkpoint`, `WalkpointX`, `WalkpointY`, `Walkanimation`, `StandAnimation`, `CurrentAnimation`, `WalkSpeed`, `MyDir`, `DestDir`, `NotOnPath`, `NumTimesBlocked`, `Fidget`, `Activity`, `OnBack`, `OnFront`, `OnSide`, `StopAction`, `RepeatAction`, `ActionState`, `ActionPerson`, `ActionFat`, `AttachedSprite`, `AttachedAnimation`, `AttachedDirection`, `AttachedOffsetX`, `AttachedOffsetY`
- **Staff shared:** `Home`, `HomeEntranceX`, `HomeEntranceY`, `HomeClosed`, `AtHome`, `AtWork`, `StartTime`, `EndTime`, `StaffWage`, `StaffWalkpoint`, `IdleTime`, `IdleTimePerHour`, `LastAction`, `DirectingStaff`, `DirectToObject`, `FoundDirecting`, `DirectingPosX`, `DirectingPosY`, `TimesPathBlocked`, `NearestValidTileX`, `NearestValidTileY`, `Night`, `InHut`
- **Cleaner & mechanic:** `FoundLitter`, `FoundBin`, `BinFull`, `ToiletDirty`, `FoundToilet`, `LitterDistance`, `EmptyBinAnimation`, `StaticBinAnimation`, `WanderPosX`, `WanderPosY`, `BinPosX`, `BinPosY`, `UrgentClean`, `UrgentType`, `FoundRepair`, `FoundBetterJob`, `IsBuilding`, `RepairType`, `WateringPosX`, `WateringPosY`, `LookForNearestJob`, `JobType`
- **Builder:** `BuildEntPointX`, `BuildEntPointY`, `BuildFacing`, `RestFacing`, `BuilderNumber`, `NumTimesPlayedAnimInRow`, `WaitTillMorning`, `NumBuildersWhistling`, `AmIDemolishing`, `IsJobStillValid`, `BuilderLocation`
- **Security:** `FoundMisdemeanour`, `Tolerance`, `ActionToTake`, `Offender`, `FightWithID`, `NumMinorFines`, `NumSeriousFines`, `MinorFineCost`, `SeriousFineCost`, `PatrolVelocity`, `DoubleFine`, `FineOffsetX`, `FineOffsetY`, `FineLevel`, `ExitPointX`, `ExitPointY`, `SecurityOffice`, `TellOff`
- **Lifeguard & rep & shark:** `Saving`, `SavingID`, `InSea`, `EnteringSea`, `SavingX`, `SavingY`, `DistanceToSender`, `Rescue`, `RescueSwim`, `InMyArea`, `AtHotel`, `DrawingGuest`, `SavingDistance`, `RescueThenDeath`, `GuestAlreadyBeingSaved`, `TalkingID`, `TimetalkingToGuest`, `TimetalkingToGuestFloat`, `PerCentToBoostGuest`, `SentToGuest`, `GuestOffSetPosX`, `GuestOffSetPosY`, `MyVictim`, `MyVictimOffsetX`, `MyVictimOffsetY`, `VictimDir`
- **Mod registers (mod scripts only):** `Arg1`, `Arg2`, `Arg3`, `Arg4`, `Result`

## Generic functions for mod characters

> **Stability:** `experimental` — The generic functions for mod characters, their argument registers (`Arg1`..`Arg4`, `Result`) and their limits are experimental and may change before stabilizing, until a real mod (official or ported) uses them.

A mod script (never a pack script: the parser refuses these names there) can use generic functions to make a character that does something, such as a busker or a vendor. A function reads its arguments from the registers Arg1 to Arg4 and leaves its answer in Result. Set the arguments with `Set`, read the answer with `If` or `Set`:

```text
Set Arg1 "kiosk";
Function FindNearestBuilding;
If (Result != NO_OBJECT)
	Set Arg1 Result;
	Function WalkToObject;
End
```

- The registers belong to one run of a handler (`OnEntry`, `OnUpdate` or one message handler). They start at zero in each run, so keep nothing in them between handlers; saves and replays never see them.
- A text argument is a quoted string. A message type is written as `MT_...` (the mod's own names included) and is a number in an argument.
- A function stays in the simulation tick and draws only on the simulation's random numbers, so replays stay exact and a save in the middle of a script reloads and goes on the same.
- A wrong argument or a call over a limit stops the game with a message that names the script line and the function. Nothing runs slowly.

| Function | Arguments | Answer in Result | What it does |
|---|---|---|---|
| FindNearestBuilding | Arg1: building key (text) | the building's id, or NO_OBJECT | The nearest building with that catalog key. |
| FindNearestCommodity | Arg1: commodity family key (text), such as "SOFTDRNK" | the building's id, or NO_OBJECT | The nearest building that sells something of that family. |
| FindBusiestBuilding | Arg1: building catalog key (optional) | the building's id, or NO_OBJECT | **Stability:** `experimental` — the open working building with the most guests queued or being served, taken together (hotel residents do not count); a tie goes to the lowest id. NO_OBJECT when every matching building is empty (test with `!= NO_OBJECT`). |
| WalkToObject | Arg1: object id | none | Walks to the object (a building's entrance). The walk ends like any other, with the message for arriving or for a blocked path. |
| ChangeGuestsHappiness | Arg1: radius in tiles, Arg2: change from -1 to 1 | guests changed | Adds the change to the happiness of the guests around, kept between 0 and 1. |
| ChangeGuestsDesire | Arg1: radius, Arg2: desire or need key (text), Arg3: change | guests changed | The same for one desire (such as "SNACKS") or an experimental mod [guest need](guest-needs.md) (only guests whose type names the need). |
| ChangeGuestsOpinion | Arg1: radius in tiles, Arg2: opinion key, Arg3: delta (-1..1) | guests affected | **Stability:** `experimental`. Adjusts the opinion of nearby guests by the delta, clamped to 0..1. Keys are `beauty`, `crowding`, `attractiveness`, `price`, `variety`, `cleanliness`, and `safety`. |
| PayMoney | Arg1: amount | none | Income of the resort, shown in the finances as an attraction income. |
| ChargeMoney | Arg1: amount | none | A cost of the resort, shown in the finances as a cost. |
| CreateObject | Arg1: guest type key (text), Arg2: object id (optional, default the caller) | the new id | Creates a guest of a type with `script` or `extend_script` at the object. Support for `extend_script` is experimental. |
| RemoveObject | Arg1: object id | none | Removes a guest of a mod type, like the message that kills an object. |
| SendToNearby | Arg1: radius, Arg2: message, Arg3: data | objects reached | Sends the message from the caller to the guests and staff around it, the caller excluded. |
| GetGuestDesire | Arg1: guest id, Arg2: desire or need key (text) | float value (0 for unnamed needs) | **Stability:** `experimental` — reads one pack desire or mod [guest need](guest-needs.md) of the given guest. |
| GetGuestHappiness | Arg1: guest id | float value (0..1) | **Stability:** `experimental` — reads the guest's current happiness. |
| GetGuestOpinion | Arg1: guest id, Arg2: opinion key | float value (0..1) | **Stability:** `experimental` — reads the named opinion (the keys of `ChangeGuestsOpinion`). |
| EndBuildingUse | none | none | **Stability:** `experimental` — ends the active `guest_use_script` on a guest and finishes the visit as usual (payment, opinions, desire satisfaction, exiting the building). |
| EndGuestTakeover | none | none | **Stability:** `experimental` — returns a guest from an active `extend_script` takeover (`arrival`, `idle`, `missed_desire`, `after_visit`, `before_leaving`) to the next extension at that point, then back to the default `GuestLogic` after the last extension. |
| GetObjectParam | Arg1: object id (-1 for the caller), Arg2: mod id (text), Arg3: parameter key (text) | the integer value | **Stability:** `experimental` — reads a mod [object parameter](#object-parameters) of the caller or of any other object. |
| SetObjectParam | Arg1: object id (-1 for the caller), Arg2: mod id (text), Arg3: parameter key (text), Arg4: whole number | none | **Stability:** `experimental` — sets a mod [object parameter](#object-parameters) of the caller; a staff member may also set one of its home building. |
| FollowObject | Arg1: target moving object id, Arg2: follow distance in world units (1 to 1024) | none | **Stability:** `experimental` — follows the target object at the given distance; ends with `MT_MOVEIMHERE` when the target stops (and posts `MT_REACHED_FOLLOW_DISTANCE` on entering range). |
| GroupLeader | none | leader object id, or NO_OBJECT | **Stability:** `experimental` — returns the live leader of the caller's guest group (`NO_OBJECT` for solo guests). |
| GroupSize | none | live member count | **Stability:** `experimental` — returns the number of live members in the caller's guest group (`0` for solo guests). |
| GroupMember | Arg1: 0-based index | member object id, or NO_OBJECT | **Stability:** `experimental` — returns the `Arg1`-th live member of the caller's guest group in join order (`0` is the first leader), or `NO_OBJECT` when out of range or solo. |
| SendToGroup | Arg1: message, Arg2: data, Arg3: flags (optional) | members reached | **Stability:** `experimental` — sends the message from the caller to every other live member of its guest group. |
| PlayEffect | Arg1: sprite (text), Arg2: game minutes | none | **Stability:** `experimental` — a [sprite effect](disasters.md#effects-in-the-world) on the caller. |

### Character work

> **Stability:** `experimental` — These functions and limits may change.

Searches return the nearest eligible object id or `NO_OBJECT`. Distance is measured from the objects' positions, with ties
going to the lowest id. Radius is a whole number from 0 to 16 tiles, measured in a square around the caller. Building range
uses the entrance when present. Single-target jobs require the target to be within one tile and return 1 for work done or 0
when out of range or ineligible. Batch jobs work in ascending object id order and affect up to the requested count (1 to 16).

| Function | Arguments | Answer in Result | What it does |
|---|---|---|---|
| FindNearestIllGuest | Arg1 radius | guest id | Finds a guest with food illness. |
| FindNearestDrunkGuest | Arg1 radius | guest id | Finds a guest with positive drunkenness. |
| FindNearestBrokenBuilding | Arg1 radius | building id | Finds a building that has broken down and is free for repairs. |
| FindNearestLitter | Arg1 radius | scenery id | Finds litter that staff have not claimed. |
| FindNearestOffender | Arg1 radius, at most 6 | guest id | Finds an approachable guest with a current offence whom a security guard is not handling. |
| CureGuest | Arg1 guest id | 0 or 1 | Clears the illness level and flag. |
| SoberGuest | Arg1 guest id, Arg2 reduction above 0 and at most 1 | 0 or 1 | Reduces drunkenness, down to a minimum of zero. |
| CureGuests | Arg1 radius, Arg2 target count | guests treated | Clears food illness for nearby guests. |
| SoberGuests | Arg1 radius, Arg2 target count, Arg3 reduction above 0 and at most 1 | guests treated | Reduces nearby guests' drunkenness. |
| RepairBuilding | Arg1 building id | 0 or 1 | Restores building condition and clears the repair request. |
| CleanDirtyToilet | Arg1 toilet id | 0 or 1 | Cleans a toilet and clears its cleaning request. |
| EmptyBin | Arg1 bin id | 0 or 1 | Empties a bin in working condition and clears its cleaning request. |
| RemoveNearbyLitter | Arg1 radius, Arg2 target count | pieces removed | Removes nearby litter that staff have not claimed. |
| FineGuest | Arg1 guest id | 0 or 1 | Charges the catalog's `MINOR` fine for littering or `SERIOUS` fine for fighting or vandalism, credits resort fines and clears the offence. |

Repairs and cleaning skip targets already claimed by a cleaner or mechanic. Buildings under construction or due for
demolition are also skipped. A fine uses the same eligibility rules as the offender search, and the catalog must define the
fine for that offence. See [world-scripts.md](world-scripts.md#effects-on-the-resort) for resort-wide treatment.

Waiting is not a function: send a message to yourself with `Time`, or use `ChangeState ... Time`. Walking to a fixed point stays `Message MT_MOVE2POINT Me <y> <x>` (world coordinates, such as a guest's `WalkPointY WalkPointX`).

### Limits

| Limit | Value |
|---|---|
| Radius | 0 to 16 tiles |
| Follow distance (`FollowObject`) | 1 to 1024 world units |
| Amount of one PayMoney or ChargeMoney call | above 0, up to 10000 |
| Change of a happiness or desire | -1 to 1 |
| Objects of mod types created a day | 20 (counted among the ones that arrived today and are still in the resort) |
| Objects of one mod type | 40 |
| Counting of `extend_script` types | **Stability:** `experimental` — only the guests a script created count toward both limits, not those that arrived on their own |
| Building use script / guest takeover time limit | 60 seconds of game time |

A mod that needs another function asks for it in an issue; the function comes with a test. The worked example is the busker show in [first-busker.md](../guides/first-busker.md).

## Object parameters

> **Stability:** `experimental` — `object_params`, `set-object-param`, `GetObjectParam`, `SetObjectParam` and `obl.game.object_param` may change before stabilizing, until a real mod (official or ported) uses them.

A world mod can give the objects of its building, staff and guest types named integer parameters: a work mode the player picks, or a counter that
a script keeps for each object and that survives saves. They are declared in `mod.json`:

```json
"object_params": [
  { "object": "building:param_booth", "key": "mode", "min": 0, "max": 2, "default": 0 },
  { "object": "staff:param_worker", "key": "experience", "min": 0, "max": 50, "player": false }
]
```

- `object` is `building:<key>`, `staff:<key>` or `guest:<key>`, the catalog key of the type; `key` is an ID (see the [name rules](mods.md#names))
  and is unique for the type. `min` and `max` are 32-bit integers with `min` at most `max`; `default` (the value of an object that was never
  given one; 0, or the nearest value in range, when left out) lies between them. At most 64 entries.
- `"player": false` makes the parameter script-only: the `set-object-param` command refuses it and only object scripts set it. That gives a
  script the per-object variable it lacks otherwise, since the `Arg` and `Result` registers start at zero in every handler.
- A parameter belongs to the mod that declares it; every access names the mod id and the key.

Ways to change and read a parameter:

- The command `set-object-param object=<id> mod=<mod> key=<key> value=<n>` ([commands.md](../../architecture/commands.md)) is how a UI control
  edits a player parameter. The executor refuses an object that does not exist, a mod that is not an active world mod, an undeclared key
  (or one declared for another type), a script-only parameter and a value outside `min`..`max`; a refused command is recorded in replays like
  any other. A presentation script submits it with `obl.command("set-object-param", {...})` and reads the value with
  `obl.game.object_param(object_id, mod_id, key)` ([scripting.md](scripting.md#world-queries)).
- `GetObjectParam` and `SetObjectParam` ([functions](#generic-functions-for-mod-characters)) read and set a parameter from an object script.
  A script reads any object's value; it sets its own (Arg1 -1) or, for staff, the home building's. A value outside the range stops the game
  naming the script line.

The values are integers only, so replays stay exact. The world keeps only the values that differ from the default: a world with no such
parameter saves, replays and hashes exactly as before, and the saved `world.object_params` list (object, mod, key, value) and the world hash
include an entry only while it is not the default. A parameter goes away with its object. The test mod `l0_object_params`
(`tests/l0_mod_object_params.txt`) has a booth whose income follows a player parameter and a mechanic that raises its script-only `experience`.

## Building use scripts (`guest_use_script`)

> **Stability:** `experimental` — `guest_use_script` and `EndBuildingUse` are experimental and may change before stabilizing.

Set `"guest_use_script": "<stem>"` on a building record (`catalog/buildings/<key>.json`, `obl.building` v2) to run `scripts/object/<stem>.obs` on any guest while they visit that building:

- When the guest arrives at the building's serve point and the building begins serving them, the guest enters the **first `State`** defined in `<stem>.obs` (using states and messages declared in `scripts/object_vocabulary.patch.json`).
- Inside the script, `DestObject` is the building's id. The guest can walk to the building's points (`Message MT_MOVE_INSIDE_BUILDING Me DestObject 0;`, `Message MT_MOVE_DIRECT_2OBJECT Me DestObject 1;`, or `MT_MOVE2POINT`), play animations on its own sprite (`PlayAnimation`) or on a mod sprite attached via `Set AttachedSprite "<sprite>"; Set AttachedAnimation "<anim>";`, and wait via delayed messages.
- Call `Function EndBuildingUse;` when the attraction use finishes. The guest returns to its default `GuestLogic` and receives `MT_SERVED_COMMOD`, which finishes the visit as usual (deducting cash, updating price opinions, satisfying the desire, exiting the building, and freeing the capacity slot for the next queued guest).
- If the active state leaves `MT_UPDATEOPINIONS` unhandled, the engine updates opinions and schedules the next tick.
- **Time limit:** If the script does not call `EndBuildingUse` within **60 seconds** of game time (or if the building is demolished mid-use), the engine automatically ends the use, clears any attached sprite, stops movement, and returns the guest to its default logic so a guest can never get stuck.
- **Saves and hashes:** Active building-use state is saved in `obl.save` (`guest.building_use`) and hashed only while a guest is mid-use; worlds without `guest_use_script` stay byte-identical.

## Extending a guest type (`extend_script` and `script_takeovers`)

> **Stability:** `experimental` — `extend_script`, `script_takeovers`, and `EndGuestTakeover` are experimental and may change before stabilizing.

To add new behaviors to a guest type without replacing `GuestLogic`, set `"extend_script": "<stem>"` (instead of `"script"`) on a guest type entry in `guests/<set>.json` (`obl.guest_set` v2):

```json
{
  "key": "vip_guest",
  "name": "VIP_GUEST",
  "gender": "m",
  "sprite": "dummy",
  "extend_script": "vip_extra",
  "script_takeovers": {
    "arrival": "STATE_VIP_ARRIVE",
    "idle": "STATE_VIP_IDLE",
    "missed_desire": "STATE_VIP_GRUMBLE",
    "after_visit": "STATE_VIP_REVIEW",
    "before_leaving": "STATE_VIP_FAREWELL"
  }
}
```

- To extend a type by key, merge these fields at `/types[key=<type>]` in `guests/<set>.patch.json`. To extend every type in that set, including types appended by other mods, use `{"op":"extend_guests","path":"/types","value":{"extend_script":"vip_extra"}}`. The value also accepts `script_takeovers`. Within a mod, fields for a specific type take precedence over fields for all types.
- Each mod contributes one extension per guest type. The engine prefers the script file supplied by the contributing mod, then uses the usual pack asset lookup. Extensions run in mod load order.
- On a `GuestLogic` state, all matching extension message handlers run in order. A handler cannot stop later handlers. The built-in handler runs only if no extension handles that message. State entry, update, and exit each use the first extension that supplies that list, falling back to `GuestLogic`.
- `script_takeovers` requires `extend_script`. A replacement `script` and an extension on the same type conflict, as do different replacement scripts assigned by two mods. Startup errors identify the mods involved.
- **Takeover points (`script_takeovers`):** each optional key names a state in `extend_script` that the engine enters at that lifecycle point:
  - `arrival`: entered once when the guest first enters `STATE_GUEST_ENTERING_WORLD`. Calling `Function EndGuestTakeover;` resumes `STATE_GUEST_ENTERING_WORLD`'s default entry. If the takeover leaves the vehicle's `MT_LEAVE_VEHICLE` unhandled, the engine delivers it after that entry.
  - `idle`: entered when the guest is idle in `STATE_GUEST_SEARCH_DESIRE` and about to choose a desire (`MT_DO_NEXT_ACTION`). Calling `Function EndGuestTakeover;` returns to `STATE_GUEST_SEARCH_DESIRE` and runs `SearchDesire`.
  - `missed_desire`: entered when the guest returns to `STATE_GUEST_SEARCH_DESIRE` after a desire was missed (`MissedDesire`). Calling `Function EndGuestTakeover;` resumes `STATE_GUEST_SEARCH_DESIRE`.
  - `after_visit`: entered when the guest completes its building exit state (including visits with a custom `guest_use_script`). Returning resumes the state the guest was about to enter. This can run once per visit.
  - `before_leaving`: entered once before `STATE_GUEST_LEAVING_WORLD` removes the guest. Calling `Function EndGuestTakeover;` resumes `STATE_GUEST_LEAVING_WORLD` so the guest departs and is counted normally.
- When several extensions claim a point, the first runs, then `EndGuestTakeover` passes the guest to the next extension for that point. Each runs in its own script until it ends, and the guest resumes its usual behavior after the last extension. Place `EndGuestTakeover` at the end of its handler.
- **Time limit:** Each takeover has the same **60-second** safety time limit as `guest_use_script`, automatically calling `EndGuestTakeover` if the script never returns.
- If the active state leaves `MT_UPDATEOPINIONS` unhandled, the engine updates opinions and schedules the next tick.
- **Saves and hashes:** The save records the takeover point and the active extension’s mod key under `guest.script_takeover`. Completed one-time takeovers are tracked so they cannot run again after reloading.
