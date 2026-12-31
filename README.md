# godot-plus

A breakoff of Godot Engine, optimised first for agents, not for the editor.

Stock Godot assumes a human in the editor. This assumes a command line:
import, run, test and benchmark headlessly, with machine-readable output
and hard timeouts. Editor UI is not a goal; it may rot.

It is a sister engine to benchmark against, not a replacement (yet).
Projects stay stock-compatible until a measured slice deliberately breaks
that, with a migration path. If a change cannot show a number, it does
not land.

## Layout

- `base.txt` — pinned upstream Godot commit. Everything builds from it.
- `patches/` — the breakoff itself: one numbered patch per slice,
  applied in order with `git am`. Small enough to review, rebase, drop.
- `benchmarks/` — generic scenes + protocol. Every slice is judged here,
  stock binary vs godot-plus binary, same machine, same scene.
- `tools/` — bench runner and build helpers.
- `docs/ROADMAP.md` — slices, in order, with kill criteria.

When the patch stack stops being reviewable, this graduates to a full
source tree. Not before.

## Status

Slice 0: baseline. No patches yet — first we measure stock.
