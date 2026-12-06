# Building

## Requirements
- Windows 10/11, Visual Studio 2026 with the C++ workload (its bundled CMake; the `Visual Studio 18 2026` generator needs
  CMake 4.2 or newer, older CMake on `PATH` will not do).
- Python 3 for the tools, PowerShell 7 (`pwsh`) for the `*.ps1` scripts.
- Dependencies (SDL3, nlohmann_json, pl_mpeg, dr_mp3, zlib for the converter) are fetched by CMake `FetchContent`; nothing to install.
- **Windows builds for x64 and arm64** (`-Arch x64|arm64`, x64 by default); the WebAssembly job is the only 32-bit
  build ([ci.md](ci.md)). An arm64 build runs on Windows 11 on ARM; an x64 Windows cannot run it.
- The arm64 build needs the ARM64 MSVC tools in Visual Studio; the x64 build needs the x86/x64 ones.

## Commands (PowerShell 7)
```powershell
./build.ps1                  # x64 Debug
./build.ps1 -Config release  # RelWithDebInfo
./build.ps1 -Test            # Debug build, then the unit tests (ctest)
./build.ps1 -Arch arm64      # arm64 Debug (build/arm64)
```
Outputs land in `build/<arch>/bin/<Config>/`:

| Binary | What it is |
|---|---|
| `OpenBeach.exe` | The game: all game code linked statically; starts a copy of itself as the host process that runs it. |
| `obl_unit_tests.exe` | Unit tests, no game ([../testing/unit-tests.md](../testing/unit-tests.md)). |
| `obl-convert.exe` | The converter from the user's copy to our data formats: one command per format, `import` for a whole pack, plus `identify` and `cabinet` ([../architecture/data-formats/converter/index.md](../architecture/data-formats/converter/index.md)). |
| `obl_imgdiff.exe` | PNG comparison tool for golden images ([../testing/golden-images.md](../testing/golden-images.md)). |

The build defines the floating-point contract explicitly: `/fp:precise` without FMA contraction on both architectures,
plus `/arch:AVX2` scalar code on x64 (arm64 uses scalar NEON); see [../testing/determinism.md](../testing/determinism.md).

## Linux
x86-64 or arm64 (aarch64) with Clang, CMake, Ninja and Python 3
([../architecture/linux-host.md](../architecture/linux-host.md)). Outputs land in `build/linux-sim-x64/bin/` or
`build/linux-sim-arm64/bin/`.

```bash
OBL_SIM_SKIP_CONVERSION=1 bash tools/obl_sim_linux.sh                           # obl-sim (headless) and obl-convert
OBL_SIM_SKIP_CONVERSION=1 bash tools/obl_sim_linux.sh -DOBL_LINUX_WINDOWED=ON   # also the windowed OpenBeach
bash tools/ci/l0_sim_tests.sh                                                   # the L0 tests on obl-sim
bash tools/unit_linux.sh clang                                                  # the unit tests
```
`OBL_SIM_BUILD_TYPE` sets the CMake build type (default `Debug`); the game targets are `-O2` in every type. The windowed
build needs SDL's X11 or Wayland development packages for a real window (`tools/ci/linux_release_packages.sh` lists them).
It starts, presents frames under Xvfb and quits cleanly; the release tarball is built with
`bash tools/ci/linux_release.sh`, which names the archive after the host architecture (`OBL_ARCH=x86_64|arm64`
overrides it) ([releases.md](releases.md)).

## macOS
Experimental, arm64 only (Apple silicon), with Xcode's command line tools (Apple Clang), CMake, Ninja and Python 3. The same
script builds the windowed game with SDL's Cocoa backend:

```bash
OBL_SIM_SKIP_CONVERSION=1 bash tools/obl_sim_linux.sh -DOBL_LINUX_WINDOWED=ON -DCMAKE_OSX_ARCHITECTURES=arm64
```
The release app and disk image come from `bash tools/ci/macos_release.sh` ([releases.md](releases.md#macos)).

## Android
Experimental, `arm64-v8a` only (Android 8.0 / API 26 or newer), built without Gradle from the Android SDK/NDK and a JDK
([android.md](android.md)):

```bash
python tools/obl_android.py
```
The release APK comes from `bash tools/ci/android_release.sh` ([releases.md](releases.md#android)).

## WebAssembly
`bash tools/wasm_linux.sh` builds the unit tests, the simulation and the importer adapter with Emscripten (`EMSDK` names the SDK).

## Formatting
C++ is formatted with clang-format 21 (`python tools/format.py`, `--check` before commits);
[../workflow/code-style.md](../workflow/code-style.md).
