# Presentation scripts

A mod may ship Lua scripts that change how the game looks or reacts to input: `scripts/presentation/*.lua`. They run outside
the simulation, in a sandbox, and reach the world only through game commands, so a replay never needs the mod that produced
them. Engine overview: [mods/index.md](../../architecture/mods/index.md). Code: `src/game/mods/script_runtime*.cpp` (the runtime and
its per-domain bindings), `src/game/mods/presentation_scripts.cpp` (frames, input, commands and the overlay of the game).

API version 1 has a **stable** core surface (callbacks, `obl.overlay` core drawing, `obl.game` queries, `obl.game_store`, `obl.screen`, `obl.camera`, `obl.gui.select`/`bar_bounds`, `obl.settings.get`, `obl.stats`); other APIs remain `experimental`. See [Mod API and format versions](api-versions.md) for the compatibility policy
that applies as interfaces become stable.

## Files and manifest
```json
{
  "format": "obl.mod", "version": 1, "id": "fps_counter", "title": "FPS counter", "mod_version": "1.0.0",
  "packs": ["base", "l0"],
  "scope": "presentation",
  "api": 1,
  "takes_over": ["input.touch"]
}
```
- `api`: the script API version the scripts were written for. A mod with scripts must name it; the game refuses a mod that needs
  a newer version than it has, and the message names the mod and both versions.
