# PortMaster (Linux arm64 handhelds)

A port of OpenBeach for [PortMaster](https://portmaster.games/), the installer for ports on Linux handhelds. It uses the
`linux-arm64` release ([releases](releases.md#build)) and needs your own copy of Beach Life, like every other build: the
port ships no game data. Experimental: the files are here, but the port has not been tested on a device or submitted to
PortMaster.

The port's files live in `tools/ci/release/portmaster/`; `tools/ci/portmaster_release.sh` turns a release tarball into the
`openbeach.zip` that PortMaster installs.

## Layout
| Path | What it is |
|---|---|
| `OpenBeach.sh` | the launch script: imports the data or converts an `.iso`, then starts the game |
| `port.json` | PortMaster's metadata (aarch64, glibc 2.35, experimental) |
| `README.md`, `gameinfo.xml` | the port's page and the EmulationStation entry |
| `openbeach/openbeach.aarch64` | the game, stripped, from `openbeach-<version>-linux-arm64.tar.gz` |
| `openbeach/obl-convert.aarch64` | the converter, for the on-device `.iso` fallback |
| `openbeach/openbeach.gptokeyb` | the gptokeyb profile |
| `openbeach/licenses/` | the GPL text and the third-party notices |
| `openbeach/userdata/` | the game directory, created by the import |

PortMaster always needs a `screenshot.png` or `screenshot.jpg`, exactly 640x480 and at most 100 KB, taken from the port
running on a device. It is not in the repository yet; `tools/ci/portmaster_release.sh` copies it in once it exists.

## Build
On an arm64 Linux host (or in an arm64 container), build the release tarball and then the port zip:

```bash
bash tools/ci/linux_release.sh            # build/dist/openbeach-<version>-linux-arm64.tar.gz
bash tools/ci/portmaster_release.sh       # build/dist/openbeach.zip
```

`OBL_PORTMASTER_ZIP` names another output file. The zip holds the launch script, `port.json`, `README.md` and
`gameinfo.xml` at the top and the game in `openbeach/`, which is the layout the port's `items` describe.

## Bringing your own copy
The converter runs on a PC, as for [Android](android.md#bringing-your-own-copy-to-android). After importing the copy in a
release or the [handheld build](handheld.md):

1. Run `ExportForAndroid.cmd` (Windows) or `export-android.sh` (Linux and macOS). The file is the same uncompressed
   `openbeach-data.zip` Android imports.
2. Copy `openbeach-data.zip` into the port's folder on the handheld, `ports/openbeach/`.
3. Start **OpenBeach** from the Ports menu. `OpenBeach.sh` unpacks the zip into `openbeach/userdata/` (the zip's
   `SaveGames/` is dropped when the device already has saves), renames the file to `openbeach-data.zip.imported` and
   starts the game fullscreen.

Only the first start unpacks; later starts skip the import when `userdata/packs/base/pack.json` exists. Re-import a newer
zip by renaming `openbeach-data.zip.imported` back, or copy the new zip in after deleting `userdata/packs`.

An `.iso` copied into the port folder is a best-effort fallback: the script mounts it read-only with `$ESUDO`, runs
`obl-convert import` and `obl-convert resources`, and reports a failure with `pm_message`. A CD names no language, so the
converter may refuse it; the PC's `openbeach-data.zip` is the reliable path. Without data and without an `.iso` the script
shows how to copy the zip.

## What differs from the Linux release
| Part | Behaviour |
|---|---|
| Start | `OpenBeach.sh` passes `--game-dir userdata --no-settings`, so the desktop [settings window](settings-window.md) never opens, and sets `OBL_WINDOWED=0` for borderless fullscreen ([settings](settings.md)). The resolution is still the game's own choice under **Options → Video**. |
| Video | The `linux-arm64` build of SDL3 has its X11 and Wayland video drivers, and their renderers. A firmware with only KMSDRM or fbdev, and no window system, needs a build with `SDL_KMSDRM`; it is not covered here. glibc 2.35 or newer is required, as for every Linux release. |
| Input | `openbeach.gptokeyb` gives gptokeyb the mouse, the clicks and the keys: the left stick moves the cursor, the right stick and the D-pad scroll the map, A and B click, X turns the piece being placed, L1/R1 change the game speed, L2/R2 zoom, Start pauses and Select is Esc. |
| Data | `userdata/` stays in the port folder; the game writes its log there (`log.txt`). |

## Controls
| Input | Action |
|---|---|
| Left stick | mouse cursor |
| A | left click |
| B | right click; hold and move the left stick to drag the map |
| X | turn the building or scenery being placed |
| D-pad, right stick | scroll the map |
| L1, R1 | lower, raise the game speed |
| L2, R2 | zoom out, in |
| Start | pause or resume |
| Select | Esc (leave a mode, open the menu) |

## Before a PortMaster submission
PortMaster requires device testing on the major firmwares, at 640x480 and further resolutions, documented in its Discord.
Still missing: that testing, the device screenshot, an optional cover, and a run through the PortMaster port checks. The
port's `port.json` marks it experimental (`exp`) and not ready to run (`rtr`) until then.
