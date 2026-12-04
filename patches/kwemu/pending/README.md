# Pending kwemu patches

Patches that are written but not measured. `scripts/setup.sh` applies only `patches/kwemu/*.patch`, so a fresh build skips this folder.

- `0026-validation-epoch.patch`, `0027-validation-epoch-tests.patch`: the validation epoch (docs/validation-epoch.md). Its kernel half
  (port/osfmk-wasm/wasm_pmap.c, wasm_user.c) and these patches are on branch `jit-steps` (805d97a), where they are built and measured.
- `0028-profile-counters.patch`: TLB/flush counters for the `-Dkwemu-stats` build only (work/profile/build-stats.sh, docs/profile-2026-12-04.md).

A patch moves up into `patches/kwemu/` when its branch is merged after measurement.
