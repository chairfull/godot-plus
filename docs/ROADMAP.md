# Roadmap

Slices in order. Each: patch + benchmark + verdict. A slice that
misses its number gets dropped, not defended.

## 0. Baseline

CI builds the pinned base, unpatched (Linux, runtime + headless import
path). Bench harness and first scenes land; stock numbers recorded.
Nothing else counts until this exists.

Scenes: crowd of animated characters, many-lights interior,
overdraw/foliage field, hero character close-up, cold boot + import.

## 1. Agent runtime

Fast, quiet, headless: boot, import and run with structured output and
timeouts; editor-only weight out of the runtime path. Judged on
boot-to-first-frame and import time, not fps. Binary size and CI
build time are tracked numbers too: build profile + module culling,
LTO, ccache — measured, like everything else.

Exists: `tools/boot_bench.py` (cold boot-to-exit + cold import,
BENCH lines, hard timeouts); ccache in CI. Next: stock numbers from
the baseline artifact, then the first patch against whichever of
boot/import/editor-weight is fattest.

## 2. Character runtime

Bypass the scene-tree hot paths for characters: flat binary character
assets (no runtime glTF parsing), SoA rig evaluation, sparse
blendshapes, exact motion vectors. Prototype as a GDExtension first;
only what proves out becomes an engine patch. Judged on the crowd
scene: characters per millisecond.

## 3. Visibility-first rendering

Shade what is visible, once: cluster/meshlet culling (frustum,
backface, Hi-Z) and a visibility pass before expensive shading.
Judged on overdraw and interior scenes.

## 4. Hair

Strand hair done the visibility-first way: guide-curve solver,
width-preserving distance tiers, ribbon shadow proxies for point
lights, baked openness. Judged on the close-up scene and on how
cheap the far tiers get — crowds matter more than heroes.

## 5. Light linking

Per-actor/per-channel light linking for close-ups and many-lights
interiors. Judged on the interior scene.

## Graduation / kill criteria

- Graduate to a full source tree when `git am` rebases stop being
  cheap or patches stop being individually droppable.
- Kill a slice when its benchmark win is within noise, only exists on
  flagship hardware, or costs more rebase pain than it returns.
- Porting a real game here is a later, separate decision, made on
  these numbers — not before.
