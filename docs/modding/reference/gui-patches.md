# GUI patches

A mod can modify `.gui` layouts without copying whole layout files by placing `gui/<layout>.patch.json` in its directory, where `<layout>` is a layout key from `gui/layouts.json` (`main_menu`, `in_game`, `intro`, `game_won`, `reset_menu`).

When no active mod provides a patch for a layout, the engine parses the base `.gui` file directly and leaves layouts, goldens, world hashes and replays unchanged.

See [Mod API and format versions](api-versions.md) for the patch version and the compatibility policy.

## Control IDs

Patches and scripts address controls by string ID:

- **Explicit ID in `.gui`:** append `id=<identifier>` after the control's closing parenthesis, for example:
  ```
  Button(310, 314, 490, 354, l0_menu_start, None, ShowScenSel, None, L0_MENU_TIP_START) id=start_button
  ```
- **Explicit ID in a patch:** set `"id": "<identifier>"` on an `add_control` operation.
- **Derived ID:** controls without an explicit ID receive a deterministic ID of the form `<Scope>.<Kind>.<Key>` (for example `MainMenu.Button.ShowScenSel`, `MainMenu.TGA.l0_welcome.tga`, `MainItem.Variable.PlayerMoney$`).
  - `Button`: left action (if not `None`), else right action, else text key, else graphic.
  - `CheckBox`: variable name.
  - `Text`, `Variable`, `TextField`, `VariableImage`, `Slider`, `ComboBox`, `Image`, `TGA`, `ListBox`, `RadioGroup`, `Table`: key/name argument.
  - `Icon`: `<name>.<frame>`.
  - `Bar`, `ImageList`, `NumberAdjust`: key/list argument.
  - `RadioButton`: integer value.
- Existing controls that share a derived ID remain in the layout. A patch that references that ID reports it as ambiguous.
  Explicit IDs and IDs introduced by a patch must be unique.
- `TickerText` only sets the news strip and creates no control: patch operations can move or hide it, scripts cannot reach it.

## Slots

Slots are named rectangular regions that lay out added controls automatically in mod load order so mods do not fight over coordinates.

