# Frame profiling

Enable the profiler with `[Debug] Profile=1` in the game directory's `openbeach.ini`, or launch with
`OBL_PROFILE=1`. The profiler measures the windowed game loop, from event pumping through the frame limiter.
It uses wall-clock time and leaves simulation time and replay commands alone.

`openbeach.log` reports frames longer than `[Debug] ProfileHitchMs`. The default (`0`) is two frame periods at
`[Display] MaxFps`, or about 33 ms when uncapped. Each hitch lists up to five zones. Zone times are inclusive,
so `draw.objects` can include time also reported as `sprite.decode`. `limiter.wait` is intentional idle time.
The summary gives nearest-rank p50/p95/p99, maximum frame time and hitch count for the last 300 frames.
It appears every `[Debug] ProfileSummarySec` seconds (10 by default) and at exit if more frames have run.

`objects.prefetch` is the once-per-frame pass that queues sprite animations for background decoding before the object
lists draw. `draw.objects` has finer zones. `objects.cull` is the visibility test of each moving object,
`objects.draw.moving` and `objects.draw.static` the `Draw` call of guests, staff and vehicles against buildings and
scenery, and `sprite.blit` and `sprite.blit.scaled` the blit of one sprite plane after its frame is loaded (`sprite.load`).
These zones are entered once per object, so their totals count every entry, but the trace lists only entries of 0.5 ms or
more.

Within `sprite.load`, `sprite.decode` measures synchronous sheet reads, decoding and frame encoding. `sprite.install`
measures allocating and copying decoded frame data into the animation cache, and `sprite.prefetch_wait` measures
how long the game thread waits for a worker already decoding that animation. The worker's `sprite.decode` time
overlaps the wait, so use the game thread's zones to calculate the frame cost. In the browser's single-threaded
prefetch mode, `sprite.prefetch_pump` measures the post-present incremental decoding slice on the game thread.

Set `[Debug] ProfileTraceFrames` to a value from 1 to 600 to capture the first game frames after startup.
The game writes `openbeach-profile.json` next to its log when the span completes, or at normal exit for a shorter
run. Open it in [Perfetto](https://ui.perfetto.dev/) and zoom in on a frame to see the nested work. Sprite prefetch
decoding appears on a separate track, shared by all workers. In the browser, that work runs on the game thread after
present. The trace is bounded to 1,024 zone events per frame and the most recent 4,096 completed prefetch events.

For a scripted frame trace, use the windowed host and `await frames <count>` after camera and zoom commands.
The `step` command advances the scripted benchmark frames and bypasses the profiler's real-time loop.

On the web, set `Module.profileFrames = 300` in the developer console before clicking **Start**, then call
`Module.downloadProfile()` after the requested frames have run. The trace timestamps also show the gaps
between animation callbacks. Use Windows Performance Recorder and Windows Performance Analyzer (or
Superluminal) on Windows, `perf` on Linux, or the Performance tab in browser DevTools to investigate a zone
outside the engine's instrumentation.

For scenario starts and save loads, capture the transition from the menu into the first gameplay frame.
`load.world` includes the island image read and decode (`load.map_planes`), map block assembly
(`load.map_blocks`) and world setup. `load.progress` measures loading-screen presents, including
those inside block assembly. The renderer waits at least 33 ms between loading-screen presents, with an
immediate present when progress reaches 100%.
`load.gameplay_gui` measures gameplay layout loading. `load.save_prepare` covers save reading and validation,
and `load.save_restore` covers restoring world state. The first gameplay draw can also include
`sprite.load` and `sprite.decode` for newly visible objects.

## Scripted benchmarks

Use the same script, pack, mods, save, resolution and machine when comparing builds. Start the script with
`seed 1` and `fixed-dt 0.02`, then boot or load a save and `await gameplay`. Keep setup and warm-up steps
outside the measured phases. Each `bench-begin <phase>` / `bench-end` pair measures every frame advanced
by `step` between them. Use a unique name per phase with letters, digits, underscores or hyphens.

```text
seed 1
fixed-dt 0.02
boot-gameplay scenario 1
await gameplay
spawn-guests 100
step 60
bench-begin idle
step 120
bench-end
bench-begin pan
camera 15% 20%
step 15
camera 25% 25%
step 15
camera 35% 30%
step 15
bench-end
bench-begin zoom
zoom 0
step 60
bench-end
world-hash
quit
```

`camera` accepts pixel coordinates or two percentages of the map dimensions. The camera still clamps to the
playable view. Build a denser scene with `spawn-building` and `spawn-staff`, or replace `boot-gameplay` with
`load-obl-save <path>` followed by `await world-loaded` for an OpenBeach save. Relative save paths start
in the game directory. For a click phase on the windowed host, use `move <x> <y>`, `step 3`, `down 0`, `step 6`, `up 0`
and `step` again. Pick coordinates for the scene and resolution being tested. These commands fix the number
of frames given to the press and release. The headless host refuses pointer and GUI commands, so use phases
without them when measuring the same workload on both hosts.

Each phase logs the number of measured frames, nearest-rank p50/p95/p99, maximum and number of hitches.
The hitch threshold follows the profiler setting. Each `bench-zone` line gives one inclusive zone total for
the phase in milliseconds. Windowed steps update, draw and present each measured frame. Headless steps
skip regular rendering and keep the transition renders required for script state changes. Wall times exclude
time spent advancing the script and writing world-hash snapshots. The tools turn off the frame cap and the
ordinary profiler. When launching the game directly, use `--max-fps 0` for unpaced measurements.

Run the game from a dedicated game directory containing the pack and any saves and mods the scene needs.
The runner restores the settings and campaign progress files between runs. Use scripts that only read saves.
Point `--exe` at each build and keep the results in separate files.

```powershell
./tools/bench.ps1 run scene.txt --exe before/OpenBeach.exe --runs 5 --output run/bench/before.json
./tools/bench.ps1 run scene.txt --exe after/OpenBeach.exe --runs 5 --output run/bench/after.json
./tools/bench.ps1 compare run/bench/before.json run/bench/after.json
```

```bash
bash tools/bench.sh run scene.txt --exe build/linux-sim-x64/bin/OpenBeach --output run/bench/windowed.json
bash tools/bench.sh run scene.txt --exe build/linux-sim-x64/bin/obl-sim --headless --output run/bench/headless.json
bash tools/bench.sh compare run/bench/headless.json run/bench/windowed.json
```

`--game-dir` overrides `run/`, and `--pack l0` selects the small public test pack for a smoke run.
Results default to `run/bench/<script>-<mode>.json`. The comparison takes the median of each metric over
the runs and checks that the script, phase frame counts, hitch thresholds and any world hash checkpoints
match. Windowed versus headless timings show the extra work of presentation. Use an explicit final
`world-hash` checkpoint to check that the builds did the same work. Timings depend on the host and have
no test thresholds.
