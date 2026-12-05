# Mod API and format versions

Use the version already carried by each file or manifest. A mod that uses an addition from a newer release should set
[`engine_min`](mods.md#modjson) to that release. Use `mod_version` to version releases of the mod itself.

| Surface | Version marker | Compatibility contract |
|---|---|---|
| [Presentation Lua](scripting.md) | `"api": 1` in `mod.json` | Functions, callbacks, arguments and results, including the behavior scripts rely on. |
| [World scripts](world-scripts.md) | `#obl-script 1 world` | Grammar, commands, arguments, results and event payloads. |
| [Object scripts](object-scripts.md) | `#obl-script 1 object` | Grammar, commands, functions, arguments, results and message payloads. |
| [GUI patches](gui-patches.md) | `"version": 1` in `obl.gui_patch` | Operations, control IDs, fields and patch behavior. |
| [Manifest, data and catalog formats](formats.md#format-versions) | Each format's `version` | Fields, defaults, identifier rules and how the reader applies the data. |

Today, any mod that ships Lua must declare `"api": 1`. A mod without Lua may omit `api`. An unsupported newer Lua API
keeps the mod inactive, with a diagnostic that names the requested and supported versions. API 1 is the first Lua API,
including the [settings](mods.md#settings) and [named actions](actions.md) available to scripts.

## Changes to stable interfaces

Starting with 1.18.0, a breaking change to a stable interface requires a new version of its marker and a major OpenBeach
release. Removing or renaming an operation, reordering arguments, changing a default, result or event payload in a way
that affects existing mods, and tightening an identifier rule or limit are breaking changes. Adding an optional field
with a compatible default, a new function or an opt-in event is additive and keeps the existing marker. Interfaces
explicitly marked experimental may still change in a minor release.

For a planned removal or rename, ship the replacement and keep the old name working with its original behavior for at
least one minor release. For other breaking changes, give authors an equivalent migration period with the old interface
still available. During that period, [`--check-mods`](check-mods.md) and the start-up log must identify the deprecated use
and its replacement. Remove the alias only when the surface's version marker changes, and describe the migration in the
release notes.

If the engine still supports an older version, the mod runs with that version's behavior. If support is dropped, the
engine refuses activation and reports the mod and unsupported version in the Mods screen, the start-up log and
`--check-mods`. For file-based versions the diagnostic also identifies the file to migrate.
