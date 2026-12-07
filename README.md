<p align="center">
  <a href="https://openbeach.app">
    <img src="assets/logo/openbeach-logo.svg" alt="OpenBeach" width="220">
  </a>
</p>

<h1 align="center">OpenBeach — Beach Life (2002) &amp; Virtual Resort: Spring Break</h1>

<h3 align="center">Play <em>Beach Life</em> (2002) on modern Windows, Linux (Steam Deck included), macOS, Android, Linux handhelds, or in your browser.</h3>

<p align="center">
  <a href="https://openbeach.app"><img src="https://img.shields.io/badge/Play_in_Browser-openbeach.app-0078D4?style=for-the-badge&logo=googlechrome&logoColor=white" alt="Play in Browser: openbeach.app"></a>
  <a href="https://github.com/h4570/openbeach/releases/latest"><img src="https://img.shields.io/badge/Download-Latest_Release-2EA44F?style=for-the-badge&logo=github&logoColor=white" alt="Download Latest Release"></a>
  <a href="https://discord.gg/PtJqgwGtZm"><img src="https://img.shields.io/badge/Discord-Join_Community-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Join Discord"></a>
</p>

<p align="center">
  <a href="https://github.com/h4570/openbeach/actions/workflows/ci.yml"><img src="https://github.com/h4570/openbeach/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <img src="https://img.shields.io/badge/Windows-supported-0078D4?logo=pcgamingwiki&logoColor=white" alt="Windows: supported">
  <img src="https://img.shields.io/badge/Linux-supported-0078D4?logo=linux&logoColor=white" alt="Linux: supported">
  <img src="https://img.shields.io/badge/Steam_Deck-experimental-FF7A59?logo=steam&logoColor=white" alt="Steam Deck: experimental">
  <img src="https://img.shields.io/badge/macOS-experimental-FF7A59?logo=apple&logoColor=white" alt="macOS: experimental">
  <img src="https://img.shields.io/badge/Android-experimental-FF7A59?logo=android&logoColor=white" alt="Android: experimental">
  <a href="docs/modding/index.md"><img src="https://img.shields.io/badge/Mods-stable%20core-2EA043?logo=lua&logoColor=white" alt="Mods: stable core"></a>
</p>

<p align="center">
  <a href="https://github.com/h4570/openbeach/stargazers"><img src="https://raw.githubusercontent.com/h4570/openbeach/stargazers-data/stargazers.svg" alt="Stargazers of OpenBeach"></a>
</p>

<p align="center"><img src="assets/screenshots/browser.jpg" alt="OpenBeach running the game in a browser tab" width="640"></p>

<p align="center">
  <img src="assets/screenshots/mods.jpg" alt="In-game Mods menu" width="212">
  <img src="assets/screenshots/mod-building.jpg" alt="New building mod (Full Moon Stage)" width="212">
  <img src="assets/screenshots/mod-stats.jpg" alt="Stats overlay mod (Money Makers)" width="212">
</p>

<p align="center">
  <img src="assets/screenshots/night.jpg" alt="A night at the resort" width="320">
  <img src="assets/screenshots/staff.jpg" alt="Managing the staff" width="320">
</p>

---

**OpenBeach** is an open-source engine reimplementation of **Beach Life** (Deep Red Games / Eidos, 2002), the classic beach-resort management game.

- **Runs everywhere:** Native builds for Windows and Linux, experimental builds for macOS, Android, Linux handhelds (PortMaster) and the Steam Deck (SteamOS / Game Mode), plus an instant browser version.
- **Original languages & saves:** Supports all six original game languages and automatically converts old `save*.dat` files.
- **Built-in mod browser:** Browse and install mods in one click from the in-game **Mods** menu.
- **Try without a disc:** Includes a small built-in demo scenario (**L0**) so you can test the game right away.

---

## How to Play

> [!NOTE]
> **You need your own copy of Beach Life.** Apart from the screenshots above, this repository contains **no original game assets** (no graphics, music, video, texts, or scenario data). To play the full game, provide your own CD, `.iso` disc image, or existing installation — OpenBeach converts it once into open formats (JSON, PNG, OGG) ([game data](docs/build/game-data.md)).

### Option 1: Play in your browser (no install)

