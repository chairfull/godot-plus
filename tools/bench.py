#!/usr/bin/env python3
"""Run a benchmark scene under one or two Godot binaries and compare.

Usage:
    bench.py --scene benchmarks/crowd --bin stock=./godot-stock \
             [--bin plus=./godot-plus] [--timeout 300] [--extra "--flag"]

Each run is:  <bin> --headless --path <scene> <extra...>
The scene must print BENCH {json} lines (see benchmarks/README.md).
Exit code is non-zero if any run times out, crashes, or prints no
valid BENCH line -- a missing number is a failure, not a skip.
"""

import argparse
import json
import subprocess
import sys

REQUIRED = ("scene", "frames", "mean_ms", "p95_ms")


def run_one(binary: str, scene: str, timeout: float, extra: list[str]) -> dict:
    cmd = [binary, "--headless", "--path", scene, *extra]
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired as e:
        out = (e.stdout or b"").decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
        result = parse(out)
        result["_error"] = f"timeout after {timeout}s"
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
    ap.add_argument("--scene", required=True, help="bench project directory")
    ap.add_argument("--bin", action="append", required=True,
                    metavar="NAME=PATH", help="binary to test; repeat to compare")
    ap.add_argument("--timeout", type=float, default=300.0)
    ap.add_argument("--extra", default="", help="extra args passed to the binary")
    args = ap.parse_args()

    extra = args.extra.split() if args.extra else []
    runs: dict[str, dict] = {}
    failed = False
    for spec in args.bin:
        name, _, path = spec.partition("=")
        if not path:
            print(f"bad --bin {spec!r}, want NAME=PATH", file=sys.stderr)
            return 2
        runs[name] = run_one(path, args.scene, args.timeout, extra)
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
