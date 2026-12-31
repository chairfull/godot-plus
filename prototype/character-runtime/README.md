# character-runtime prototype

Sparse blendshapes + SoA rig FK + flat asset, standalone C++17, no engine
headers. Synthetic data, deterministic seed.

```
make test    # correctness + blob round-trip
make bench   # + timings, JSON lines (self-timeouting)
```

## Numbers

VM (AMD EPYC 9D25, shared vCPU), g++ 13.3, `-O2`, no `-march`.
Median of 5 repeats, ~250 ms each. Re-run before quoting elsewhere.

| | naive | this | |
|---|---|---|---|
| Blendshape storage, 20k verts × 37 targets | dense 8,880,000 B | CSR 535,752 B | **16.6× smaller** |
| Apply 8 weights (incl. base copy) | dense 0.281 ms/apply | CSR 0.017 ms/apply | **16.9× faster** |
| Rig FK, 500 chars × 65 bones | AoS 0.817 ms/frame | SoA 0.433 ms/frame | **1.9× faster** |
| Flat asset blob | — | 778,000 B | mmap, zero-copy |

Assumptions the numbers rest on: each target touches avg 4.52% of verts
(nnz=33,475, spatially coherent bumps); SoA is bone-major (all characters
per bone, elementwise inner loop); positions only, no normals.

Verified in `make test`: CSR vs dense max err 0; SoA vs AoS max element
err 7.2e-07, checksums agree; blob write → mmap → apply/FK from the
mapping, err 0.

## Flat asset (`.blob`, v1)

Little-endian. Fixed 128 B header, sections 16 B aligned, offsets in
header — point into the mapping, no parse copy.

```
[0,128)         header: magic "GPCR", version, header_size, vertex/target/
                nnz/bone counts, flags, total_size, payload_checksum
                (FNV-1a 64 over section bytes), 6 section offsets, reserved
base_pos        f32[verts*3]
row_ptr         u32[targets+1]     CSR over targets
indices         u32[nnz]
deltas          f32[nnz*3]
parents         i32[bones]         -1 = root, parent index < child index
bone_local      f32[bones*7]       t xyz, q xyzw — one pose; instances
                                   are runtime state, not asset data
```

Reader validates magic/version, alignment, section bounds, index/parent
ranges, checksum before exposing pointers.

## Does not prove

- Real-mesh sparsity (4.52% is assumed, not measured from an asset).
- GPU skinning, upload cost, normals/tangents, visibility culling.
- Animation sampling, IK, constraints, threading, cache-cold many-asset
  behaviour. One asset, warm cache, single thread.
- Anything about engine integration cost.

## Next

GDExtension wrapping these kernels + blob loader; same numbers against
stock in the `crowd`/`closeup` bench scenes, same machine. Then normals
in CSR, and sparsity measured from a real exported mesh.
