# Build and run

| Topic | Summary |
|---|---|
| [building.md](building.md) | Requirements (Windows, Visual Studio 2026, x64), `build.ps1` configurations and outputs, what each binary is, and the clang-format tool. |
| [game-data.md](game-data.md) | The game data comes from the user's own copy: the working directory `run/` and the converted pack `run/packs/base/` (location, producers, layers, no fallback). Includes the rule that game data never enters git. |
| [running-the-game.md](running-the-game.md) | Starting the game (`OpenBeach.exe`), hidden runs that do not disturb the desktop, logs, killing leftovers safely, and the start-up sequence. |
| [ci.md](ci.md) | The public GitHub Actions workflow: triggers, jobs and their local equivalents. |
| [ci-local.md](ci-local.md) | Reproducing the CI jobs on a local Linux machine or WSL. |
| [releases.md](releases.md) | The release archives for Windows and Linux, the Windows installer and the experimental macOS disk image: layout, README and AGENTS.md, import scripts, the macOS app and launcher, optimized build, glibc floor, smoke tests, testing by hand. |
| [ci-l0.md](ci-l0.md) | No-data L0 CI tests, compile-time diagnosis, compiler-cache settings and fast-build measurements. |
| [settings.md](settings.md) | `openbeach.ini` keys and their environment-variable overrides. |
| [settings-window.md](settings-window.md) | The window before the game starts (language, display, window size, mouse, frame cap, intro): what it stores where, when it opens and when tools skip it (`--no-settings`, `--settings`). |
| [handheld.md](handheld.md) | The experimental aarch64 build for Linux handhelds without a window system (Anbernic RG40XXV): cross build with Zig, the picture through the firmware's own SDL2 in a thread of the game, a thumb stick as the mouse, the volume keys, starting it from the console's menu, the environment variables that tune it. |
| [steam-deck.md](steam-deck.md) | The Steam Deck (SteamOS, Game Mode): the self-contained `linux-x86_64` archive with SDL's libraries in `game/lib`, adding OpenBeach as a Non-Steam Game, the recommended Steam Input layout, the 1280x800 panel, and what CI checks without the hardware. |
| [android.md](android.md) | The experimental arm64 APK for Android: NDK build of `libmain.so` and an APK without Gradle (`tools/obl_android.py`, `tools/ci/android_release.sh`), `LauncherActivity` with `.zip` data import and L0 demo, release signing, fullscreen landscape, touch gestures and back as Esc. |
| [portmaster.md](portmaster.md) | The experimental PortMaster port for Linux arm64 handhelds: the launch script that imports the PC's `openbeach-data.zip` or converts an `.iso`, `port.json`, the gptokeyb controls, the build from the arm64 release, and what a device test still needs. |
