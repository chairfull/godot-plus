# Patches

The breakoff, as a numbered patch series applied in order with
`git am` onto the upstream commit in `../base.txt`.

- One slice per patch; the filename says what it does.
- The commit message records: why, the benchmark result (stock vs
  patched, machine included), and what dropping it would lose.
- Editor-UI patches do not belong here. Runtime and headless paths do.
- If a patch stops applying after a base bump, that is a finding:
  fix it, shrink it, or drop it — in that order of preference.
