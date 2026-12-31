# Research

Bibliography for the slices in ROADMAP.md. This repo is public, so it
keeps citations, links and our own notes — never paper PDFs. Local
copies, if any, live in the gitignored `research/` folder.

## Hair shading (slice 4)

- Kajiya & Kay 1989, "Rendering Fur with Three Dimensional Textures".
  The tangent-cylinder starting point.
- Marschner et al. 2003, "Light Scattering from Human Hair Fibers".
  R / TT / TRT lobes, tilted cuticle scales. Still the shape of every
  model since.
- Zinke et al. 2008, "Dual Scattering Approximation for Fast Multiple
  Scattering in Hair". Front/back attenuation + local scattering;
  what makes light hair work in real time.
- d'Eon et al. 2011, "An Energy-Conserving Hair Reflectance Model".
  Absorption from melanin concentration.
- Chiang et al. 2016, "A Practical and Controllable Hair and Fur
  Model for Production Path Tracing" (Disney). The production
  baseline most engines adapt.
- Huang et al. 2022, elliptical microfacet GGX hair. Better glints
  than circular lobes; assumes path-traced multi-scattering, so pair
  with dual scattering in real time.
- Huang et al., aggregated elliptical far-field hair LODs, EGSR 2025.
  https://arxiv.org/abs/2405.10565

## Hair visibility and shadows (slices 3-4)

- Lokovic & Veach 2000, "Deep Shadow Maps"; Yuksel & Tariq 2010,
  deep opacity maps. Opacity slabs instead of binary shadow maps for
  sub-pixel fibres.
- Tafuri, Frostbite hair, SIGGRAPH 2019.
  https://advances.realtimerendering.com/s2019/index.htm
  Visibility first, shade survivors once — the recipe this project
  follows.
- Kulikov, MachineGames hair (Indiana Jones and the Great Circle),
  SIGGRAPH 2025.
  https://advances.realtimerendering.com/s2025/content/2025-08-10/index.html
- AMD TressFX 2013 and UE5 Groom: prior art for strand simulation
  and groom LODs; per-pixel linked lists are the cautionary tale.

## Hair / cloth simulation (slice 4)

- Guide-curve + wisp skinning (Plante; FTL/XPBD chains): simulate
  hundreds of inextensible guides, skin tens of thousands of child
  strands from them. Scalp-anchored delta skinning to stop root drift.
- NeDO, Neural Deformable Optimizer (Meta).
  https://arxiv.org/abs/2612.31513
  https://ai.meta.com/research/publications/neural-deformable-optimizer/
  Strong for cloth; reported too slow/stretchy for guide hair at
  60 fps in at least one public comparison — benchmark before use.

## Character runtime (slice 2)

- OpenRigLogic (MIT): rig evaluation reference.
- SoA rig evaluation, sparse CSR blendshapes, flat binary character
  assets: engine-design choices, judged by the crowd benchmark
  rather than by citation.

## Tooling watch

- FTLC (Rysana): whole-program C/C++ compiler, independently measured
  ~41x faster builds than GCC, runtime roughly par. No shared
  libraries, `dlopen` returns null, rejects prebuilt objects — so it
  cannot build the engine (Vulkan/X11/GDExtension are dynamic).
  Possible use: standalone static tools/bakers, and fast compile-check
  of self-contained runtime code in the agent loop. Revisit if it
  gains dynamic linking.
- Blood (Anomaly): agent-first systems language, tiny binaries, fast
  incremental checks. Pre-alpha, Haswell/Zen CPU floor. Possible use:
  our own small tools. Not an engine language.

## Field report that prompted this

- Jetha Chan, "100,000 Strands of Real-Time Hair on a Mid-Range GPU",
  X article, 2026-12-31. A private Godot fork (Tarragon) doing
  visibility-first strand hair, a C++ character runtime bypassing
  scene-tree hot paths, meshlet culling and per-actor light linking.
  One hero character on an RTX 5060 Ti; crowds unproven. We take the
  techniques, not the numbers: ours get measured on weak hardware.