- `packs`: a mod that does not depend on content may list several packs instead of one `pack` ([mods.md](mods.md#modjson)).
- `scope`: `"world"` (the default) or `"presentation"`, see "Scope" below. Any mod may ship scripts; a world mod is recorded in
  saves and replays anyway.
- `takes_over`: default behaviors the mod's scripts replace, see "Taking over a default" below. Only a mod with scripts may name
  them.
- The `.lua` files of `scripts/presentation/` (not its subdirectories) load in name order into one Lua state per mod, so they share
  globals. Precompiled chunks are refused.

## Scope

A `"presentation"` mod changes nothing the simulation reads, so saves and replays leave it out. The start-up check refuses a
presentation mod that ships anything but:
- `mod.json` (with `settings`, [mods.md](mods.md#settings), which a world mod may not declare), the files under `scripts/presentation/`, documents at the top (`README.md`, `LICENSE`, `*.txt`);
- `images/screens/<name>_wide.json`: the placement of a wide backdrop ([screen-backdrops.md](screen-backdrops.md));
- experimental [HD sprite texture overrides](hd-assets.md#presentation-mods-and-world-hashes) under `sprites/`;
- `overlay/<name>.png`: images for `obl.overlay.image`. No pack has an `overlay/` directory, so they shadow nothing;
- `images/screens/<name>.png`: a menu or screen picture the UI draws in place of the pack's. Only the UI draws it, so it may
  replace the pack's picture; a PNG one level down, as a recipe's output may be;
- text patches `text/<lang>.patch.json` that only add keys: feedback messages keep their formatted text in the world, so a
  changed value of an existing key would make replays depend on the mod. The text loader refuses such a patch;
- `gui/<name>.patch.json`: a GUI layout patch ([gui-patches.md](gui-patches.md)), or a JSON data patch of a presentation file
  ([data-patches.md](data-patches.md), such as `gui/object_browser.patch.json`).

Asset recipes whose output is an overlay or screen picture are on the list too ([recipes.md](recipes.md#scope-rule)). Catalog
records, rules, scenarios, world and object scripts, new sprites, sounds and whole files of the pack are for world mods.

## Lifecycle
The runtime starts with the first game frame after the start-up check. Every function is an optional global of the mod.

| Function | When |
|---|---|
| `on_start()` | once, after every mod's files have loaded, in load order |
| `on_input(event)` | for each input event, right after the input update and before the game reads it; the last mod in load order first, until one consumes it (below) |
| `on_input_observe(event)` | for every input event after `on_input`, consumed or not, the last mod first; it cannot consume |
| `on_frame(dt)` | every game frame after the state's update, in load order; `dt` is the frame's seconds (game tests with `fixed-dt` get that value) |
| `on_setting(id, value)` | after the player changed a setting the mod declares ([Settings](#settings)): once per changed setting, in load order, with the new value |
| `on_action(event)` | when the player clicks a button of a GUI patch whose action is `Mod:<this mod's id>.<event>` ([gui-patches.md](gui-patches.md)), or presses a key of one of the mod's own actions, with the action's id ([actions.md](actions.md)) |
| `on_stop()` | when the game ends, the last mod first; then the per-mod stores are written |

## Input events
`event` holds `kind` and `phase`:

| `kind` | `phase` | Other fields |
|---|---|---|
| `"key"` | `"down"`, `"up"` | `key`: the key's name (`"F5"`, `"LeftShift"`, `"Keypad7"`, and a pad's buttons as `"PadA"`, `"PadStart"`, `"PadLeft"`: the names of `src/core/key_code.h`) |
| `"mouse"` | `"down"`, `"up"` | `button` (`"left"`, `"right"`), `x`, `y` |
| `"pointer"` | `"move"` | `x`, `y`: the mouse moved the game's pointer (once per frame) |
| `"wheel"` | `"move"` | `delta` in notches (positive away from the player), `x`, `y` |
| `"pad"` | `"move"` | `axis` (`"PadLeftX"`, `"PadLeftY"`, `"PadRightX"`, `"PadRightY"`, `"PadL2"`, `"PadR2"`), `value`: sticks run -1..1, triggers 0..1 (released to fully pressed); one event per change |
| `"touch"` | `"down"`, `"move"`, `"up"`, `"cancel"` | `finger` tells the fingers apart, `x`, `y`; `cancel` (focus lost) ends every finger |
| `"text"` | `"confirm"` | `name`: the TextField's value name, `text`: the entered UTF-8 text ([gui-patches.md](gui-patches.md#text-field)); only the owning mod's `on_input` gets it |

Positions are game pixels; `-300, -300` is off the game's image. Touch events come where the game reads fingers itself: the
browser and Android. On a desktop the system turns a touch screen into mouse events. A `"text"` event comes from the mod's own
Text field after the player confirms it with Enter. Only the owning mod's `on_input` gets it, but it is an input event like the
others: `consume` works and `on_input_observe` sees it. Pad buttons and axes are presentation data like every other event: they
never reach the simulation, a save or a replay (`OBL_GAMEPAD=0` turns the engine's pad reading off, see
[input.md](../../architecture/input.md)).

- **Consume:** `event:consume()` in `on_input` stops the event: earlier mods' `on_input` and the game do not see it. A consumed
  key or button press stays hidden from the game until it goes up; a consumed wheel event's notches are taken back; a consumed
  finger `down` keeps that finger from the game's touch gestures (a tap is a click, a drag moves the camera) until it is up.
  Consuming an `up` or a `move` changes nothing for the game.
- **Order:** two mods consuming the same kind of event cooperate: the later in load order gets first pick. A mod that took over
  the event's area gets the event first.
- **Observe:** `on_input_observe(event)` sees every event with `consumed_by` (the id of the mod that consumed it, or `nil`), for a
  frame counter or "the last input was touch". Calling `consume` there is an error.
- Inputs scripts make up (`obl.input`) reach the game, not the scripts.

## Taking over a default
`takes_over` in `mod.json` names default behaviors the mod replaces. While the mod runs, the game skips that default and the mod
does its work with the calls below.

| Name | The default it replaces |
|---|---|
| `input.touch` | the touch gestures: a tap is a left click, a held finger a held button, a drag moves the camera, two fingers scroll or right-click. The mod gets every touch event first and turns fingers into `obl.input` clicks and `obl.camera` moves |
| `input.mouse_drag` | the camera drag with the right button held (the right click itself still reaches the game); the mod gets mouse and pointer events first |
| `camera.edge_scroll` | the camera scrolling while the cursor touches the screen edge |
| `input.pad` | the pad's defaults: the left stick moves the cursor, A or L1 is the left button, B or R1 the right one, the D-pad is the arrow keys that scroll the map. The mod gets the pad's keys and axis events first and replaces them with `obl.input` clicks and `obl.camera` moves (the `Pad*` keys still reach it; it consumes the ones it handles) |
| `action.<name>` | an engine action such as `action.game.pause`: the engine ignores its keys ([actions.md](actions.md)) |

- **Safety net:** when the mod fails, runs out of its budget or stops, the default comes back at once, so a broken mod cannot
  leave a phone without touch. The log says `presentation scripts: "input.touch" is the engine's again (mod "<id>" stopped)`.
- **Conflicts:** two mods taking over one default: the later in load order wins; the start-up log names both
  (`mod takes_over: "input.touch" is taken over by "a", "b"; "b" wins (later in load order)`). If the winner stops, the other
  takes over.
## Errors
A script error, an error while loading a file, a used-up budget or the memory cap switches off that mod: the game logs
`presentation scripts: mod "<id>" is switched off: <file>:<line>: <message>` and keeps running with the other mods. The mod's
`on_stop` is not called; its per-mod store is still written.

## Sandbox
- Libraries: `base`, `coroutine`, `math`, `string`, `table`, `utf8`. The interpreter is built without `io`, `os`, `package`
  (`require`) and `debug`, and the sandbox removes `load`, `loadfile`, `dofile`, `collectgarbage`, `string.dump` and
  `math.randomseed`. `math.random` starts from a fixed seed. `print` writes to the game log with the mod's id.
- No file, network, process or clock access beyond the API below.
- **Instruction budget:** each call into a mod (a lifecycle function, or running one file at load) may run 10 million Lua VM
  instructions. Once they are used up every further instruction fails, also one after a `pcall` that caught the error.
- **Memory cap:** 32 MiB per mod.
- A mod logs at most 200 lines per run.

## API
Coordinates are game pixels (numbers, rounded down). Calls that need a world answer `nil` or `false` outside one. A wrong argument is
an error of the script, which switches off the mod like any other error.

| Call | What it does |
|---|---|
| `obl.api` | the API version of the game (a number) |
| `obl.platform` | `"windows"`, `"linux"`, `"macos"`, `"web"` or `"android"` |
| `obl.log(...)` | writes its arguments, separated by spaces, to the game log with the mod's id |
| `obl.command(name, fields)` | submits a game command (below) in its text form's name with a table of fields, e.g. `obl.command("set-game-speed", { level = 2 })`; booleans become `0`/`1`. It runs at the start of the next gameplay tick; outside gameplay the game drops it. A command off the list, an unknown field or a missing required field is an error |
| `obl.settings.get(id)` | the player's value of a setting the mod declares in `mod.json`, or its default: a boolean, a string or a number ([Settings](#settings)); another id is an error |
| `obl.actions.list()` | every named action, the engine's and the mods' ([actions.md](actions.md#rebinding-from-a-script)), as a list of tables: `name` (`"game.pause"`, `"<mod>.<id>"`), `label`, `mod` (empty for an engine action), `held` (acts while its key is down), `keys` and `defaults` (lists of key names: what acts now, and what would with no `[Keys]` line) |
| `obl.actions.bind(name, keys)` | the player's `[Keys]` binding of an action in `openbeach.ini`: `keys` is a key name, a list of names, `"none"` or `"default"`; answers `true`, or `false` and the reason (unknown action or key, a key another action holds). Presentation only |
| `obl.music.current()` | the current `{track, playing, mode}`; `track` is a playlist filename and `mode` is `"auto"`, `"day"` or `"night"`. Returns `nil` without audio or a playlist. **Stability:** `experimental` |
| `obl.music.tracks()` | the playlist as `{name, mode}` entries; `name` is a filename and `mode` is `"day"` or `"night"`. **Stability:** `experimental` |
| `obl.music.next()` | advances to the next track. **Stability:** `experimental` |
| `obl.music.previous()` | goes to the previous track. **Stability:** `experimental` |
| `obl.music.play(name)` | plays the playlist track with this filename and returns `true`, or `false` if audio is unavailable, the playlist lacks the track, or more than one track has that name; a non-string or empty name is a script error. **Stability:** `experimental` |
| `obl.music.set_mode(mode)` | selects `"auto"` (follow the game clock), `"day"` or `"night"`. **Stability:** `experimental` |
| `obl.sound.play(name)` | plays one shot of the sound `name`: the file under `sounds/` without `.wav`, such as `"beep"`. An unrecognized name is a script error. **Stability:** `experimental` |
| `obl.store.get(key)` | the value stored under `key`, or `nil` |
| `obl.store.set(key, value)` | stores a boolean, number or string under `key` (1 to 256 bytes); `nil` removes it |
| `obl.game_store.get(key)` | the value stored under `key` for the current game, or `nil`. **Stability:** `experimental` |
| `obl.game_store.set(key, value)` | stores a boolean, number or string under `key` (1 to 256 bytes) for the current game; `nil` removes it. Answers `true`, or `false` outside a world, where there is no game store. **Stability:** `experimental` |

**Stability:** `experimental` — `obl.music` and `obl.sound` control presentation audio only. They do not change the world, saves, replays or world
hashes. With no playlist, `tracks()` is an empty list and playback calls do nothing; `current()` is `nil` when audio or the playlist is
unavailable. `obl.sound.play` takes a sample of the pack or of an active mod's own `sounds/` files, with the same layer order as the
rest of the pack data. With no audio device it does nothing, but the name is still checked.

### Input
| Call | What it does |
|---|---|
| `obl.input.click(x, y, button)` | a click at `(x, y)`: the game sees the press in this update and the release in the next. `button` is `"left"` (the default) or `"right"` |
| `obl.input.press(x, y, button)` | the button goes down at `(x, y)` and stays down (a long press, a drag) |
| `obl.input.release(x, y, button)` | the button goes up at `(x, y)` |
| `obl.input.move(x, y)` | the game's pointer is at `(x, y)` until the mouse moves or `obl.input.move()` gives it back |
| `obl.input.key_down(key)` | presses the named key and holds it for this mod |
| `obl.input.key_up(key)` | releases this mod's hold on the named key |
| `obl.input.key_press(key)` | taps the named key for one update, leaving any existing hold in place |
| `obl.input.last_pointer()` | `"mouse"` or `"touch"`: what moved the pointer last; `nil` before any |

A made-up input called in `on_input` reaches the game in the same update; one called in `on_frame` in the next. A click or press
also holds the pointer where it happened, so the game reads the release there.

The three key calls are **Stability:** `experimental`. Key names match the [binding names](actions.md) and ignore ASCII case, for example `"Space"`, `"Escape"` and `"Left"`.
An unknown name is a script error. Synthesized keys follow the current engine bindings and action takeovers, and any
game commands they produce are recorded like commands from physical input. They go directly to the game, so script
input callbacks and mod keybinding callbacks do not fire for them. Holds are released when the holding mod stops.

### Camera
| Call | What it does |
|---|---|
| `obl.camera.position()` | the camera's top-left corner in map pixels, `x, y`; `nil` outside a world |
| `obl.camera.set_position(x, y)` | moves the camera there, clamped to the map as the game clamps it; `false` outside a world |
| `obl.camera.pan(dx, dy)` | moves the camera by `(dx, dy)` map pixels |
| `obl.camera.zoom()` | the zoom as a scale: `2` (in), `1`, `0.5` (out) |
| `obl.camera.set_zoom(scale)` | the nearest of the game's three zoom levels; it applies in the next frame, keeping the view's centre |
| `obl.camera.tile_to_screen(x, y)` | where the centre of the tile `(x, y)` is in the game's image, `x, y` in pixels, at the tile's terrain height and the camera's zoom; `nil` outside a world or off the map. The point may be off the screen |
| `obl.camera.screen_to_tile(x, y)` | the tile under the point `(x, y)` of the image, `x, y`; `nil` outside a world or off the map. It ignores the GUI: a dialog over the point does not matter |
| `obl.camera.tile_to_world(x, y)` | the centre of the tile `(x, y)` in world coordinates, `x, y, z`; `nil` outside a world or off the map. Use it for a command that takes a world point, such as `send-staff` |
| `obl.camera.object_to_screen(id)` | where the object with that id stands in the image (a building: the origin of its footprint), `x, y`; `nil` when the id is invalid, gone, off the screen or outside a world |

The three projection calls are **Stability:** `experimental` like the rest of the API. They use the camera the game draws with, which follows
`obl.camera.set_position` and `obl.camera.set_zoom` in the next frame, and they hold at every zoom level and aspect.

### GUI
GUI state that is not a game command: nothing here reaches the simulation or a replay.

| Call | What it does |
|---|---|
| `obl.gui.show(id)` | shows the control with that id ([gui-patches.md](gui-patches.md)); `false` when there is none |
| `obl.gui.hide(id)` | hides it |
| `obl.gui.move(id, x, y)` | moves it to `(x, y)` in its dialog |
| `obl.gui.open(dialog)` | opens the dialog (a panel) by name |
| `obl.gui.close(dialog)` | closes it |
| `obl.gui.move_dialog(dialog, x, y)` | moves the dialog |
| `obl.gui.select(id)` | selects the object with that id as the player's click does, opening its info dialog; `false` when the id is invalid or gone |
| `obl.gui.place(kind, key)` | the build tool for the catalog key, `kind` `"building"` or `"scenery"`: the preview follows the cursor, and the player's click places it (a game command) |
| `obl.gui.cancel()` | leaves the build tool |
| `obl.gui.set_value(name, value)` | sets a presentation value (see the variable [name rules](mods.md#names)) for this mod's `ModValue:<mod>.<name>` [Variable controls](gui-patches.md#mod-values-in-a-variable-control) and [Text fields](gui-patches.md#text-field); `value` is a number or a string, `nil` clears it. The value is not saved. **Stability:** `experimental` |
| `obl.gui.value(name)` | reads that value as a string (the text of a [Text field](gui-patches.md#text-field)), or `nil` when it has not been set. **Stability:** `experimental` |
| `obl.gui.placement()` | reads the current placement preview, or `nil` when the tool is inactive. Returns a table with `kind` (`"building"`, `"scenery"`, `"pavement"` or `"grass"`), catalog `key`, and the preview's zero-based `direction` for buildings and scenery. **Stability:** `experimental` |
| `obl.gui.nearest_control(x, y, max_radius)` | reads the nearest visible interactive control within `max_radius` pixels, or `nil`. Returns `{name, kind, x, y, w, h}`, where `kind` is `"button"`, `"checkbox"`, `"radio"`, `"slider"` or `"tab"`. **Stability:** `experimental` |
| `obl.gui.front_dialog()` | reads the front visible dialog, or `nil` when none is open. Returns `{name, x, y, w, h}`. **Stability:** `experimental` |
| `obl.gui.set_bar_offset(dx, dy)` | draws the [bottom bar](#bottom-bar) `(dx, dy)` pixels from its layout position; `(0, 0)` puts it back. **Stability:** `experimental` |
| `obl.gui.set_bar_visible(visible)` | `false` hides the bottom bar, `true` shows it. **Stability:** `experimental` |
| `obl.gui.set_bar_width(width)` | lays out the [bottom bar](#bottom-bar)'s anchors as if the screen were `width` pixels wide (clamped to the screen width); `0` or `nil` restores the screen width. **Stability:** `experimental` |
| `obl.gui.bar_bounds()` | reads the bottom bar, or `nil` when the game shows none (outside a world, in the camera view). Returns `{name, x, y, w, h, visible}`. **Stability:** `stable` |

Both queries are read-only and use the game pixel coordinates of `obl.input.click`. `nearest_control` reports the
inclusive hit-box size (`x1 - x0 + 1`, so `x..x + w - 1` are the hit pixels), whereas `front_dialog` and `bar_bounds`
report the layout rectangle size (`x1 - x0`). The control query measures
straight-line distance to the nearest on-screen pixel of a control's hit rectangle, excluding the hit rectangles of
dialogs in front. A radius of zero requires a point inside the rectangle. Sprite transparency can still affect
individual clicks. A control's `name` is its layout ID when available, with the live widget's numeric ID as a string
otherwise. The dialog query includes the current position of a moving dialog.

#### Bottom bar
****Stability:** `experimental`.** The four bar calls lay out, move or hide the in-game bottom panel (`MainItem`, or `MainItem640` at 640 pixels of
width) with its controls and the message ticker. The radar, the progress panel and dialogs stay where they are.

- `set_bar_width(width)` re-runs the bar's layout anchors (and GUI patch anchors inside `MainItem` / `MainItem640`) for that
  width instead of the full screen width, so right-anchored controls pull in and stretched fillers shrink. Passing `0` or `nil`
  returns to the screen width. The bar's controls are built anew: what scripts hid, showed or moved there stays so (`move`
  keeps the position it was given), and the current ticker message stays.
- `bar_bounds()` is the rectangle around the bar's shown controls after any width layout. Its position includes the offset, also
  while the bar is hidden; `visible` is what `set_bar_visible` set.
- Input follows the picture: a moved or narrowed bar takes clicks where it is drawn. Where it is not, and everywhere while it is
  hidden or off the screen, clicks reach the map. `nearest_control` agrees.
- While the bar has a width override, an offset or is hidden, the map is drawn down to the bottom of the screen and the camera
  stops at the map's edge as if there were no bar.
- The game gets the bar back (width, offset and visibility) when the mod that last set it stops. The settings outlast a GUI
  reload and a resolution change, so a mod that centres the bar computes the offset again when `obl.screen.size()` changes.

```lua
function on_frame()
  local bar = obl.gui.bar_bounds()
  if not bar then return end
  local width = obl.screen.size()
  obl.gui.set_bar_width(800)
  bar = obl.gui.bar_bounds()
  obl.gui.set_bar_offset(math.max(0, (width - bar.w) // 2), 0)
end
```

### Overlay
Drawn over the finished frame, after the GUI and the cursor, and never read by the game. Call these in `on_frame`: the overlay of
a frame is what that frame's scripts drew. Colors are `0xAARRGGBB`; an alpha below `0xFF` blends. A mod may make 4096 drawing calls
per frame.

| Call | What it does |
|---|---|
| `obl.overlay.rect(x, y, w, h, color)` | a filled rectangle |
| `obl.overlay.frame(x, y, w, h, color)` | the outline of a rectangle, one pixel wide |
| `obl.overlay.line(x1, y1, x2, y2, color)` | a one-pixel line in the current layer, including both endpoints |
| `obl.overlay.tint(color)` | experimental, a screen-wide color blended over the world before the GUI; always in the world layer |
| `obl.overlay.text(x, y, text, font, color)` | UTF-8 text in a font of the pack (`guifont8`, `guifont8b`: the names under the pack's `fonts/`); `color` defaults to white; a font the pack lacks is an error |
| `obl.overlay.measure(text, font)` | the text's width and height in pixels |
| `obl.overlay.image(x, y, name, w, h)` | a PNG (8-bit RGB or RGBA, at most 1024 pixels a side) from the mod's `overlay/` (see the [name rules](mods.md#names)), at its size or scaled to `w` x `h` |
| `obl.overlay.view(sx, sy, sw, sh, x, y, w, h)` | the frame's region `(sx, sy, sw, sh)`, as it was before the overlay, scaled into `(x, y, w, h)`: a magnifier |
| `obl.overlay.tile(x, y, color)` | the tile `(x, y)` (a map tile, not a pixel) filled with the color: a diamond at the tile's terrain height and the camera's zoom; always in the world layer, nothing off the map. **Stability:** `experimental` |
| `obl.overlay.set_layer(name)` | the layer the following screen-space drawing calls of this frame go to: `"screen"` (the default at the start of every frame) or `"world"`. `tint` and `tile` always draw in the world. **Stability:** `experimental` |

The world layer is drawn after the world and before the GUI, so a marker in it lies under the HUD, the dialogs and the cursor,
while the screen layer stays over everything. Within a layer calls draw in order. With `obl.camera.tile_to_screen` and
`obl.camera.object_to_screen` a script places a heatmap, a label over a building or a marker on a picked tile exactly; the
layer does not move with the camera by itself, so a script draws it again every frame.
The overlay is off in test runs (golden images do not depend on mods) unless the test says `mod-overlay on`.

### Screen and frame
| Call | What it does |
|---|---|
| `obl.screen.size()` | the game's width and height in pixels |
| `obl.screen.aspect()` | width divided by height |
| `obl.screen.safe_area()` | `{left, top, right, bottom}`: how far a phone's notch, rounded corners or system bars reach into the game's image, in game pixels (0 on a desktop) |
| `obl.stats.frame_ms()` | the last frame's time in milliseconds |
| `obl.stats.fps()` | frames per second over the last 30 frames |

### Game state
A copy taken after the simulation's tick: reading it cannot change the simulation.

| Call | What it does |
|---|---|
| `obl.game.in_world()` | whether a world is in settled gameplay, so a command submitted now runs |
| `obl.game.state()` | `{money, day, hour, speed, paused, weather, guests, mood}`, or `nil` outside a world. `speed` is the level 0 to 2; `weather` one of `"heat_wave"`, `"normal"`, `"overcast"`, `"light_rain"`, `"heavy_rain"`, `"thunderstorm"`; `mood` the guests' mean happiness |
| `obl.game.buildings()` | a list of `{id, kind, key, x, y, state}`: the buildings with their catalog key, tile and state number |
| `obl.game.selected()` | the selected object as `{id, kind, key, x, y, state}` (`kind`: `"building"`, `"guest"`, `"staff"`, `"scenery"`, `"vehicle"`, `"other"`), or `nil` |
| `obl.game.hovered()` | the object under the cursor, the same way |
| `obl.game.finances()` | today's and yesterday's money, see [World queries](#world-queries) |
| `obl.game.resort()` | the resort's rating, opinions, litter, unhappy leavers, disasters and objectives |
| `obl.game.building(id)` | the state of one building, or `nil` |
| `obl.game.guests(filter)` | a page of guests, see below |
| `obl.game.guest(id)` | one guest, or `nil` |
| `obl.game.staff()` | every staff member |
| `obl.game.sharks()` | active sharks and their swimming bounds |
| `obl.game.litter(filter)` | a page of litter on the ground |
| `obl.game.scenery(filter)` | a page of scenery objects |
| `obl.game.mod_var(mod, name)` | a world mod's shared variable `ModVar.<mod>.<name>`, or `nil` |
| `obl.game.object_param(object_id, mod_id, key)` | a mod's integer parameter of one object, or `nil` |

`script_runtime_test` compares the tables of this section and the linked command reference with what the engine registers.

### World queries
**Stability:** `stable` for `in_world`, `state`, `building`, `buildings`, and `selected` (other `obl.game` functions remain `experimental`). Each call is a copy taken when it is called, after the last tick, from the game's
records without calling into any object: reading cannot change the simulation, so world hashes, saves and replays are the same
with or without a mod that reads. A call builds its answer only when a script asks, so a mod that does not read costs nothing.
Outside a world every call answers `nil`. Whole numbers (ids, counts, hours) are Lua integers, the rest floats; ids are the ids of `obl.game.buildings()`, `selected()` and
`hovered()`.

- `obl.game.finances()` gives `{money, today, yesterday, average_income, average_costs, average_profit, total_fines}`. `today` and
  `yesterday` hold `income`, `costs` and `profit`; `today` also holds `income_by` (`demolition`, `fines`, `accommodation`,
  `attractions`, `retail`) and `costs_by` (`construction`, `scenery`, `wages`, `stock`). The engine keeps the categories only for
  the running day and the totals of the finished one, and its day-by-day history repeats yesterday's value, so there is no history
  beyond `yesterday` and the averages.
- `obl.game.resort()` gives `{rating, guests, gender_counts, opinions, litter, unhappy_leavers, disasters, shortage_beers, objectives}`. `rating` is 0 to 100;
  `opinions` is the guests' mean of each opinion (0 to 1: `beauty`, `crowding` (queues and crowds), `attractiveness`, `price`, `variety`,
  `cleanliness`, `safety`); `unhappy_leavers` holds `today` and `total`; `disasters` lists the running ones (`"sharks"`,
  `"water_contamination"`, `"beer_shortage"`, `"lightning"`, `"strike"`, the key of a [mod kind](disasters.md), or `"other"` for a kind the game does not name); `objectives` is the four objective marks the player sees
  (`true` when done). `gender_counts` holds the current `male` and `female` guest counts. `shortage_beers` lists the distinct
  catalog keys targeted by active beer shortages.
- `obl.game.building(id)` gives `{id, kind, key, x, y, state, open, closed_by_player, closed_for_power, construction, repair_state, repair_interval, broken,
  queue, guests_inside, prices, income_today, costs_today, profit_today, power, staff}`, or `nil` for an id that is no building.
  `kind` is `"building"`, as in `buildings()`; `stats` is present when a world mod set instance stats and holds the stored
  `capacity`, `queue`, `appeal`, `income`, `cost` or `breakdown` value (the raw value `SetBuildingStat` wrote, not the effective
  catalog value).
  `construction` is 0 to 1 (1 once built); `repair_state` is 0 to 3 and `broken` means 3; `queue` is the number of guests waiting;
  `prices` lists the price of each of the building's commodities in the catalog's order; `power` is the catalog's figure, negative
  for a generator. `staff` lists the ids of the staff that serve and look after the building. `repair_interval` is the current
  preventive inspection interval in game hours. Lifeguard posts also have `beach_open` (true when both areas are open) and, once assigned, `swimming_area` (the zero-based paired beach and sea
  area index; absent when unassigned). Buildings selling beer with a selected
  beer also have `beer_key` (its catalog key), `beer_strength` (the building's strength setting) and `beer_price`
  (the building's current sale price).
- `obl.game.guests(filter)` gives a list of guests, never more than 500 a call. `filter` is an optional table: `offset` (guests to
  skip), `limit` (default 100), and `ill`, `drunk`, `leaving`, each of which keeps only the guests with that flag. Guests come in
  the object list's order, with the same fields as `guest(id)` below, so a mod that needs all of them reads pages (`offset = 100`, ...)
  over several frames.
- `obl.game.guest(id)` gives one guest, or `nil`. A guest is `{id, key, gender, name, thoughts, leave_reason, x, y, happiness, desire,
  desire_value, opinions, drunk, ill, leaving, cash}`. `key` is the catalog key, as in every other object query, `name` is the guest's shown name,
  and `gender` is `"m"` or `"f"`.
  `thoughts` lists up to three recent thoughts, newest first, as `{key, text}` using the thought's text-table key and shown text.
  Both texts are UTF-8, whatever code page the language's texts use.
  `leave_reason` is present while a guest is marked to leave: `"holiday_over"`, `"unhappy"`, `"no_bed"`, `"safety"` or `"other"`.
  These three fields are experimental. The reason comes from existing departure flags and recent thoughts, so the query writes no world state.
  `desire` is the strongest of the guest's desires or mod [guest needs](guest-needs.md)
  (the engine's name, such as `"SNACKS"`, or the need's key when strictly stronger than every pack desire; absent
  while none is above zero), `opinions` the seven opinions as in `resort()`, `leaving` set for a guest who goes early.
- `obl.game.staff()` gives a list of `{id, profession, custom, key, name, x, y, home, shift_start, shift_end, wage, happiness, state,
  directed_to, work_area}`: `profession` is `"service"`, `"lifeguard"`, `"mechanic"`, `"rep"`, `"builder"`, `"cleaner"`, `"security"`, or for custom staff the `profession_group` (falling back to `key` or `"custom"`);
  `custom` is `true` for a `"script": "CUSTOM"` staff member and `false` otherwise;
  `home` is the id of the building the member belongs to (absent when none); the shift hours are whole hours (a shift past midnight has
  `shift_start` above `shift_end`); `state` the engine's state number; `directed_to` is the object the player sent the member to (absent
  when none); `work_area` is `{left, top, right, bottom}` in tiles when a cleaner or mechanic has a [work area](script-commands.md#staff-work-areas) (absent
  without one). The engine has no field for what a member is doing beyond `state`.
- `obl.game.sharks()` gives a list of active sharks as `{id, x, y, area}`. `x` and `y` are tile coordinates, and `area` gives
  the shark's swimming rectangle as `{left, top, right, bottom}` in the same tile space.
- `obl.game.litter(filter)` gives litter on the ground as `{id, x, y}`. `obl.game.scenery(filter)` gives other placed scenery
  as `{id, key, x, y, vandalised, full}`. Coordinates are tiles, `key` is the scenery's catalog key, and `full` is true for
  bins at capacity. Both calls take an optional table with integer `offset` (default 0) and `limit` (default 100, capped at 500).
  Pages follow the object list's order after selecting the requested kind of object.
- `obl.game.mod_var(mod, name)` gives the number of `ModVar.<mod>.<name>` that world scripts of the mod `mod` have set, or `nil`
  while none has (a world script reads an unset one as 0). Presentation scripts only read: they cannot set one.
- `obl.game.object_param(object_id, mod_id, key)` (experimental) gives the integer a world mod's `object_params` entry holds for one building,
  staff member or guest: the value last set, or the declared default. It is `nil` when the object does not exist or the mod declares no
  such parameter for the object's type. A custom dialog or overlay shows it, and changes it with
  `obl.command("set-object-param", { object = id, mod = "my_mod", key = "mode", value = 2 })` (the executor refuses a value outside the
  declared range and a script-only parameter). See [object-scripts.md](object-scripts.md#object-parameters).

### Store
`obl.store` is a small key-value store per mod, `<game dir>/mod-data/<id>.json`, kept outside saves and outside the mod's
directory, so updating the mod keeps it. Keys and string values may take 64 KiB per mod. It is written when the game ends or the
mod is switched off. The browser build keeps no mods yet, so neither does it keep stores.

### Game store
**Stability:** `stable`. `obl.game_store` has the same value rules and limits as `obl.store`, but its values belong to the current game:
the game writes them into the save and restores them on load. A new game starts empty, and loading another save replaces them.
It is presentation data: the simulation, replays and world hashes never read it. A save without values writes no section, so
saves without them stay byte-identical. `obl.store` keeps its values across games and stays outside saves.

### Settings
`settings` in `mod.json` ([mods.md](mods.md#settings)) declares toggles, choices and numbers. `obl.settings.get("wide")` gives
a boolean for a toggle, the option's `value` (a string) for a choice, and a number for a number setting (a Lua integer when the
setting's bounds, step and default are whole, so `math.type` is `"integer"`). The values are read when the scripts start, so
`on_start` already sees them. A script only reads them: the player changes them on the mods screen, and `on_setting` follows,
with the new value, for every setting whose value really changed. A script that wants to remember something of its own uses the
store. Settings sit in `openbeach.ini`, never in a save, and the simulation never reads them.

## Commands
See [presentation script commands](script-commands.md) for the fields, executor checks and replay rules.

## Interpreter
Lua 5.4.9 (MIT), fetched by CMake from lua.org with a pinned SHA-256 (`cmake/lua.cmake`, like zlib) and compiled as C++, so a
script error unwinds the engine's frames as an exception, also in the WebAssembly build. Why Lua 5.4 and not Luau:
- Lua is about 30 C files that build with every compiler the game uses (MSVC, GCC, Clang, Emscripten, the Android NDK) without
  a build system of its own; Luau is a larger C++ project with its own CMake tree and compiler, analysis and VM libraries.
- What the sandbox needs is in the stock API: a custom allocator for the memory cap, a count hook for the budget, and leaving
  libraries out at build time. Luau's built-in sandbox and interrupts would save little code.
- The 5.4 line is stable and widely known by modders; 5.4.9 is its latest bug-fix release. Lua 5.5 changes the language
  (global declarations) and is newer than the official mods need.

## Tests
`script_runtime_test` (unit): load order, an error switches off only its mod, the budget stops endless loops, the memory cap,
sandbox escapes (`io`, `os`, `require`, `load`, ...), the command list, the stores, the settings (typed values, a bad value, `on_setting`, the `[Mod.<id>]` section), consume and observe, taking over and the safety
net, GUI actions, the calls of each block against a fake host (including every `obl.music` call and its argument errors), and this page's lists. `input_events_test`: events from the input
update, consumed keys and buttons hidden from the game, made-up clicks, the script's pointer, finger events. `mod_pack_test`: the
scope check, `packs`, the API version, `takes_over`. Game tests on L0 with the test mods of `tests/mods/`:
- `tests/l0_mod_script.txt` (`l0_script`): the script sets the game speed; `tests/replay_l0_mod_script.txt` plays back, without
  the mod, the replay `l0_mod_script.record.txt` recorded with it;
- `tests/l0_mod_music_control.txt` (`l0_music_control`): queries the synthetic L0 playlist, requests track and mode changes, and matches the unmodded world-hash golden;
- `tests/l0_mod_sound_control.txt` (`l0_sound_control`): plays a sound of the L0 pack, checks that an unrecognized name is a script error, and matches the unmodded world-hash golden;
- `tests/l0_mod_game_store.txt` (`l0_game_store`): values of the per-game store survive save and load, a save without them loads empty, a new game starts empty, and the run matches the unmodded world-hash golden;
- `tests/replays/l0_mod_script_commands.record.txt` (`l0_script_commands`): the script calls for repair and hires a cleaner;
  `tests/replay_l0_mod_script_commands.txt` checks the same world hashes with the mod disabled;
- `tests/l0_mod_settings.txt` (`l0_settings`): settings and `on_setting`;
- `tests/l0_mod_script_touch.txt` (`l0_touch`): taking over `input.touch` turns a tap into a right click; the mod fails on purpose
  and a tap is a left click again;
- `tests/l0_mod_pad.txt` (no mod): the injected pad's A clicks a menu button, PadStart pauses after `bind-key`, and the D-pad
  scrolls the map; `tests/l0_mod_pad_takeover.txt` (`l0_pad`): taking over `input.pad` stops those defaults, the mod hears the
  PadA key, the PadLeftX axis and binds game.pause from a PadB press;
- `tests/l0_mod_script_consume.txt` (`l0_consume`): consumed clicks place nothing;
- `tests/l0_mod_script_camera.txt` (`l0_camera`): a script pans and zooms the camera;
- `tests/l0_mod_script_overlay.txt` (`l0_overlay`): the overlay's pixels, and an `expect-shot`;
- `tests/l0_mod_script_overlay_world.txt` (`l0_overlay_world`): a tile marker and a building label in the world layer under the
  HUD, the camera projection calls, at the three zoom levels and on a wide screen, with `expect-shot`s;
- `tests/l0_mod_script_state.txt` (`l0_state`): a mod reading the game state every frame keeps the world hash of the run
  without it;
- `tests/l0_mod_presentation_queries.txt` (`l0_presentation_queries`): a mod reading the resort, buildings, guests, sharks, litter
  and scenery every frame keeps the world hashes of a replay recorded without the mod.
- `tests/l0_mod_guest_details.txt` (`l0_guest_details`): a presentation script reads guest names while matching the L0 world-hash trace;
  `tests/l0_mod_guest_details_thought.txt` (`l0_guest_detail_thought` and `l0_guest_details`): a guest with an arrival script pushes a thought, and the
  script reads the non-ASCII name and thought text as UTF-8.
- `tests/l0_mod_script_world_state.txt` (`l0_state_world`): a mod reading [world queries](#world-queries) every frame keeps
  the world hashes of a replay recorded without it;
- `tests/l0_mod_script_mod_var.txt`: `obl.game.mod_var` reads a variable the world scripts of `l0_world_vars_a` set.
- `tests/l0_mod_object_params.txt` (`l0_object_params`): `obl.game.object_param` and the `set-object-param` command ([object parameters](object-scripts.md#object-parameters)).
