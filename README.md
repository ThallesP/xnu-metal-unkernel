# xnu-wasm

Experimental: XNU, Apple's open-source kernel, compiled to WebAssembly, with
Darwin arm64e user space run by an emulated AArch64 CPU (kwemu, from
[unkernel](https://github.com/pithings/unkernel)) in a separate wasm module.

Status: feasibility spikes. See [agent-log.md](agent-log.md).

- `patches/kwemu/`: changes carried on a pinned unkernel (pointer authentication for arm64e, TPIDRRO_EL0)
- `tests/a64/`: AArch64 test guests for those changes
- `tools/xnu-triage/`: differential compile of XNU for arm64 vs wasm64
- `tools/xnu-gen/`, `tools/migcom/`: build XNU's generated inputs (MIG, config, syscalls) on Linux
- `tools/macho/`: build static arm64e Mach-O test binaries without Apple's toolchain
- `port/include/`, `patches/xnu/`: the wasm compatibility layer and XNU patches
- `scripts/setup.sh`: fetch pinned upstreams, apply kwemu patches, build, test
- `scripts/xnu-prepare.sh`: patch XNU and generate its build inputs

No Apple closed-source software is included or distributed. Users supply their own system disk.
