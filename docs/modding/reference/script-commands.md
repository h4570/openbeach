# Presentation script commands

Submit commands with [`obl.command(name, fields)`](scripting.md#api) from a presentation script.

## Commands
The commands a script may send are the GUI's ([commands.md](../../architecture/commands.md#command-set-format-version-1)), with
the same fields and executor checks. Replays record them like any other command.

| Command | Fields | Status of script access |
|---|---|---|
| `set-paused` | `paused` | **Stability:** `stable` |
| `resume-game` |  | **Stability:** `stable` |
| `set-game-speed` | `level` | **Stability:** `stable` |
| `place-building` | `key x y dir` | **Stability:** `stable` |
| `place-scenery` | `key x y dir` | **Stability:** `stable` |
| `paint-surface` | `key x y` | **Stability:** `stable` |
| `dozer` | `x y` | **Stability:** `experimental` |
| `demolish` | `building` | **Stability:** `experimental` |
| `hire-staff` | `profession`, optional `home` | **Stability:** `experimental` |
| `dismiss-staff` | `staff` | **Stability:** `experimental` |
| `set-staff-wage` | `staff wage` | **Stability:** `experimental` |
| `copy-staff-wage` | `staff wage` | **Stability:** `experimental` |
| `set-staff-shift` | `staff start end` | **Stability:** `experimental` |
| `send-staff` | `staff x y z` | **Stability:** `experimental` |
| `send-staff-to` | `staff target` | **Stability:** `experimental` |
| `set-cleaner-toilets` | `staff value` | **Stability:** `experimental` |
| `set-cleaner-bins` | `staff value` | **Stability:** `experimental` |
| `set-cleaner-litter` | `staff value` | **Stability:** `experimental` |
| `set-mechanic-repair` | `staff value` | **Stability:** `experimental` |
| `set-mechanic-vandals` | `staff value` | **Stability:** `experimental` |
| `set-mechanic-water` | `staff value` | **Stability:** `experimental` |
| `set-rep-guest-time` | `staff value` | **Stability:** `experimental` |
| `set-security-harshness` | `staff value` | **Stability:** `experimental` |
| `set-building-open` | `building open` | **Stability:** `experimental` |
| `call-repair` | `building` | **Stability:** `experimental` |
| `call-cleaner` | `building` | **Stability:** `experimental` |
| `set-price` | `building slot price` | **Stability:** `experimental` |
| `set-event-price` | `building slot price` | **Stability:** `experimental` |
| `set-beer` | `building key` | **Stability:** `experimental` |
| `set-beer-strength` | `building value` | **Stability:** `experimental` |
| `set-beer-price` | `building price` | **Stability:** `experimental` |
| `set-show` | `building slot key` | **Stability:** `experimental` |
| `set-repair-interval` | `building value` | **Stability:** `experimental` |
| `set-beach-open-policy` | `object value` | **Stability:** `experimental` |
| `mod-action` | optional `object text`, `mod action value` | **Stability:** `experimental` |
| `set-object-param` | `object mod key value` | **Stability:** `experimental` |

`send-staff` takes a world point (`x y z`), while the presentation queries return tiles; `obl.camera.tile_to_world(x, y)`
([scripting.md](scripting.md#camera)) gives the point for a tile, or use `send-staff-to` with the target's id.

Object fields (`building`, `object`, `staff`, `target`, `home`) take object IDs. For `demolish`, `set-beer-strength`, `set-beer-price`, `set-repair-interval`, and the staff preference commands, `object` (and `value` on `set-beer-price`) remain accepted as aliases for compatibility with replay command names. On `set-beach-open-policy`, `building` and `staff` are accepted as aliases for `object`. For a command that requires the building's own
dialog state, the executor checks that the target exists, has a building dialog, has no construction or demolition job and
isn't pending removal. The dialog can stay closed. Command-specific checks still apply.

`hire-staff` takes `"cleaner"`, `"builder"`, `"mechanic"`, `"rep"`, `"lifeguard"`, `"security"` (matching `obl.game.staff()`), or a `"script": "CUSTOM"` staff catalog key (the PascalCase names `Cleaner`, `Builder`, `Mechanic`, `Rep`, `Lifeguard`, and `SecurityGuard` are also accepted). If a mod defines a `"script": "CUSTOM"` staff entry with one of the lowercase keys (`cleaner`, `builder`, `mechanic`, `rep`, `lifeguard`, `security`), passing that lowercase key targets the custom staff instead of translating to the built-in PascalCase name.
With `home`, the ID must name an available home of that profession with a free staff slot. Omitting `home` uses the
staff browser's first eligible home. Debug commands such as `break-object` are unavailable to scripts.

A replay records a script's commands like the GUI's, so it plays back without the mod; playing a replay while a mod that sends
commands is active fails, since during a replay the recording owns the input and the script's commands count as ignored.

Selecting an object, opening a panel and the build tool's preview are not commands: they change no world state, and come as
calls of their own (`obl.gui`).
