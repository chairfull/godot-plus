#!/usr/bin/env python3
"""Run a benchmark scene under one or two Godot binaries and compare.

Usage:
    bench.py --bench crowd --bin stock=./godot-stock \
             [--bin plus=./godot-plus] [--frames 600] [--warmup 60] \
             [--headless] [--timeout 300] [--project benchmarks]

Each run is:  <bin> [--headless] --path <project> -- --bench=<name> ...
Default is a rendering run (GPU benches need a real renderer);
--headless is for CI smoke tests. The scene must print BENCH {json}
lines (see benchmarks/README.md). Exit code is non-zero if any run
times out, crashes, or prints no valid BENCH line -- a missing
number is a failure, not a skip.
"""

import argparse
import json
import subprocess
import sys

REQUIRED = ("scene", "frames", "mean_ms", "p95_ms")


def run_one(binary: str, args) -> dict:
    cmd = [binary]
    if args.headless:
        cmd.append("--headless")
    cmd += ["--path", args.project, "--",
            f"--bench={args.bench}",
            f"--frames={args.frames}",
            f"--warmup={args.warmup}"]
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True,
                              timeout=args.timeout)
    except subprocess.TimeoutExpired as e:
        out = e.stdout.decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
        result = parse(out)
        result["_error"] = f"timeout after {args.timeout}s"
        return result
    result = parse(proc.stdout)
    if proc.returncode != 0:
        result["_error"] = f"exit {proc.returncode}: {proc.stderr.strip()[-300:]}"
    return result


def parse(stdout: str) -> dict:
    results = {}
    for line in stdout.splitlines():
        line = line.strip()
        if not line.startswith("BENCH "):
            continue
        try:
            data = json.loads(line[len("BENCH "):])
        except json.JSONDecodeError:
            continue
        if all(k in data for k in REQUIRED):
            results[data["scene"]] = data
    return results


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bench", required=True,
                    help="crowd | interior | overdraw | closeup | boot")
    ap.add_argument("--bin", action="append", required=True,
                    metavar="NAME=PATH", help="binary to test; repeat to compare")
    ap.add_argument("--frames", type=int, default=600)
    ap.add_argument("--warmup", type=int, default=60)
    ap.add_argument("--headless", action="store_true",
                    help="dummy renderer; CI smoke only, not GPU numbers")
    ap.add_argument("--timeout", type=float, default=300.0)
    ap.add_argument("--project", default="benchmarks")
    args = ap.parse_args()

    runs: dict[str, dict] = {}
    failed = False
    for spec in args.bin:
        name, _, path = spec.partition("=")
        if not path:
            print(f"bad --bin {spec!r}, want NAME=PATH", file=sys.stderr)
            return 2
        runs[name] = run_one(path, args)
        if "_error" in runs[name] or not any(k != "_error" for k in runs[name]):
            failed = True

    scenes = sorted({s for r in runs.values() for s in r if s != "_error"})
    names = list(runs)
    for scene in scenes:
        print(f"\n{scene}")
        base = None
        for name in names:
            data = runs[name].get(scene)
            if not data:
                print(f"  {name:<12} NO RESULT")
                continue
            delta = ""
            if base is None:
                base = data["mean_ms"]
            elif base:
                delta = f"  ({(data['mean_ms'] / base - 1) * 100:+.1f}% vs {names[0]})"
            print(f"  {name:<12} mean {data['mean_ms']:.2f} ms  "
                  f"p95 {data['p95_ms']:.2f} ms  frames {data['frames']}{delta}")
    for name in names:
        if "_error" in runs[name]:
            print(f"\n{name}: {runs[name]['_error']}", file=sys.stderr)
    if not scenes:
        print("\nno BENCH lines from any binary", file=sys.stderr)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
