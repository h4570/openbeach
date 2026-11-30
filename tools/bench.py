#!/usr/bin/env python3
"""Run a fixed-step OpenBeach benchmark or compare two JSON benchmark results."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
from statistics import median
import subprocess
import sys


DEFAULT_GAME = Path(__file__).resolve().parents[1] / "run"
METRICS = ("p50_ms", "p95_ms", "p99_ms", "max_ms", "hitches")


def read_reports(log):
    phases = {}
    hashes = []
    completed = False
    for line in log.splitlines():
        _, marker, message = line.partition("autotest: ")
        if not marker:
            continue
        if message.startswith(("FAILED ", "aborted ")):
            raise ValueError(message)
        if message == "completed":
            completed = True
        kind, _, body = message.partition(" ")
        if kind not in {"bench", "bench-zone", "world-hash"}:
            continue
        fields = dict(word.split("=", 1) for word in body.split() if "=" in word)
        if kind == "bench":
            phase = fields["phase"]
            if phase in phases:
                raise ValueError(f"duplicate benchmark phase {phase}")
            phases[phase] = {
                "phase": phase,
                "frames": int(fields["frames"]),
                "hitches": int(fields["hitches"]),
                **{key: float(fields[key]) for key in (*METRICS[:-1], "hitch_ms")},
                "zones_ms": {},
            }
        elif kind == "bench-zone":
            phases[fields["phase"]]["zones_ms"][fields["zone"]] = float(fields["total_ms"])
        elif re.fullmatch("[0-9a-f]{16}", fields.get("hash", "")):
            hashes.append(fields["hash"])
    if not completed or not phases:
        raise ValueError("expected a completed script with at least one benchmark phase")
    return {"phases": list(phases.values()), "world_hashes": hashes}


def workload(run):
    return [(p["phase"], p["frames"], p["hitch_ms"]) for p in run["phases"]], run["world_hashes"]


def check_workload(before, after):
    before_phases, before_hashes = workload(before)
    after_phases, after_hashes = workload(after)
    if before_phases != after_phases:
        raise ValueError("benchmark phases, frame counts or hitch thresholds differ")
    if before_hashes != after_hashes:
        raise ValueError("world hash checkpoints differ")


def run_benchmark(args):
    game = args.game_dir.resolve(strict=True)
    exe = args.exe.resolve(strict=True)
    script = args.script.resolve(strict=True)
    if args.runs < 1 or args.timeout < 1:
        raise ValueError("runs and timeout must be positive")
    env = dict(os.environ, OBL_HIDDEN="1", OBL_MAXFPS="0", OBL_PROFILE="0", OBL_KEEP_SAVES="1")
    for key in ("OBL_SCRIPT", "OBL_HEADLESS"):
        env.pop(key, None)
    if args.pack:
        env["OBL_PACK"] = args.pack
    if os.name != "nt":
        env.setdefault("SDL_AUDIODRIVER", "dummy")
    command = [str(exe), "--game-dir", str(game)]
    if os.name == "nt":
        # Launch the game process itself so a timeout also stops the host.
        command += ["--standalone-host"]
        env["OBL_SCRIPT"] = str(script)
        if args.headless:
            env["OBL_HEADLESS"] = str(script)
    else:
        command += ["--headless" if args.headless else "--script", str(script)]

    log = game / "openbeach.log"
    state = {game / name: None for name in ("BeachLife.ini", "openbeach.ini", "progress.json")}
    for path in state:
        if path.exists():
            state[path] = path.read_bytes()
    result = {
        "version": 1,
        "script": script.name,
        "script_sha256": hashlib.sha256(script.read_bytes()).hexdigest(),
        "headless": args.headless,
        "runs": [],
    }
    for i in range(args.runs):
        offset = log.stat().st_size if log.exists() else 0
        try:
            process = subprocess.run(command, cwd=game, env=env, timeout=args.timeout, stdout=subprocess.DEVNULL)
            if process.returncode:
                raise ValueError(f"game exited with code {process.returncode}")
            with log.open("rb") as stream:
                stream.seek(offset)
                run = read_reports(stream.read().decode("utf-8", errors="replace"))
            if result["runs"]:
                check_workload(result["runs"][0], run)
            result["runs"].append(run)
        except (KeyError, OSError, ValueError, subprocess.TimeoutExpired) as error:
            raise ValueError(f"run {i + 1}: {error}. See {log}") from error
        finally:
            for path, contents in state.items():
                if contents is None:
                    path.unlink(missing_ok=True)
                elif not path.exists() or path.read_bytes() != contents:
                    path.write_bytes(contents)
    out = args.output
    if out is None:
        mode = "headless" if args.headless else "windowed"
        out = DEFAULT_GAME / "bench" / f"{script.stem}-{mode}.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(out)


def compare_results(args):
    before, after = (json.loads(path.read_text(encoding="utf-8")) for path in (args.before, args.after))
    if before["version"] != 1 or after["version"] != 1:
        raise ValueError("unsupported benchmark result version")
    if before["script_sha256"] != after["script_sha256"]:
        raise ValueError("benchmark scripts differ")
    old_runs, new_runs = before["runs"], after["runs"]
    reference = old_runs[0]
    for run in old_runs + new_runs:
        check_workload(reference, run)

    old_mode = "headless" if before["headless"] else "windowed"
    new_mode = "headless" if after["headless"] else "windowed"
    print(f"{args.before} ({len(old_runs)} {old_mode} runs) -> {args.after} ({len(new_runs)} {new_mode} runs)")
    print(f"{'Phase':<20} {'Metric':<28} {'Before':>12} {'After':>12} {'Change':>10}")

    def row(phase, metric, old, new):
        change = f"{(new - old) / old:+.1%}" if old else "-"
        print(f"{phase:<20} {metric:<28} {old:>12.3f} {new:>12.3f} {change:>10}")

    for i, phase in enumerate(reference["phases"]):
        old_phases = [run["phases"][i] for run in old_runs]
        new_phases = [run["phases"][i] for run in new_runs]
        for metric in METRICS:
            row(phase["phase"], metric, median(p[metric] for p in old_phases), median(p[metric] for p in new_phases))
        zones = sorted({zone for p in old_phases + new_phases for zone in p["zones_ms"]})
        for zone in zones:
            row(phase["phase"], zone + " ms", median(p["zones_ms"].get(zone, 0) for p in old_phases),
                median(p["zones_ms"].get(zone, 0) for p in new_phases))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(required=True)
    run = sub.add_parser("run", help="measure a script repeatedly")
    run.add_argument("script", type=Path)
    run.add_argument("--exe", type=Path, required=True, help="OpenBeach or obl-sim (headless only)")
    run.add_argument("--game-dir", type=Path, default=DEFAULT_GAME)
    run.add_argument("--headless", action="store_true")
    run.add_argument("--pack", help="override OBL_PACK")
    run.add_argument("--runs", type=int, default=5)
    run.add_argument("--timeout", type=int, default=300, help="seconds per run")
    run.add_argument("--output", type=Path)
    run.set_defaults(action=run_benchmark)
    compare = sub.add_parser("compare", help="compare medians across runs")
    compare.add_argument("before", type=Path)
    compare.add_argument("after", type=Path)
    compare.set_defaults(action=compare_results)
    args = parser.parse_args()
    try:
        args.action(args)
    except (IndexError, KeyError, OSError, ValueError) as error:
        print(f"benchmark: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
