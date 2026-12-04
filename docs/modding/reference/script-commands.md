# Presentation script commands

Submit commands with [`obl.command(name, fields)`](scripting.md#api) from a presentation script.

## Commands
The commands a script may send are the GUI's ([commands.md](../../architecture/commands.md#command-set-format-version-1)), with
the same fields and executor checks. Replays record them like any other command.

| Command | Fields | Status of script access |
|---|---|---|
| `set-paused` | `paused` | |
| `resume-game` | | |
| `set-game-speed` | `level` | |
| `place-building` | `key x y dir` | |
| `place-scenery` | `key x y dir` | |
| `paint-surface` | `key x y` | |
| `dozer` | `x y` | Experimental |
| `demolish` | `object` | Experimental |
| `hire-staff` | `profession`, optional `home` | Experimental |
| `dismiss-staff` | `staff` | Experimental |
| `set-staff-wage` | `staff wage` | Experimental |
| `copy-staff-wage` | `staff wage` | Experimental |
| `set-staff-shift` | `staff start end` | Experimental |
| `send-staff` | `staff x y z` | Experimental |
| `send-staff-to` | `staff target` | Experimental |
| `set-cleaner-toilets` | `object value` | Experimental |
| `set-cleaner-bins` | `object value` | Experimental |
| `set-cleaner-litter` | `object value` | Experimental |
| `set-mechanic-repair` | `object value` | Experimental |
| `set-mechanic-vandals` | `object value` | Experimental |
| `set-mechanic-water` | `object value` | Experimental |
| `set-rep-guest-time` | `object value` | Experimental |
| `set-security-harshness` | `object value` | Experimental |
| `set-building-open` | `building open` | Experimental |
| `call-repair` | `building` | Experimental |
| `call-cleaner` | `building` | Experimental |
| `set-price` | `building slot price` | Experimental |
| `set-event-price` | `building slot price` | Experimental |
| `set-beer` | `building key` | Experimental |
| `set-beer-strength` | `object value` | Experimental |
| `set-beer-price` | `object value` | Experimental |
| `set-show` | `building slot key` | Experimental |
| `set-repair-interval` | `object value` | Experimental |
| `set-beach-open-policy` | `object value` | Experimental |
| `mod-action` | optional `object`, `mod action value` | Experimental: a world mod's declared player action; `object` is a live building passed as `EventObjectId` ([world-scripts.md](world-scripts.md#player-actions-mod-action)) |
| `set-object-param` | `object mod key value` | Experimental: a mod's declared integer parameter of one building, staff member or guest ([object-scripts.md](object-scripts.md#object-parameters)) |

Object fields (`building`, `object`, `staff`, `target`, `home`) take object IDs. For a command that requires the building's own
dialog state, the executor checks that the target exists, has a building dialog, has no construction or demolition job and
isn't pending removal. The dialog can stay closed. Command-specific checks still apply.

`hire-staff` takes one of `Cleaner`, `Builder`, `Mechanic`, `Rep`, `Lifeguard`, `SecurityGuard`, or a `"script": "CUSTOM"` staff catalog key.
With `home`, the ID must name an available home of that profession with a free staff slot. Omitting `home` uses the
staff browser's first eligible home. Debug commands such as `break-object` are unavailable to scripts.

A replay records a script's commands like the GUI's, so it plays back without the mod; playing a replay while a mod that sends
commands is active fails, since during a replay the recording owns the input and the script's commands count as ignored.

Selecting an object, opening a panel and the build tool's preview are not commands: they change no world state, and come as
calls of their own (`obl.gui`).
