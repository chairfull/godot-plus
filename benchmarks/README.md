# Benchmarks

The court every patch is tried in. Synthetic, self-contained, no
external assets.

```
python3 tools/bench.py --bench crowd \
  --bin stock=./godot-stock --bin plus=./godot-plus
```

- Same machine, same scene: stock vs godot-plus. Never compare
  numbers across machines. Record hardware/driver/commit with results.
- 600 frames after 60 warmup by default; mean + p95, not best fps.
- Rendering run by default. `--headless` is CI smoke only — dummy
  renderer numbers mean nothing.
- Runs self-time-out; a missing BENCH line fails the run.

Each scene prints one line:

```
BENCH {"scene": "crowd", "frames": 600, "mean_ms": 12.4, "p95_ms": 15.1, "draw_calls": 201}
```

## Scenes

- `crowd` — 200 animated actors. v0 proxy: scene-tree + draw-call
  cost only, no skinning yet. Real skinned characters land with the
  character-runtime slice; until then this number is a floor, not
  the character cost.
- `interior` — enclosed room, 64 omni lights.
- `overdraw` — ~2000 layered transparent quads.
- `closeup` — one hero filling the frame.
- `boot` — empty scene; harness/boot smoke.
