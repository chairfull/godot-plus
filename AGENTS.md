# AGENTS.md

Rules for agents working in this repo.

- **CLI first, always.** Import, run, test, benchmark from the command
  line, headless where possible. Never require opening the editor.
  Editor UI work is out of scope unless it blocks a headless path.
- **No number, no patch.** Every slice lands with a benchmark result:
  stock vs godot-plus, same machine, same scene, from `benchmarks/`.
  "Should be faster" is not a result.
- **One slice per patch.** Numbered, in `patches/`, applied with
  `git am` onto the commit in `base.txt`. A patch that cannot be
  dropped cleanly is too big.
- **Stock-compatible by default.** Project and scene formats stay
  readable by stock Godot. Breaking that is a deliberate, documented
  decision with a migration path, never a side effect.
- **Low-end floor.** Optimise for weak GPUs and old CPUs, with quality
  tiers that scale up — not for flagship hardware. A win that only
  exists on a new GPU is not a win here.
- **Everything self-times-out.** Builds, imports, test and bench runs
  carry a timeout and print partial results instead of hanging.
- **Machine-readable output.** Tools print one JSON object per result
  line (see `benchmarks/README.md`), then a short human summary.
- **Show, don't tell.** Prefer showing over telling in anything
  designed here — tools, benchmarks, docs, demos. Keep labels and
  text to a minimum; let the thing speak for itself. Every line of
  text must fight for its existence.
- **Generic only.** This repo knows nothing about any specific game.
  Benchmark scenes are synthetic and self-contained; no external assets.
- **Rebase is a cost.** Prefer changes upstream might take, keep diffs
  narrow, and record in the patch message why each divergence exists.