1. Open **[openbeach.app](https://openbeach.app)** in any modern browser (Windows, macOS, Linux, or Android).
2. Drop your Beach Life `.iso` disc image onto the page.
3. Wait for the one-time import to finish and play — your files stay on your own device ([browser build](docs/architecture/browser-build.md)).

### Option 2: Download for desktop or mobile

Go to the **[Latest Release](https://github.com/h4570/openbeach/releases/latest)** (or browse [all releases](https://github.com/h4570/openbeach/releases)) and download the file for your system:

| Platform | File to download | Requirements & status |
|---|---|---|
| **Windows (Installer)** | `openbeach-*-windows-x64-installer.exe` | **Recommended for Windows x64** (64-bit) |
| **Windows (Portable)** | `openbeach-*-windows-x64.zip` | x64 (64-bit), no installer needed |
| **Windows on ARM (Installer)** | `openbeach-*-windows-arm64-installer.exe` | **Recommended for Windows 11 on ARM** (arm64) |
| **Windows on ARM (Portable)** | `openbeach-*-windows-arm64.zip` | arm64 (Windows 11 on ARM), no installer needed |
| **Linux** | `openbeach-*-linux-x86_64.tar.gz` | x86-64, glibc 2.35+ (Debian 12, Ubuntu 22.04+); libraries included |
| **Steam Deck** *(experimental)* | `openbeach-*-linux-x86_64.tar.gz` | SteamOS 3.x (Arch-based), add as a Non-Steam Game ([guide](docs/build/steam-deck.md)) |
| **Linux on ARM** | `openbeach-*-linux-arm64.tar.gz` | arm64 (aarch64), glibc 2.35+ (Debian 12, Ubuntu 22.04+) |
| **macOS** *(experimental)* | `openbeach-*-macos-arm64.dmg` | Apple silicon, macOS 13.3+ |
| **Android** *(experimental)* | `openbeach-*-android-arm64.apk` | arm64, Android 8.0+ |

#### Windows (Installer — easiest)

1. Download and run `openbeach-*-windows-x64-installer.exe` (or `openbeach-*-windows-arm64-installer.exe` on Windows 11 on ARM).
2. When prompted, select your Beach Life `.iso` file and choose your game language.
3. Wait for the one-time import to complete, then launch **OpenBeach** from your Desktop or Start menu.

<details>
<summary><b>Windows (Portable ZIP) instructions</b></summary>

1. Unzip `openbeach-*-windows-x64.zip` (or `openbeach-*-windows-arm64.zip` on Windows 11 on ARM) into a folder you can write to (avoid `Program Files`).
2. Drag your Beach Life `.iso` or installed game folder onto `game\Import.cmd` once (or follow `README.<language>.txt` in the top folder — available in all six languages of the game).
3. Start `game\Play.cmd`.

Tip: `AGENTS.md` in the archive also lets an AI coding agent run the setup for you ([release archives](docs/build/releases.md)).

</details>

<details>
<summary><b>Linux instructions</b></summary>

1. Extract `openbeach-*-linux-x86_64.tar.gz` on x86-64 or `openbeach-*-linux-arm64.tar.gz` on arm64 (both require glibc 2.35+, e.g. Debian 12 or Ubuntu 22.04 and later). The archive carries the X11 libraries the game loads at run time, so no packages are needed for the window; Wayland, sound and OpenGL come from the system.
2. Run `game/import.sh <path-to-iso-or-game-folder>` once (see `README.<language>.txt` for the full steps).
3. Start `game/play.sh` or launch **OpenBeach** from your applications menu.

Tip: `AGENTS.md` in the archive also lets an AI coding agent run the setup for you ([release archives](docs/build/releases.md)).

</details>

<details>
<summary><b>Steam Deck instructions (SteamOS / Game Mode, experimental)</b></summary>

1. Download `openbeach-*-linux-x86_64.tar.gz`. SteamOS is Arch-based and its root file system is read-only, so there is nothing to install: the archive carries the X11 libraries it needs, and SteamOS already has the Wayland, OpenGL and audio ones.
2. In Desktop Mode, unpack it into a folder of your own (e.g. `~/OpenBeach`) and import your copy once: open a terminal in `game/` and run `./import.sh <path-to-iso-or-game-folder>` (or `./demo.sh` for the built-in demo).
3. In Steam, choose **Games → Add a Non-Steam Game → Browse**, pick `game/play.sh` and add it. In Game Mode, start **OpenBeach** from your library.
4. The Linux build has no joystick support, so Steam Input turns the Deck's controls into mouse and keyboard: right trackpad as the mouse, triggers as clicks, left stick as the arrow keys, A as Space, B as Esc, L1/R1 for the game speed ([Steam Deck guide](docs/build/steam-deck.md)).

Community-tested only so far: the package is built and smoke-tested on the SteamOS base and at the Deck's 1280x800 panel size in CI, but not yet on the hardware.

</details>

<details>
<summary><b>macOS instructions (Apple silicon, experimental)</b></summary>

1. Open `openbeach-*-macos-arm64.dmg` and drag **OpenBeach** into **Applications**.
2. On first launch, macOS Gatekeeper may block the unsigned app — allow it once under **System Settings → Privacy & Security → Open Anyway**.
3. Start **OpenBeach**: it will ask for your Beach Life `.iso` (or a file inside your game folder) and your language, run the one-time import, and start the game.

</details>

<details>
<summary><b>Android instructions (experimental)</b></summary>

1. Install `openbeach-*-android-arm64.apk` on your device (Android 8.0+, arm64).
2. You can launch the built-in **L0 demo** immediately to try the app.
3. To play the full game:
   - Import your copy of Beach Life on a PC first (Windows, Linux, or macOS).
   - Run `ExportForAndroid.cmd` (Windows) or `export-android.sh` (Linux/macOS) to pack `openbeach-data.zip`.
   - Copy `openbeach-data.zip` to your phone and import it inside the OpenBeach app ([Android build](docs/build/android.md)).

</details>

<details>
<summary><b>Linux handhelds (PortMaster, experimental)</b></summary>

1. Install **PortMaster** on your handheld (arm64 Linux, glibc 2.35+, with X11 or Wayland).
2. To play the full game, import your copy of Beach Life on a PC first (Windows, Linux, or macOS).
3. Run `ExportForAndroid.cmd` (Windows) or `export-android.sh` (Linux/macOS) to pack `openbeach-data.zip` — the same file the Android app imports.
4. Copy `openbeach-data.zip` into the `openbeach` port folder on the handheld and start **OpenBeach** from the Ports menu. The first start unpacks it into `userdata/`, keeps your existing saves and starts the game fullscreen; later starts go straight to the game.
5. Controls: left stick moves the cursor, A and B click, the D-pad and right stick scroll the map, X rotates, Start pauses and Select opens the menu ([PortMaster build](docs/build/portmaster.md)).

</details>

<details>
<summary><b>Want to try OpenBeach without a copy of Beach Life? (L0 Demo)</b></summary>

Every release ships with the **L0 pack** — a minimal map and building set built on the same mechanics as the full game, with no original assets required ([L0 tests](docs/build/ci-l0.md)):

- **Windows:** run `game\Demo.cmd` (or the Demo shortcut).
- **Linux:** run `game/demo.sh` (on the Steam Deck too, from the Non-Steam Game's folder).
- **macOS:** choose the demo on first launch, or run `open -a OpenBeach --args --demo`.
- **Android:** tap the built-in L0 demo in the launcher.

</details>

<details>
<summary><b>Importing saves from the original game</b></summary>

Old `save<N>.dat` files (found in the `SaveGames` folder of the original Beach Life installation) carry over to native release builds:

1. Import your copy of Beach Life into OpenBeach first, then close OpenBeach.
2. Copy your `save<N>.dat` files into:
   - **Windows & Linux:** `game/userdata/SaveGames/`
   - **macOS:** `~/Library/Application Support/OpenBeach/userdata/SaveGames/`
   - **Linux handhelds (PortMaster):** `ports/openbeach/userdata/SaveGames/`
   - **Development builds:** `run/SaveGames/`
3. Start OpenBeach. It converts each slot automatically, moves the `.dat` originals to `SaveGames/legacy/`, and lists them under **Load game**. If a slot cannot be converted, it stays untouched and `openbeach.log` explains why ([how the conversion works](docs/architecture/data-formats/save-switch.md)).

Note: The browser version does not read `.dat` files.

</details>

---

## Mods

Mods can change text, menus, and controls, or add new buildings, guests, staff, and scenario rules.

- **Players:** Open **Mods** from the main menu to browse catalogs, add a catalog under **Catalogs**, or install a ZIP via **Install from file** ([Player guide](docs/modding/players/index.md)).
- **Mod authors:** [Modding overview](docs/modding/index.md) · [Author guides](docs/modding/guides/index.md) · [Mod template](docs/modding/examples/mod_template/index.md) · [`--check-mods`](docs/modding/reference/check-mods.md).

---

## Community

Need help setting up the game, want to share a mod, or found a bug?

- **Chat & help:** Join the [OpenBeach Discord](https://discord.gg/PtJqgwGtZm).
- **Bug reports & feature requests:** Open a [GitHub Issue](https://github.com/h4570/openbeach/issues).

---

## For Developers

OpenBeach is written in **C++20** with **SDL3** and compiles to native x86-64 / arm64 and **WebAssembly (`wasm32`)**. It also includes a headless simulation that plays whole scenarios without a window, graphics, or sound for deterministic testing.

<p>
  <img src="https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white" alt="C++20">
  <img src="https://img.shields.io/badge/SDL-3-1D4F91" alt="SDL3">
  <img src="https://img.shields.io/badge/WebAssembly-wasm32-654FF0?logo=webassembly&logoColor=white" alt="WebAssembly: wasm32">
  <img src="https://img.shields.io/badge/x86--64-64--bit-555555" alt="x86-64">
  <img src="https://img.shields.io/badge/arm64-64--bit-555555" alt="arm64">
</p>

### Building from source

Full instructions, including WebAssembly, Android and PortMaster builds: **[docs/build/building.md](docs/build/building.md)**.

<details>
<summary><b>Windows (Visual Studio 2026)</b></summary>

Windows 10/11 needs Visual Studio 2026 with "Desktop development with C++", Python 3.11+, PowerShell 7, and Git.

```powershell
./build.ps1                                  # x64 Debug (./build.ps1 -Config release for RelWithDebInfo)
$bin = "./build/x64/bin/Debug"
New-Item -ItemType Directory -Force run/packs/base, run/remaster | Out-Null
& $bin/obl-convert.exe import "<your Beach Life folder>" run/packs/base      # converts your copy, about 15 minutes
& $bin/obl-convert.exe resources "<your Beach Life folder>" run/remaster     # window icon and cursors
& $bin/OpenBeach.exe --game-dir run      # play
```

</details>

<details>
<summary><b>Linux (Clang + CMake + Ninja)</b></summary>

x86-64 Linux needs Clang, CMake, Ninja, Python 3, and Git, plus SDL's X11 or Wayland development packages for a real window.

```bash
OBL_SIM_SKIP_CONVERSION=1 bash tools/obl_sim_linux.sh -DOBL_LINUX_WINDOWED=ON   # Debug build
bin=build/linux-sim-x64/bin
mkdir -p run/packs/base run/remaster
$bin/obl-convert import "<your Beach Life folder>" run/packs/base      # converts your copy
$bin/obl-convert resources "<your Beach Life folder>" run/remaster     # window icon and cursors
$bin/OpenBeach --game-dir run      # play
```

</details>

The game starts with a [settings window](docs/build/settings-window.md) for the language, window or borderless fullscreen, window scale, frame cap, and the intro movie; they live in `run/openbeach.ini` and `run/BeachLife.ini` ([settings](docs/build/settings.md)), and the resolution is changed in game under **Options → Video**. More on starting the game and the hidden/headless modes: [running the game](docs/build/running-the-game.md).

### Documentation & layout

Start at **[docs/index.md](docs/index.md)**. Tests are described in [unit tests](docs/testing/unit-tests.md).

<details>
<summary><b>Repository layout</b></summary>

| Directory | Content |
|---|---|
| `src/core`, `src/common` | portable helpers without game concepts |
| `src/game` | the game modules and the simulation core |
| `src/platform` | Windows/SDL backends and host services |
| `src/testing` | the scripted-test interpreter and headless simulation |
| `src/launcher` | `OpenBeach.exe` (the game) |
| `importer/` | converter from the player's copy, CLI and browser adapter |
| `web/` | browser site (`openbeach.app`) |
| `tests/` | game test scripts, unit tests, tool tests, golden references |
| `tools/` | build, test, and data scripts |
| `data/packs/l0/` | the L0 demo and test pack |
| `docs/` | documentation |
| `assets/logo/` | the OpenBeach logo: full (`openbeach-logo.svg`), mark alone, wordmark alone |

</details>

---

## Licence

GPL-3.0-or-later; the text is in [LICENSE](LICENSE). Third-party components and their licences: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Beach Life is a trademark of its rights holders. This project is not affiliated with or endorsed by them.
