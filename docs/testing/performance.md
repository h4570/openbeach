# Frame profiling

Enable the profiler with `[Debug] Profile=1` in the game directory's `openbeach.ini`, or launch with
`OBL_PROFILE=1`. The profiler measures the windowed game loop, from event pumping through the frame limiter.
It uses wall-clock time and leaves simulation time and replay commands alone.

`openbeach.log` reports frames longer than `[Debug] ProfileHitchMs`. The default (`0`) is two frame periods at
`[Display] MaxFps`, or about 33 ms when uncapped. Each hitch lists up to five zones. Zone times are inclusive,
so `draw.objects` can include time also reported as `sprite.decode`. `limiter.wait` is intentional idle time.
The summary gives nearest-rank p50/p95/p99, maximum frame time and hitch count for the last 300 frames.
It appears every `[Debug] ProfileSummarySec` seconds (10 by default) and at exit if more frames have run.

Set `[Debug] ProfileTraceFrames` to a value from 1 to 600 to capture the first game frames after startup.
The game writes `openbeach-profile.json` next to its log when the span completes, or at normal exit for a shorter
run. Open it in [Perfetto](https://ui.perfetto.dev/) and zoom in on a frame to see the nested work. On handheld
builds the sprite prefetch worker appears on its own track. The trace is bounded to 1,024 zone events per frame
and the most recent 4,096 completed worker events.

On the web, set `Module.profileFrames = 300` in the developer console before clicking **Start**, then call
`Module.downloadProfile()` after the requested frames have run. The trace timestamps also show the gaps
between animation callbacks. Use Windows Performance Recorder and Windows Performance Analyzer (or
Superluminal) on Windows, `perf` on Linux, or the Performance tab in browser DevTools to investigate a zone
outside the engine's instrumentation.
