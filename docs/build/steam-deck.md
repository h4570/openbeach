# Steam Deck (SteamOS, Game Mode)

OpenBeach runs on the Steam Deck from the `linux-x86_64` release ([releases](releases.md#build)): SteamOS is Arch-based with
glibc 2.35 or newer, and the archive carries the X11 libraries the game loads at run time in `game/lib`, so nothing has to
be installed on the read-only root file system (no `pacman`, no `apt`). **Experimental / community-tested:** the archive is
built and smoke-tested in CI on the SteamOS base (`archlinux`) and at the Deck's 1280x800 panel size, but it has not been
run on the hardware yet.

## Install as a Non-Steam Game
1. Download `openbeach-<version>-linux-x86_64.tar.gz` from the [latest release](https://github.com/h4570/openbeach/releases/latest).
2. Switch to Desktop Mode (Steam button, Power, Switch to Desktop).
3. Unpack the whole archive into a folder of your own, for example `~/OpenBeach` (Dolphin: right-click the file, Extract,
   Extract archive here).
4. Import your copy once, as `README.en.txt` in the archive describes: open a terminal in `game/` and run
   `./import.sh "/path/to/Beach Life"` or `./import.sh ~/Downloads/beachlife.iso`. Without a copy, `./demo.sh` starts the
   built-in L0 demo.
5. In Steam, choose **Games, Add a Non-Steam Game, Browse**, pick `game/play.sh`, then **Add Selected Programs**.
6. Right-click **OpenBeach** in the library, **Properties**: rename it, and set **Start In** to the `game` folder if Steam
   does not find the launcher.
7. Switch back to Game Mode and start OpenBeach from your library.

`play.sh` keeps settings, saves and the log in `game/userdata/` and never runs as root. The [settings window](settings-window.md)
opens before the game on the first start (language, window or fullscreen, window scale, frame cap, intro); after that,
Alt+Enter (or the same settings) switches between window and fullscreen. The resolution is the game's own choice under
**Options → Video**.

## Screen
The Deck's panel is 1280x800, 16:10. The game draws 4:3 and the presenter letterboxes it into the window, so a fullscreen
game has black pillars on the sides; the widescreen entries of **Options → Video** fill the panel instead. Borderless
fullscreen covers the panel and gamescope scales it, which is what the release job checks at 1280x800
([releases](releases.md#smoke-tests)).

## Controller layout
The Linux build has no SDL joystick support, so the Deck's controls reach the game through Steam Input as mouse and keyboard.
The default layout of a Non-Steam Game already plays; this is the recommended one:

| Deck control | Steam Input sends | In the game |
|---|---|---|
| Right trackpad | mouse | the pointer for menus and building; set it to "As mouse" |
| Left stick, D-pad | arrow keys | scroll the map (the game also scrolls at the screen edge) |
| Right trigger | left click | place, confirm, select |
| Left trigger | right click | starts the camera drag; move the trackpad to drag the map |
| A | Space | turns the building or scenery being placed |
| B | Esc | leaves a mode, opens the game's options |
| L1, R1 | `-`, `=` | lower, raise the game speed |
| L2, R2 | PageDown, PageUp | zoom out, in |
| Start | `P` | pause or resume |

Save the layout per game in Steam (Controller settings, Edit layout) so it applies whenever OpenBeach starts. The game's own
settings stay in `game/userdata/openbeach.ini`, as on a desktop.

## What CI checks without the hardware
- `tools/ci/linux_release.sh` links the binaries with the `$ORIGIN/lib` RUNPATH and copies SDL's X11 libraries (and what
  they need) into `game/lib` with `tools/ci/release/bundle_libs.py`; each copy gets the `$ORIGIN` RUNPATH so the bundled
  libraries find each other. The Wayland stack, OpenGL and the audio libraries stay the system's (libdecor and libEGL
  exchange Wayland handles with them, and SteamOS has them).
- `tools/ci/linux_smoke.sh` runs the game under Xvfb at `1280x800` in borderless fullscreen
  (`OBL_SMOKE_SCREEN=1280x800x24 OBL_WINDOWED=0`) and checks that the window covers the panel, i.e. the 16:10 case.
- `tools/ci/linux_smoke_distros.sh` runs the release in `debian:12` and `ubuntu:24.04` with Xvfb only, and in
  `archlinux:latest` (the SteamOS base) with nothing installed: `tools/ci/linux_smoke_selfcontained.sh` checks that
  `game/lib` resolves, that SDL's X11 driver loads its libraries from it, and that the game presents frames and exits
  cleanly on SDL's dummy video driver.

Not covered: gamescope itself, the Deck's controller and Steam Input, the GPU driver, the OLED panel, and audio devices.
Those need the hardware; reports from Deck owners are what moves this page from experimental to tested.

## Problems
The log is `game/userdata/openbeach.log`; report bugs with it at <https://github.com/h4570/openbeach/issues> or on
<https://discord.gg/PtJqgwGtZm>. A missing `libX11.so.6` shows up there as `Failed loading libX11.so.6`: the archive was
probably unpacked incompletely, so `game/lib` is missing files. Without the system's Wayland libraries SDL falls back to
X11 (XWayland in Game Mode). Without OpenGL the game draws with SDL's software renderer; without a sound server it is
silent.
