# Release archives

Every GitHub release carries a player's archive per system and architecture (x64 and arm64 for Windows and Linux), a
Windows installer per architecture (x64 and arm64), an experimental macOS disk image and an experimental Android APK, built by
`.github/workflows/release.yml` ([ci.md](ci.md#release-workflow)):

| Asset | Job |
|---|---|
| `openbeach-<version>-windows-x64.zip` | `windows` |
| `openbeach-<version>-windows-x64-installer.exe` | `windows`, from the same staged directory as the zip ([Installer](#installer)) |
| `openbeach-<version>-windows-arm64.zip` | `windows-arm64` |
| `openbeach-<version>-windows-arm64-installer.exe` | `windows-arm64`, from the same staged directory as the zip ([Installer](#installer)) |
| `openbeach-<version>-linux-x86_64.tar.gz` | `linux` |
| `openbeach-<version>-linux-arm64.tar.gz` | `linux-arm64` |
| `openbeach-<version>-macos-arm64.dmg` | `macos`, experimental ([macOS](#macos)) |
| `openbeach-<version>-android-arm64.apk` | `android`, experimental ([Android](#android)) |

No debug info is published: the PDBs stay in the build tree, and the Linux and macOS binaries are stripped (the exported
symbols stay, so a crash report still names exported functions).

## Layout
The archive puts the guides at the top, so a player sees where to start:

| Path | What it is |
|---|---|
| `README.<language>.txt` | the steps for people, one file per game language (`tools/ci/release/README.<language>.txt.in`) |
| `AGENTS.md` | the same steps for an AI agent, in English (`tools/ci/release/AGENTS.md.in`) |
| `game/OpenBeach[.exe]`, `game/obl-convert[.exe]` | the game and the converter (Linux: stripped) |
| `game/obl_catalog_sign[.exe]`, `game/build_catalog.py` | the catalog signer and the script that packages and signs a mod catalog ([guide](../modding/guides/own-catalog.md)) |
| `game/Import.cmd`, `Play.cmd`, `Demo.cmd`, `ExportForAndroid.cmd`, `scripts/import.ps1`, `scripts/export_android.ps1` (Windows); `game/import.sh`, `play.sh`, `demo.sh`, `export-android.sh` (Linux) | the player's commands (`tools/ci/release/<windows\|linux>/`) |
| `game/userdata/` | the game directory of the player's copy, empty until the import |
| `game/l0/packs/l0/` | the demo's game directory with the L0 pack (`OBL_PACK=l0`) |
| `game/LICENSE`, `game/THIRD_PARTY_NOTICES.md` | the licences |
| `game/openbeach.png` (Linux) | the icon of the applications menu entry `import.sh` adds |
| `game/lib/*.so*` (Linux) | the X11 libraries SDL loads at run time (`libX11` and what it needs), found through the binaries' `$ORIGIN/lib` RUNPATH ([Steam Deck](steam-deck.md)) |

`tools/ci/release/stage.py` lays this out for every system: a template line starting with `[win]`, `[linux]` or `[mac]`,
or several of them as `[win|linux]`, is kept only on those systems, and the Windows README gets backslash paths and CRLF
line endings. The macOS layout is different ([macOS](#macos)). Batch files are checked out with
CRLF (`.gitattributes`): `cmd.exe` misreads labels in LF files.

**The import script** runs `obl-convert import <copy> userdata/packs/base` (replacing an older pack whole) and
`obl-convert resources <copy> userdata/remaster` (the cursors), then sets `[Language] Language=<index>` in `userdata/BeachLife.ini` to
the pack's language (`pack.json`), adding `[Beach Life Options] Version=1` to a new file: the game reads nothing from an
INI without it and would start in English. A CD names no language, so on the converter's language error the script asks
for one and imports again. An `.iso` is mounted for the import (`Mount-DiskImage`, `udisksctl loop-setup`) and unmounted
afterwards. On Windows a dropped drive root `E:\` loses its trailing backslash in `Import.cmd`, because `\"` would escape
the quote, and `import.ps1` puts it back.

**The default game directory.** Without `--game-dir` the game takes its own directory when it holds `Data/` (an installed
game), else `userdata/` beside the program (a release), else `OBL_GAME_DIR` (`run/` of the build tree)
(`DefaultGameDir`, `src/launcher/remaster_main.cpp`). The release name is not `data`: on Windows that is the same
directory as `Data`.

## Installer
`tools/ci/release/installer/openbeach.iss` (Inno Setup 6) packs the staged release, in the six game languages:
- **Per user** (`PrivilegesRequired=lowest`, default `%LOCALAPPDATA%/Programs/OpenBeach`): the game writes into
  `game/userdata/`, which Program Files would forbid. The layout is the zip's, READMEs at the top.
- **Pages:** the directory, the `.iso` of the player's CD, the game language (preselected from the installer's language,
  on an update from `BeachLife.ini`), the desktop shortcut (a task, on by default). An update over an imported copy may
  leave the `.iso` empty and imports nothing.
- **Import:** after the files, `game/scripts/import.ps1 -Source <iso> -PreferLanguage <code> -PauseOnError` in a console
  window. `-PreferLanguage` passes `obl-convert import --prefer-language`: the chosen language when the CD has it, else
  one it has, so the import never asks. A failure keeps the window open, then the installer names the Start menu entry
  "Import Beach Life" (`Import.cmd`).
- **Finish:** opens `README.<code>.txt` of the language in `BeachLife.ini` after the import (the converter's fallback can
  differ from the choice).
- **Shortcuts** start `OpenBeach.exe` minimized (it is a console program, like `Play.cmd`'s `start /min`). The uninstaller
  removes the converted copy (`userdata/packs`, `userdata/remaster`) and keeps saves and settings.
- **Command line:** `/ISO=<file>`, `/GAMELANG=<code>`. A silent run without `/ISO` installs only: the CI smoke test.

`tools/ci/windows_release.ps1` finds `ISCC.exe` (`ISCC`, `PATH`, Program Files or `%LOCALAPPDATA%/Programs/Inno Setup 6`,
the per-user `winget install JRSoftware.InnoSetup`); the release job installs it with Chocolatey when the image lacks it.

## macOS
Experimental: a native arm64 build for Apple silicon and macOS 13.3 or newer; Intel Macs are not supported. The disk image
holds `OpenBeach.app`, a link to `/Applications` (the player drags the app onto it), the READMEs and `AGENTS.md`:

| Path in the app | What it is |
|---|---|
| `Contents/Info.plist` | `tools/ci/release/macos/Info.plist.in`; `CFBundleShortVersionString` is the version up to three numbers |
| `Contents/MacOS/openbeach-launcher` | the bundle's executable, a bash 3.2 script (`tools/ci/release/macos/`) |
| `Contents/MacOS/OpenBeach`, `obl-convert` | the game and the converter (stripped) |
| `Contents/Resources/import.sh`, `export-android.sh` | the import, like Linux's, with `hdiutil attach` for a disc image, and the Android data packager |
| `Contents/Resources/l0/packs/l0/` | the demo's L0 pack |
| `Contents/Resources/openbeach.icns`, `LICENSE`, `THIRD_PARTY_NOTICES.md` | the icon (the 256 px PNG as `ic08`) and the licences |

**The game never writes into the app**, which would break its signature and fails on the read-only image. Its game
directories are `~/Library/Application Support/OpenBeach/userdata/` (the player's copy) and `.../l0/` (the demo, the
pack copied there at each start), and the launcher passes them with `--game-dir`. The game's own lookup of `obl-convert`
(old saves) takes the executable's directory there (`_NSGetExecutablePath`): in a bundle `SDL_GetBasePath` names
`Contents/Resources`.

**The launcher** starts the game on `userdata/` when it holds `packs/base/pack.json`. Otherwise an `osascript` dialog
offers the import or the demo. The import asks for the copy (`choose file`: a disc image is the copy, any other file names
its folder, so `BeachLife.exe` or a file on the CD works) and the language (`choose from list`, preselected from
`AppleLanguages`), then opens `import.command` (beside `userdata/`) in Terminal: `import.sh --prefer-language <code>
<copy>`, then `open` of the app, so the game starts after a successful import and a failure stays readable. `--demo`
starts the demo (`open -a OpenBeach --args --demo`).

**Signing.** There is no Developer ID: `codesign --sign -` signs the bundle ad hoc (arm64 runs no unsigned code), so
Gatekeeper refuses the first start of a downloaded copy and the player allows it once in System Settings, Privacy &
Security, "Open Anyway" (README). A Developer ID and notarization would remove that step.

## Android
Experimental: `arm64-v8a` only, Android 8.0 (API 26) or newer, targeting API 35 with 16 KB page-size alignment
([android.md](android.md)). Built by `bash tools/ci/android_release.sh` (which wraps `tools/obl_android.py` and
`tools/ci/android_smoke.py`) on `ubuntu-24.04` without Gradle:

- **Bundle:** `lib/arm64-v8a/libmain.so` (stripped, SDL3 static + `c++_static`), `classes.dex` (`LauncherActivity`,
  `DataPackageImporter`, `OpenBeachActivity` and SDL3's Java layer), `assets/l0/packs/l0/` (the demo), `assets/LICENSE`
  and `assets/THIRD_PARTY_NOTICES.md`.
- **Player data:** the converter runs on PC; `ExportForAndroid.cmd` (Windows) or `export-android.sh` (Linux/macOS) packs
  `userdata/` into an uncompressed `openbeach-data.zip`. On the device, `LauncherActivity` imports that `.zip` through
  Android's file picker into internal `files/userdata/` (preserving existing `SaveGames/`), or launches the L0 demo.
- **Signing:** `.github/workflows/release.yml` signs with the release keystore from `ANDROID_KEYSTORE_BASE64` (and
  `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS`, `ANDROID_KEY_PASSWORD`) so updates keep saves and imported data; without
  those secrets it falls back to a debug keystore.
- **Smoke check:** `tools/ci/android_smoke.py` verifies `apksigner verify`, `zipalign -c -p 4`, `aapt2 dump badging`,
  required assets, absence of Beach Life game data and `libmain.so`'s AArch64 16 KB `PT_LOAD` alignment. Real-device launch,
  GLES presentation, touch gestures and `.zip` import are not covered in CI (GitHub Linux runners have no nested KVM for
  arm64 emulation).

## Icons
The OpenBeach mark (`assets/logo/openbeach-mark.svg`) is the program's icon everywhere: `tools/make_icons.py` renders
`assets/logo/openbeach.ico` (16 to 256 px, uncompressed 32-bit entries) and `openbeach-256.png`, both committed.
- **Window:** `cmake/embedded_icon.cmake` builds the .ico into the game (`openbeach_icon.gen.h`) and `SetGameIcon`
  (`src/platform/sdl_present.cpp`) sets it with `core/cursor_file.h` `DecodeIcon`, on every system and with every pack.
  The icon of the player's copy (`remaster/icon.ico` of `obl-convert resources`) is no longer used.
- **Windows file:** `src/launcher/openbeach.rc.in` makes the same .ico the first icon resource of `OpenBeach.exe`
  (Explorer, the taskbar, shortcuts).
- **Version resource:** `obl_version_resource` (`cmake/version_resource.cmake`, `cmake/version.rc.in`) gives `OpenBeach.exe`
  and `obl-convert.exe` the version of `version.txt` (Properties > Details); a bump of `version.txt` reconfigures.
- **Linux desktop:** an ELF file has no icon of its own, so `import.sh` adds `~/.local/share/applications/openbeach.desktop`
  with `game/openbeach.png` in the icon theme directory. The game sets the SDL app id `openbeach` (Wayland `app_id`, X11
  `WM_CLASS`), which ties its window to that entry for the dock and the task switcher.

## Build
**macOS** (`tools/ci/macos_release.sh`): `tools/obl_sim_linux.sh` with Apple Clang, `RelWithDebInfo`,
`CMAKE_OSX_ARCHITECTURES=arm64` and `CMAKE_OSX_DEPLOYMENT_TARGET=13.3`. Without the x86 flags the float math is scalar
IEEE with no FMA contraction (`-ffp-contract=off`), and the optimized `obl-sim` of the same build runs the same L0
references as Linux before anything is packed. SDL builds its Cocoa video, Core Audio and Metal/OpenGL renderers.
Then `strip -x`, `stage.py --platform macos`, the ad-hoc signature and `hdiutil create -format UDZO`. The job runs on
`macos-15` (Apple silicon).

**Windows** (`tools/ci/windows_release.ps1`): the `x64` or `arm64` preset (`-Arch x64|arm64`) with
`-DOBL_CONVERT_ON_BUILD=OFF`, RelWithDebInfo, the static MSVC runtime of every build, so the zip needs no
redistributable. `tools/runtests.ps1 -Pack public -Arch <arch> -Config RelWithDebInfo` then runs the same L0 set as Linux
before anything is packed. Both jobs build the Inno Setup 6 installer from the staged directory; the x64 job runs on
`windows-2025` and the arm64 job runs on `windows-11-vs2026-arm` (Windows 11 on ARM with Visual Studio 2026, the preset's generator).

**Linux** (`tools/ci/linux_release.sh`, packages: `tools/ci/linux_release_packages.sh`), on `ubuntu-22.04` for x64 and
`ubuntu-22.04-arm` for arm64:
- `tools/obl_sim_linux.sh` with `OBL_SIM_BUILD_TYPE=RelWithDebInfo` (the script's default stays Debug). The game targets
  get `-O2` and the same floating-point flags in every configuration ([../architecture/linux-host.md](../architecture/linux-host.md#toolchain-and-abi)).
- libstdc++ and libgcc link statically (`-static-libstdc++ -static-libgcc`), so only glibc is a shared C/C++ runtime.
- The binaries get the `$ORIGIN/lib` RUNPATH, and `tools/ci/release/bundle_libs.py` copies the X11 libraries SDL loads at
  run time into `game/lib` (with the `$ORIGIN` RUNPATH themselves, so they find each other): the archive opens a window
  without package installs, which is what SteamOS needs (its root file system is read-only; [Steam Deck](steam-deck.md)).
- The optimized `obl-sim` of the same build runs the L0 scripts, the L0 replays and `golden_hash_l0_s1` before
  anything is packed: a moved world hash fails the job.
- Each binary's newest glibc symbol must be at most 2.35 (`OBL_GLIBC_MAX`), no `GLIBCXX_` symbol may remain, and its ELF
  machine must match the name: `x86_64` or `aarch64` selected with `OBL_ARCH`.

## Linux portability
The jobs run on Ubuntu 22.04 (x64 and arm64): glibc 2.35 is the floor, so Debian 12 (2.36) and Ubuntu 22.04 and later
run it on both architectures. A build on Ubuntu 24.04 would need glibc 2.38 (`__isoc23_strtol`, `fmod`) and GLIBCXX
3.4.31, which Debian 12 lacks.

SDL3 links statically; the binary itself needs only `libc`, `libm` (and the dynamic loader). SDL loads its drivers at
run time (`dlopen`): X11 (`libX11`, `libXext`, `libXcursor`, `libXi`, `libXfixes`, `libXrandr`, `libXss`), Wayland
(`libwayland-client/cursor/egl`, `libxkbcommon`, `libdecor`), OpenGL/EGL (`libGL`, `libEGL`, GLES) and audio (ALSA,
PulseAudio, PipeWire, JACK, sndio). The archive carries the X11 libraries in `game/lib` (the executable's `$ORIGIN/lib`
RUNPATH reaches `dlopen` too), so a system without them still opens a window. A RUNPATH is searched before the loader's
cache, so those bundled copies are the ones the game uses; they come from the build machine (Ubuntu 22.04) and X11's ABI
is stable. The Wayland stack (`libwayland-*`, `libxkbcommon`, `libdecor`), OpenGL/EGL and the audio libraries stay the
system's: libdecor and libEGL exchange Wayland handles with them, and the GL and audio libraries have to match the GPU
driver and the sound server. A missing one only removes that driver (without OpenGL the software renderer presents,
without a sound server the game is silent), and every Wayland session has the Wayland libraries.

## Smoke tests
- **Windows:** `tools/ci/windows_smoke.ps1 <unpacked zip> [-Arch x64|arm64]` checks the PE machine of
  `game\OpenBeach.exe`, then starts it `--hidden` on a copy of `game\l0` with `OBL_PACK=l0` and the dummy audio driver,
  waits for the first presented menu frame and a few seconds in the menu, then stops the host. Both jobs also install
  with the installer (`/VERYSILENT`, no `/ISO`) into `build/installed` and run the same test there. It also checks that
  `game\obl_catalog_sign.exe` and `build_catalog.py` exist and that the signer derives the public key of the RFC 8032 test
  seed.
- **Linux:** `tools/ci/linux_smoke.sh <unpacked tarball>` checks the ELF machine (x86-64 or AArch64, `OBL_ARCH`), then
  starts `game/OpenBeach --no-settings` under Xvfb (never a real display) with SDL's X11 driver, then sends `SIGTERM`;
  SDL turns it into its quit event, and the test expects `WinMain returned 0`, `process exit` and exit code 0.
  `OBL_SMOKE_SCREEN` sets the Xvfb screen and `OBL_WINDOWED=0` starts the game in borderless fullscreen, which it must
  cover: the release job runs it again at `1280x800` for the Steam Deck's 16:10 panel ([Steam Deck](steam-deck.md)).
  `tools/ci/linux_smoke_distros.sh` runs the x64 test in clean `debian:12` and `ubuntu:24.04` containers with Xvfb and
  binutils only (no X11 libraries: the archive carries them), and runs `tools/ci/linux_smoke_selfcontained.sh` in
  `archlinux:latest`, the SteamOS base, with nothing installed at all: `game/lib` must resolve, SDL's X11 driver must
  load its libraries from it, and the game must present frames and exit cleanly on SDL's dummy video driver. The jobs
  keep a screenshot of the Xvfb screen in their artifacts. The same test runs the catalog signer's `pubkey` on the RFC
  8032 test seed.

- **macOS:** `tools/ci/macos_smoke.sh <OpenBeach.app>` runs on the app in the mounted disk image: `openbeach-launcher
  --demo --no-settings` under a temporary `HOME`, the same log checks in a Cocoa window, `SIGTERM` and a clean exit; the job keeps a
  `screencapture` of the screen. `codesign --verify --deep --strict` checks the packed app's signature first.

Not covered: the import scripts and the installer's import (CI has no copy of the game), the macOS launcher's dialogs,
the [settings window](settings-window.md) (the smoke tests skip it),
Gatekeeper on a downloaded copy, real input, a real audio device, Wayland, a GPU driver, and the Steam Deck's gamescope,
controller and hardware ([Steam Deck](steam-deck.md)).

## Testing without a release
Run the workflow by hand (`gh workflow run release.yml --ref <branch>`): the `release` job is skipped, and `linux`,
`linux-arm64`, `windows`, `windows-arm64`, `macos` and `android` build, test and pack, then keep the archives (installer,
disk images and APK) as the workflow artifacts `linux-release`, `linux-arm64-release`, `windows-release`,
`windows-arm64-release`, `macos-release` and `android-release` (14 days) with the version `<version.txt>-dev.<commit>`.
Only a release run attaches them to the release (`gh release upload <tag> --clobber`).
Locally: `./tools/ci/windows_release.ps1 [-SkipTests] [-Arch arm64]`, in WSL `bash tools/ci/linux_release.sh` (an LF copy
of the checkout, [../testing/unit-tests.md](../testing/unit-tests.md)), on a Mac with Xcode's command line tools, CMake and
Ninja `bash tools/ci/macos_release.sh` (`OBL_SKIP_TESTS=1` skips the L0 references), and with the Android SDK/NDK and JDK
`bash tools/ci/android_release.sh`.
