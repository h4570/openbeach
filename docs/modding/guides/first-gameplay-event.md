# A gameplay event mod

This guide builds a mod that lets the player book a beach party from a HUD button and a dialog, keeps the booking in
`ModVar`, and plays the event at the chosen hour with an effect, a notice, labelled money and a `RandomInt` chance.
The worked example is `tests/mods/l0_beach_party/`.

References: [world scripts](../reference/world-scripts.md), [GUI patches](../reference/gui-patches.md), and
[effects in the world](../reference/disasters.md#effects-in-the-world).

## Folder layout

```text
l0_beach_party/
├── mod.json
├── gui/in_game.patch.json
├── scripts/presentation/main.lua
├── scripts/world/party.wsc
└── text/en.patch.json
```

## 1. Manifest (`mod.json`)

The event changes the simulation, so the mod is a world mod. It declares the actions its buttons submit:

```json
{
  "format": "obl.mod",
  "version": 1,
  "id": "l0_beach_party",
  "title": "L0 beach party",
  "author": "Your Name",
  "mod_version": "1.0.0",
  "pack": "l0",
  "scope": "world",
  "api": 1,
  "world_actions": [
    { "id": "open", "min": 0, "max": 0 },
    { "id": "book", "min": 9, "max": 21 }
  ]
}
```

`open` only opens the dialog. `book` carries the chosen hour; the executor refuses a value outside `min`..`max`
([player actions](../reference/world-scripts.md#player-actions-mod-action)).

## 2. HUD button and dialog

`gui/in_game.patch.json` adds one button to the bottom bar and the dialog that `ShowMenu` opens:

```json
{
  "format": "obl.gui_patch",
  "version": 1,
  "ops": [
    { "op": "add_control", "dialog": "MainItem", "id": "party_btn",
      "control": "Button(B8, 70, 108, 46, l0_play_button, PARTY_OPEN, ModWorld:l0_beach_party.open=0, None, PARTY_OPEN_TIP)" },
    { "op": "add_dialog",
      "dialog": "DialogItem PartyDialog(210, 120, 590, 380, l0_play_panel, 0, 1) { Text(12, 12, 360, 32, PARTY_TITLE, 0, 16777215, 0) Text(12, 40, 150, 62, PARTY_BOOKED, 0, 16777215, 0) Variable(150, 40, 360, 62, ModVar:l0_beach_party.hour, 0, 16777215, 0) id=hour_value Variable(12, 70, 360, 92, ModValue:l0_beach_party.status, 0, 16777215, 0) id=status_value Button(12, 110, 112, 134, l0_play_button, PARTY_HOUR_9, ModWorld:l0_beach_party.book=9, None, PARTY_HOUR_9) id=book9_btn Button(12, 145, 112, 169, l0_play_button, PARTY_HOUR_12, ModWorld:l0_beach_party.book=12, None, PARTY_HOUR_12) id=book12_btn Button(12, 180, 112, 204, l0_play_button, PARTY_HOUR_17, ModWorld:l0_beach_party.book=17, None, PARTY_HOUR_17) id=book17_btn Button(260, 210, 360, 234, l0_play_button, L0_PLAY_EXITDIALOG, ExitDialog, None, L0_PLAY_EXITDIALOG) id=party_close_btn }",
      "anchor": "center" }
  ]
}
```

Every button answers with a `ModWorld:` action, so no Lua is needed to submit a choice
([mod button actions](../reference/gui-patches.md#mod-button-actions-and-runtime-control)). The two `Variable`
controls show different values:

- `ModVar:l0_beach_party.hour` reads the saved booking (`0` when there is none).
- `ModValue:l0_beach_party.status` reads a presentation value that the Lua script sets. It is not saved
  ([mod values](../reference/gui-patches.md#mod-values-in-a-variable-control)).

## 3. The presentation value

`scripts/presentation/main.lua` sets the dialog text once and changes it when the player clicks inside the dialog:

```lua
function on_start()
  obl.gui.set_value("status", "Pick an hour")
end

function on_input(e)
  if e.kind == "mouse" and e.phase == "down" then
    local dialog = obl.gui.front_dialog()
    if dialog and dialog.name == "PartyDialog" then
      obl.gui.set_value("status", "Booked")
    end
  end
end
```

The status is presentation only. The booking itself lives in the world script, so it survives a save.

## 4. Keep the booking in `ModVar`

`scripts/world/party.wsc` starts with the usual start-up state and handles the two actions:

```text
State STATE_PARTY
	OnEntry
		Set ModVar.l0_beach_party.hour 0;
		Set ModVar.events 0;
	End
	OnEvent ModAction open
		ShowMenu PartyDialog;
	End
	OnEvent ModAction book
		If ( ModVar.l0_beach_party.hour == 0 )
			Set ModVar.l0_beach_party.hour EventValue;
			Set Arg1 200;
			Set Arg2 "PARTY_COST_BOOKING";
			Function BookCost;
		End
	End
```

The dialog reads `ModVar:l0_beach_party.hour`, which is the shared `ModVar.<modId>.<name>` form, so the script
keeps the booking in `ModVar.l0_beach_party.hour`. Shared variables are saved with the world and restored on load
([named mod variables](../reference/world-scripts.md#named-and-shared-mod-variables)). `0` means "no booking", which is
why the action range starts at `9`. The booking fee goes through `BookCost`, so it appears on the Costs tab. An hour
that has already passed plays at that hour on the next day. `ModVar.events` is a script-local named variable that
counts the events that played and is initialized when the state is entered.

## 5. Play the event at the chosen hour

The same state listens for `HourStarted`; `EventValue` is the current hour
([world events](../reference/world-scripts.md#world-events)):

```text
	OnEvent HourStarted
		If ( ModVar.l0_beach_party.hour > 0 )
			If ( EventValue == ModVar.l0_beach_party.hour )
				Set ModVar.l0_beach_party.hour 0;
				Add ModVar.events 1;
				Set Arg1 "l0_wind_marker";
				Set Arg2 62;
				Set Arg3 62;
				Set Arg4 120;
				Function PlayEffectAt;
				Set Arg1 1500;
				Set Arg2 "PARTY_INCOME_TICKETS";
				Function BookIncome;
				Set Arg1 400;
				Set Arg2 "PARTY_COST_SETUP";
				Function BookCost;
				Set Arg1 2;
				Function RandomInt;
				Set ModVar.roll Result;
				If ( Result == 0 )
					Set ModVar.outcome 1;
					Set Arg1 500;
					Set Arg2 "PARTY_INCOME_BONUS";
					Function BookIncome;
					Set Arg1 "PARTY_NOTIFY_HIT";
					Function NotifyPlayer;
				Else
					Set ModVar.outcome 0;
					Set Arg1 300;
					Set Arg2 "PARTY_COST_WASHOUT";
					Function BookCost;
					Set Arg1 "PARTY_NOTIFY_MISS";
					Function NotifyPlayer;
				End
			End
		End
	End
```

- Clearing `ModVar.l0_beach_party.hour` before the outcome makes the event play once.
- `PlayEffectAt` plays the `l0_wind_marker` sprite at tile `62,62` for 120 game minutes
  ([effects](../reference/disasters.md#effects-in-the-world)).
- The tickets and the setup are booked every time, so the event has a fixed income and cost.
- `RandomInt` with `Arg1 2` draws `0` or `1` from the simulation's random stream and picks a bonus or a washout, so a
  replay repeats the same result. A count below `1` stops the game with the script line
  ([`RandomInt`](../reference/world-scripts.md#effects-on-the-resort)).
- `BookIncome` and `BookCost` use text keys for the lines on the Income and Costs tabs. `NotifyPlayer` adds the outcome
  to the message list ([labelled money](../reference/world-scripts.md#labelled-money-lines)).

## 6. Text

`text/en.patch.json` adds the button, dialog and money keys:

```json
{
  "format": "obl.text_patch",
  "version": 1,
  "entries": {
    "PARTY_OPEN": "Party",
    "PARTY_OPEN_TIP": "Book a beach party",
    "PARTY_TITLE": "Beach party",
    "PARTY_BOOKED": "Booked hour:",
    "PARTY_HOUR_9": "09:00",
    "PARTY_HOUR_12": "12:00",
    "PARTY_HOUR_17": "17:00",
    "PARTY_COST_BOOKING": "Party booking",
    "PARTY_INCOME_TICKETS": "Party tickets",
    "PARTY_COST_SETUP": "Party setup",
    "PARTY_INCOME_BONUS": "Party bonus",
    "PARTY_COST_WASHOUT": "Party washout",
    "PARTY_NOTIFY_HIT": "The beach party was a hit.",
    "PARTY_NOTIFY_MISS": "The beach party was a washout."
  }
}
```

## 7. Test it on L0

`tests/l0_mod_beach_party.txt` activates the mod with `OBL_MODS=l0_beach_party` and checks the whole flow:

- the HUD button submits `open`, the dialog opens, and its `ModVar` and `ModValue` controls show `0` and
  `Pick an hour`;
- the `12:00` button submits `book=12`, the dialog shows `12`, and the fee reaches the Costs tab;
- a save written before noon keeps `ModVar.l0_beach_party.hour`, and the reloaded world still books `12`;
- `set-hour 11.9` followed by `step` raises `HourStarted` at `12`, so the event plays once, with one effect,
  one notice, the fixed ticket and setup lines and the `RandomInt` outcome;
- the next hour does not play the event again.

Run it with:

```powershell
./tools/runtests.ps1 -Filter l0_mod_beach_party
```

Because the event draws from the simulation stream, the test uses `seed 1` and `fixed-dt 0.02` and a replay would
repeat the same outcome.
