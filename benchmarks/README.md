# Benchmarks

The court every patch is tried in.

## Protocol

- Same machine, same scene, same settings: stock binary vs
  godot-plus binary. Never compare numbers across machines.
- Fixed frame count after a warmup; report mean and p95 frame time,
  not best fps.
- Record hardware, driver, resolution and binary commit with every
  result. A number without its machine is an anecdote.
- Runs self-time-out and still print what they measured.

## Output contract

A bench scene prints exactly one line per result:

```
BENCH {"scene": "crowd", "frames": 600, "mean_ms": 12.4, "p95_ms": 15.1}
```

`tools/bench.py` runs a scene under one or two binaries, parses those
lines, and prints the comparison. Extra keys are allowed; `scene`,
`frames`, `mean_ms` and `p95_ms` are required.

## Scenes (slice 0)

- `crowd` — many animated characters; character-runtime cost.
- `interior` — many small lights in enclosed rooms; light cost.
- `overdraw` — dense layered geometry/foliage; fragment cost.
- `closeup` — one hero character filling the frame; hair/skin cost.
- `boot` — cold start to first frame, and headless import time.

Synthetic and self-contained: no external assets, no game content.