- **In `.gui`:** `Slot(name, x0, y0, x1, y1, direction[, spacing])` inside a `DialogItem`, `MainItem`, or `MainItem640`. `direction` is `column` (default) or `row`; `spacing` is the gap in pixels between items (default `0`).
- **In a patch:** use the `add_slot` operation to declare a slot on a base-pack dialog whose `.gui` file cannot be edited directly.
- Each control added into a slot keeps its own width and height (falling back to the slot's dimension when 0) and is placed at the next position along `direction` in load order.

## Anchors

Anchors adapt dialogs and controls from the 800x600 reference space to wider screens (such as 16:9) without shipping a second layout file. Dialog anchors resolve against the screen size; child control anchors resolve against their parent dialog's resolved size.

Supported anchor names:

| Anchor | Horizontal | Vertical |
|---|---|---|
| `left`, `top`, `top_left` | Keep left coordinate | Keep top coordinate |
| `right`, `top_right` | Keep right margin | Keep top coordinate |
| `bottom`, `bottom_left` | Keep left coordinate | Keep bottom margin |
| `bottom_right` | Keep right margin | Keep bottom margin |
| `center`, `centre` | Center horizontally | Center vertically |
| `center_x`, `centre_x` | Center horizontally | Keep top coordinate |
| `center_y`, `centre_y` | Keep left coordinate | Center vertically |
| `stretch` | Stretch preserving margins (or full width) | Stretch preserving margins (or full height) |
| `stretch_x` | Stretch horizontally | Keep top coordinate |
| `stretch_y` | Keep left coordinate | Stretch vertically |

Anchors do not move the in-game bottom panel (`MainItem`, `MainItem640`) as a whole. **Stability:** `experimental` — a presentation
script lays it out at a chosen width, centres, slides or hides it with `obl.gui.set_bar_width`, `obl.gui.set_bar_offset` and
`obl.gui.set_bar_visible` ([scripting.md](scripting.md#bottom-bar)); patches keep editing its controls.

The bottom panel is drawn onto a surface of its own height. What a control draws onto that surface outside it is cut off,
so a `MainItem` control placed above the panel may show only in part or not at all, while it still takes clicks. Keep the
panel's controls inside it and put anything above it in a dialog.

## Patch file format

```json
{
  "format": "obl.gui_patch",
  "version": 1,
  "ops": [
    { "op": "set_anchor", "dialog": "MainMenu", "anchor": "stretch" },
    { "op": "add_slot", "dialog": "MainMenu", "slot": "mod_buttons",
      "bounds": [20, 534, 200, 574], "direction": "row", "spacing": 8 },
    { "op": "add_control", "dialog": "MainMenu", "slot": "mod_buttons", "id": "my_btn",
      "control": "Button(0, 0, 180, 40, l0_menu_start, None, Mod:my_mod.open, None, MY_TIP)" },
    { "op": "hide_control", "id": "MainMenu.Button.ExtrasMenu" },
    { "op": "move_control", "id": "MainMenu.Button.ShowScenSel", "x": 310, "y": 280 },
    { "op": "add_dialog",
      "dialog": "DialogItem MyDialog(0, 0, 400, 300, l0_play_panel, 99, 1) { Button(150, 240, 250, 264, l0_play_button, CLOSE, ExitDialog, None) }",
      "anchor": "center" }
  ]
}
```

### Operations

Patches from active mods apply in load order after the base layout:

- **`add_dialog`**: parses `dialog` (a `DialogItem ... { ... }` block) and appends it to the layout. Optional `anchor`. Fails if a dialog with that name already exists.
- **`add_slot`**: declares a named `slot` on `dialog` with `bounds: [x0, y0, x1, y1]`, optional `direction` (`"column"` or `"row"`, default `"column"`), and optional `spacing` (default `0`).
- **`add_control`**: adds `control` (one `.gui` control statement) to `dialog`. Optional `slot` (lays out in slot order) or `at` (`"front"` default, or `"back"` to draw behind existing controls); optional `id` and `anchor`.
- **`hide_control`**: hides the control with `id`.
- **`move_control`**: moves the control with `id` using `x`/`y` (keeps size), `dx`/`dy` (relative offset), or `bounds: [x0, y0, x1, y1]`. If two patches move the same control, the later mod wins.
- **`set_anchor`**: sets `anchor` on either `dialog` or control `id`.

## Mod button actions and runtime control

In a scenario's compact `progress_dialog`, use `VariableImage(..., OBJ_MARK_<n>, <tooltip>)` to draw the status of
`ScenarioObj<n>` at the control's position. It refreshes when the status changes. The four status slots (0–3)
can also hold milestones that do not have an entry in the full Objectives dialog. That dialog uses `OBJ_ICON_<n>`,
which includes the localized caption offset and only draws entries listed in the scenario's `objectives`.

- A `Button` may use `Mod:<mod_id>.<event>` as its left or right action in place of a built-in engine action. The patch loader verifies that `<mod_id>` is active; clicking the button dispatches the event through `obl::gui_patch_runtime` (where presentation scripts register their handler).
- **Stability:** `experimental` — a `Button` may use `ModWorld:<mod_id>.<action>=<value>` instead: clicking it submits the `mod-action` command of a
  world mod directly, with no script, and the mod's world scripts hear `OnEvent ModAction <action>`
  ([world-scripts.md](world-scripts.md#player-actions-mod-action)). `<value>` is a 32-bit integer; the loader refuses a malformed
  action or a mod that is not active, and the executor checks the declared range when the command runs. A world script can open a dialog added by `add_dialog` with
  `ShowMenu`, so its buttons can all answer with `ModWorld:` actions.
- A `Button` may use `HireStaff:<staff_key>` to submit a `hire-staff` command for a custom staff catalog key. In an eligible
  building's dialog it uses that building. From a toolbar it uses the first available building that offers the staff key.
- `obl::gui_patch_runtime` (`src/game/ui/gui_patch_runtime.h`) also exposes `FindControl`, `SetControlVisible`, `MoveControl`, `ShowDialog`, `HideDialog`, and `MoveDialog` by string ID for script bindings.
- Any error stops layout loading with a message naming the mod, the patch file, the operation index/name, and the reason (unknown dialog, slot, or ID; duplicate dialog or ID; invalid anchor; or an action referencing an inactive mod).

### Mod values in a Variable control
> **Stability:** `experimental` — the `ModVar:` and `ModValue:` keys of a `Variable` control are experimental and may change before stabilizing.

A `Variable` control's key may read a mod's value instead of an engine variable:

- `ModVar:<mod id>.<name>` shows the world mod's shared `ModVar.<mod id>.<name>` number
  ([world-scripts.md](world-scripts.md#named-and-shared-mod-variables)), read-only. An unset variable reads as `0`; outside a
  world the field is empty.
- `ModValue:<mod id>.<name>` shows the number or text a presentation script of that mod set with
  `obl.gui.set_value(name, value)` ([scripting.md](scripting.md#gui)). The field is empty until the script sets it and after
  `obl.gui.set_value(name, nil)`. The value is not saved.

```json
{ "op": "add_control", "dialog": "MyDialog", "id": "score_value",
  "control": "Variable(20, 30, 340, 52, ModVar:my_mod.score, 0, 16777215, 0)" }
```

The mod must be active; the patch loader refuses a key naming another mod. See the [name rules](mods.md#names) for each segment and length limits.
The dialog draws the value with the control's `font` and `color`,
under later dialogs and the cursor like every other control. Reading a value changes no simulation state, so saves, replays,
world hashes and goldens stay as they are without an active mod.

### Text field
> **Stability:** `experimental` — the `TextField` control is experimental and may change before stabilizing.

A patch may add a single-line text field that edits one of the mod's presentation values:

```json
{ "op": "add_control", "dialog": "MyDialog", "id": "name_field",
  "control": "TextField(20, 60, 300, 84, ModValue:my_mod.name, 0, 0)" }
```

- The key is always `ModValue:<mod>.<name>` of an active mod; the patch loader refuses another prefix or a mod that is not active,
  and the variable name's 32-byte limit applies (127 bytes for the full key).
- The field draws its own frame and text with the control's `font` and `color`, like the rest of the dialog under later dialogs and
  the cursor. The text uses the pack's fonts and code page, so a character the active font cannot show becomes `?`.
- Click or tap the field to focus it. Typed text edits the value as it is entered; `Backspace`, `Delete`, `Left`, `Right`, `Home`
  and `End` move or delete. `Enter` confirms, and `Escape` puts back the text the field had when it was focused. A click elsewhere
  leaves the text as it is.
- A presentation script reads the current text with `obl.gui.value(name)` and may set or clear it with
  `obl.gui.set_value(name, value)` ([scripting.md](scripting.md#gui)). On `Enter`, the mod's `on_input` receives a `"text"` event with
  the value `name` and the entered `text`, so a later command can take it (for example a building name, #386).
- While the player edits, the value is at most 128 UTF-8 bytes. A longer value a script set is still shown; editing stops at the
  bound.
- This is presentation only. The text is not saved, enters no world hash and no replay, and reading or editing it changes no
  simulation state.

A world mod can pass confirmed text to an [experimental world action](world-scripts.md#instance-look-and-name).
Read the selected building when the field confirms, then submit its concrete id with the text.

```lua
function on_input(event)
  if event.kind == "text" and event.phase == "confirm" and event.name == "name" then
    local building = obl.game.selected()
    if building and building.kind == "building" then
      obl.command("mod-action", {mod = "my_mod", action = "rename", object = building.id, value = 0, text = event.text})
    end
  end
end
```

## Tests

- Unit tests: `gui_patch_test` (`tests/unit/gui_patch_test.cpp`) covers every operation, slot ordering across two mods, 4:3 and 16:9 anchors, every error condition, deterministic ID derivation and collision refusal on all L0 layouts, and byte-identical pass-through when no patches are active.
- Game test: `tests/l0_mod_gui_patch.txt` loads test mods `tests/mods/l0_gui_patch` and `tests/mods/l0_gui_patch_second`, opens the patched main menu, clicks a mod-added button that fires `Mod:l0_gui_patch.ping`, and verifies the dispatch. `tests/l0_mod_gui_bar.txt` centres, hides and slides the bottom bar from a script, and `tests/l0_mod_gui_bar_width.txt` lays out a right-anchored bottom bar at 800 pixels wide and centres it. `tests/l0_mod_loan_gui.txt` clicks `ModWorld:` buttons of the mod `tests/mods/l0_loan` (see world-scripts.md). `tests/l0_mod_text_field.txt` focuses a `TextField`, types text, confirms with Enter and reads it back in the mod's presentation script.
