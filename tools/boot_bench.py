#!/usr/bin/env python3
"""Measure cold boot-to-exit and headless import wall time.

Usage:
    boot_bench.py --bin ./godot-plus [--repeats 5] [--timeout 120]
                  [--frames 10] [--project benchmarks]

Boot:    <bin> --headless --path <project> -- --bench=boot
         --frames=N --warmup=0, timed spawn-to-exit. The run must
         print its BENCH line or it counts as failed.
Import:  <bin> --headless --import --path <project>, timed
         spawn-to-exit, with <project>/.godot cleared before every
         repeat so each run imports from a cold project state.
         (The benchmark project has no assets, so this number is
         mostly editor startup -- which is the point.)

Prints one BENCH {json} line per scene (frames = repeats), then a
short human summary. Headless = dummy renderer: harness numbers,
not GPU numbers. Exit code is non-zero if any run fails or times
out; partial results still print.
"""

import argparse
import json
import math
import os
import shutil
import subprocess
import sys
import time


def timed_run(cmd: list[str], timeout: float) -> tuple[float, str, str | None]:
    """Return (elapsed_ms, stdout, error)."""
    start = time.perf_counter()
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True,
                              timeout=timeout)
    except subprocess.TimeoutExpired as e:
        out = e.stdout.decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
        return (time.perf_counter() - start) * 1000.0, out, f"timeout after {timeout}s"
    except OSError as e:
        return (time.perf_counter() - start) * 1000.0, "", str(e)
    elapsed = (time.perf_counter() - start) * 1000.0
    if proc.returncode != 0:
        return elapsed, proc.stdout, f"exit {proc.returncode}: {proc.stderr.strip()[-300:]}"
    return elapsed, proc.stdout, None


def has_bench_line(stdout: str, scene: str) -> bool:
    for line in stdout.splitlines():
        line = line.strip()
        if not line.startswith("BENCH "):
            continue
        try:
            if json.loads(line[len("BENCH "):]).get("scene") == scene:
                return True
        except json.JSONDecodeError:
            continue
    return False


def stats(scene: str, runs_ms: list[float]) -> dict:
    ordered = sorted(runs_ms)
    p95 = ordered[max(0, math.ceil(0.95 * len(ordered)) - 1)]
    return {
        "scene": scene,
        "frames": len(runs_ms),
        "mean_ms": round(sum(runs_ms) / len(runs_ms), 3),
        "p95_ms": round(p95, 3),
        "min_ms": round(ordered[0], 3),
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bin", required=True, help="Godot binary to measure")
    ap.add_argument("--repeats", type=int, default=5)
    ap.add_argument("--timeout", type=float, default=120.0,
                    help="hard timeout per run, seconds")
    ap.add_argument("--frames", type=int, default=10,
                    help="boot scene frames before exit")
    ap.add_argument("--project", default="benchmarks")
    args = ap.parse_args()
    if args.repeats < 1:
        print("--repeats must be >= 1", file=sys.stderr)
        return 2

    project = args.project
    if not os.path.isdir(project):
        # Allow running from anywhere: fall back to repo benchmarks/.
        repo_project = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                    "..", project)
        if os.path.isdir(repo_project):
            project = os.path.normpath(repo_project)
    if not os.path.isdir(project):
        print(f"project not found: {args.project}", file=sys.stderr)
        return 2

    failures: list[str] = []

    boot_ms: list[float] = []
    for i in range(args.repeats):
        cmd = [args.bin, "--headless", "--path", project, "--",
               "--bench=boot", f"--frames={args.frames}", "--warmup=0"]
        elapsed, out, error = timed_run(cmd, args.timeout)
        if error is None and not has_bench_line(out, "boot"):
            error = "no BENCH boot line"
        if error:
            failures.append(f"boot run {i + 1}: {error}")
        else:
            boot_ms.append(elapsed)

    import_ms: list[float] = []
    for i in range(args.repeats):
        shutil.rmtree(os.path.join(project, ".godot"), ignore_errors=True)
        cmd = [args.bin, "--headless", "--import", "--path", project]
        elapsed, _out, error = timed_run(cmd, args.timeout)
        if error:
            failures.append(f"import run {i + 1}: {error}")
        else:
            import_ms.append(elapsed)

    results = []
    if boot_ms:
        results.append(stats("boot", boot_ms))
    if import_ms:
        results.append(stats("import", import_ms))
    for r in results:
        print("BENCH " + json.dumps(r))
    for r in results:
        print(f"{r['scene']:<7} mean {r['mean_ms']:.1f} ms  "
              f"p95 {r['p95_ms']:.1f} ms  min {r['min_ms']:.1f} ms  "
              f"({r['frames']} runs, headless/dummy renderer)")
    if import_ms:
        print("import: .godot cleared before each run (cold project "
              "state); no assets, so this is mostly editor startup")
    for f in failures:
        print(f, file=sys.stderr)
    return 1 if failures or len(results) < 2 else 0


if __name__ == "__main__":
    sys.exit(main())
