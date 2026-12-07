## Notes

Thanks to Deep Red Games and Eidos Interactive for creating **Beach Life** (2002). OpenBeach is an open-source engine
reimplementation of that game and is not affiliated with or endorsed by them.

This port ships no game data: it plays on a copy of the game that you own. Import the copy on a PC first
(`Import.cmd`, `import.sh` or the app) and then pack the result:

- Windows: run `game\ExportForAndroid.cmd`.
- Linux or macOS: run `game/export-android.sh` (macOS: `OpenBeach.app/Contents/Resources/export-android.sh`).

Copy `openbeach-data.zip` into this port's folder (`ports/openbeach/`) and start OpenBeach. The first start unpacks the
zip into `userdata/`, keeps the saves that are already there and renames the zip to `openbeach-data.zip.imported`.
Later starts go straight to the game.

The port needs an aarch64 device with X11 or Wayland and glibc 2.35 or newer. It has not been tested on a device or
submitted to PortMaster yet; see [docs/build/portmaster.md](../../../../docs/build/portmaster.md) in the OpenBeach
repository.

## Controls

| Button | Action |
|--|--|
| Left stick | Move the mouse cursor |
| A | Left click |
| B | Right click; hold and move the left stick to drag the map |
| X | Turn the building or scenery being placed |
| D-pad / right stick | Scroll the map |
| L1 / R1 | Lower / raise the game speed |
| L2 / R2 | Zoom the map out / in |
| Start | Pause or resume |
| Select | Esc: leave a mode, open the game menu |

## Compile

The port is built from the OpenBeach source tree: an aarch64 Linux release and then the PortMaster zip.

```
bash tools/ci/linux_release.sh
bash tools/ci/portmaster_release.sh
```
