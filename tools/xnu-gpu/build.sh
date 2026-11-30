#!/bin/bash
# The guest's Metal device: xnulinux's XnuCpuMetal.bundle (gpu/xnu-cpu-metal:
# Metal -> metal2vulkan -> Mesa lavapipe; GPL/MIT sources fetched, never
# committed) built for arm64 on this Mac, then relabeled arm64e by stage.sh.
# Needs: brew install meson ninja cmake pkgconf bison flex glslang zstd python3 llvm@22;
# brew unlink spirv-tools; rustup toolchain install 1.100.0 and
# nightly-2026-11-03-aarch64-apple-darwin --component rust-src. No Xcode.
# Skips the arm64e LLVM build (~40 min): kwemu runs PAC as NOPs, so arm64 code
# relabeled arm64e loads into arm64e processes (WindowServer).
#   tools/xnu-gpu/build.sh   -> work/xnulinux/gpu/xnu-cpu-metal/dist/XnuCpuMetal.bundle
set -euo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"; G="$REPO/work/xnulinux/gpu/xnu-cpu-metal"
cd "$REPO/work/xnulinux"
for p in "$REPO"/patches/xnulinux/*.patch; do   # each on its own: an older tree has the first ones already
	if git apply --check "$p" 2>/dev/null; then git apply "$p"
	elif ! git apply --reverse --check "$p" 2>/dev/null; then echo "build.sh: $p neither applies nor is applied" >&2; exit 1; fi
done
cd "$G"
sed 's|^git_at llvm-project|: git_at llvm-project|' scripts/fetch-sources.sh > scripts/.fetch-no-llvm.sh
bash scripts/.fetch-no-llvm.sh; rm -f scripts/.fetch-no-llvm.sh
for s in setup-deps build-vkloader-arm64e build-lavapipe build-m2v build-bundle; do echo "== $s"; bash "scripts/$s.sh"; done
