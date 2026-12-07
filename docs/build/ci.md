# Continuous integration (GitHub Actions, Linux)

The public workflow is `.github/workflows/ci.yml`. It
runs on pushes and pull requests to `main`, and by hand (`workflow_dispatch`). It needs no game data and no secrets: every
check runs on the project's own L0 pack. A newer push or pull-request update cancels the older run on the same branch.

## Jobs
| Job | What it runs | Local equivalent |
|---|---|---|
| `changes` | `tools/ci_changes.py` on the files of the pull request or push: `code=false` when only documentation or the browser site changed (below) | `python tools/ci_changes.py --range origin/main...HEAD` |
| `lint` | `tools/format.py --check` (clang-format 21.1.2 from pip), `tools/check_docs.py`, `tools/check_doc_links.py`, `tools/check_content.py`, `tools/check_layers.py`, `tools/check_commits.py` (the title and every commit of a pull request, the last commit of a push), the Python tool tests (`tests/tools/`, `tools/tests/`), and the browser site checks (`web/site_pages.cjs` + `web/site_check.cjs --pages`) | the same commands (needs `pip install clang-format==21.1.2 pillow` and Node) |
| `unit (gcc\|clang)` | `obl_unit_tests` built by `tools/unit_linux.sh` with `-DOBL_UNIT_RELOCATABLE=ON` and `OBL_UNIT_SKIP_DATA=1`: synthetic cases only | `OBL_UNIT_SKIP_DATA=1 bash tools/unit_linux.sh gcc\|clang` |
| `sim` | `tools/ci/l0_sim_tests.sh`: builds the headless `obl-sim` and runs the L0 scripts, replays and golden hashes of `tests/manifest.txt` (the `@l0` entries), every headless `l0_mod_*` one included; also builds windowed OpenBeach and runs every remaining `l0_mod_*` and `l0_official_*` script on the L0 pack with SDL offscreen video, two at a time. Test logs are uploaded on failure as `obl-sim-testlogs` | `bash tools/ci/l0_sim_tests.sh`, then the windowed command of [linux-windowed.md](../testing/linux-windowed.md) |
| `wasm` | `tools/wasm_linux.sh`: unit tests and `obl-sim` built with Emscripten 6.0.13 (emsdk cached per version) and run under Node; the browser game and the importer, assembled into the static site and uploaded as the artifact `browser-site` (14 days; [browser-build.md](../architecture/browser-build.md#site)) | `bash tools/wasm_linux.sh` with `EMSDK` set |
| `deploy` | only by hand with the input `deploy` on `main`, after every job above: publishes the site to GitHub Pages | `gh workflow run ci.yml --ref main -f deploy=true` |

## Documentation- and site-only changes
A pull request or push that changes only top-level `*.md` files, `LICENSE`, files under `docs/`, or the browser site (`web/`,
`assets/logo/`, `assets/screenshots/`, `assets/social/`) runs `lint` alone: `sim` and `wasm` are skipped and `unit` skips its
steps, which the required checks count as passed. `lint` still runs `web/site_pages.cjs` and `web/site_check.cjs --pages` on
the rendered pages. `docs/modding/reference/` and `docs/modding/examples/` are not documentation here: unit tests compare those
pages with the code, and the game tests install the example mods. A run by hand (including `deploy`) always runs every job.

## Release workflow
`.github/workflows/release.yml` runs release-please on every push to `main`: the `release` job keeps the release pull
request open, and merging it makes the tag and the GitHub release. Events of `github.token` start no other workflow, so
whatever a release needs runs in this file, after `release` and on its outputs `release_created` and `tag_name`:
- the site: `release` starts the CI run with `deploy` (below);
- `linux`: builds the x86-64 tarball on Ubuntu 22.04, runs the L0 references on the optimized build, smoke-tests it under
  Xvfb (also in `debian:12` and `ubuntu:24.04` containers) and attaches it to the release ([releases.md](releases.md));
- `linux-arm64`: the same build and smoke test on the native arm64 runner `ubuntu-22.04-arm`, with the ELF machine checked,
  and attaches `openbeach-<version>-linux-arm64.tar.gz`;
- `windows`: builds the x64 zip and installer on `windows-2025`, runs the same L0 references, starts the packed game
  and the silently installed one hidden and attaches both;
- `windows-arm64`: builds the arm64 zip and installer natively on `windows-11-vs2026-arm`, runs the same L0 references,
  starts the packed game and the silently installed one hidden, checks the PE machine and attaches both;
- `macos` (experimental): builds the arm64 disk image on `macos-15`, runs the same L0 references, starts the demo from
  the packed app and attaches the `.dmg`;
- `android` (experimental): cross-compiles `libmain.so` for `arm64-v8a` on `ubuntu-24.04`, packages and signs the APK
  without Gradle, checks its manifest, ELF 16 KB alignment and signature (`tools/ci/android_smoke.py`) and attaches the
  `.apk` ([android.md](android.md)).

By hand (`workflow_dispatch`) only `linux`, `linux-arm64`, `windows`, `windows-arm64`, `macos` and `android` run and keep
the archives as the workflow artifacts `linux-release`, `linux-arm64-release`, `windows-release`, `windows-arm64-release`,
`macos-release` and `android-release`.

The CI run started after a release replaces the push run of the same commit, so a merged release pull request publishes
the site; a newer push would cancel it too, and the site then needs the run by hand.

The stargazers workflow (`.github/workflows/stargazers.yml`) runs `tools/update_stargazers.py` when someone stars the repository and once a day.
It draws the list as an SVG and pushes it to the `stargazers-data` branch, which no ruleset protects; the README embeds the file
from there. So `main` gets no commit per star and its pull request rule stays whole.

The unit, `sim` and `wasm` jobs compile through ccache, kept in the Actions cache per job and compiler. Package installs
skip recommended packages. The Windows game and anything that needs the player's own copy of the game are not part of
CI; they run locally ([running-the-game.md](running-the-game.md)). The windowed Linux game is also built and smoke-tested by the
release workflow.

## Related topics
- [Local checks](ci-local.md): reproducing the jobs on your machine.
- [L0 tests and compile time](ci-l0.md): no-data coverage, compiler-cache diagnosis and fast builds.
