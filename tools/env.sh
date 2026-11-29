# Source me: environment for tri3.py / boot-iter.sh, given a work dir
# prepared by scripts/xnu-prepare.sh (W defaults to /tmp/e2e).
W=${W:-/tmp/e2e}
ROOT=${ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}
export XNU_SRC=${XNU_SRC:-/tmp/xnu/src}
export XNU_GEN=${XNU_GEN:-$W/xnugen}
export XNU_COMPAT=${XNU_COMPAT:-$ROOT/port/include/wasm_compat.h}
export XNU_EXTRA_INC=${XNU_EXTRA_INC:-$W/puredarwin/src/Kernel/xnu/EXTERNAL_HEADERS:$W/libdispatch:$W/droidvm/k27/iig/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT}
# LLVM 18 (system clang): its wasm64 output uses a 32-bit table, which Node 22 can run
# (macOS: Apple's clang has no WebAssembly backend; use Homebrew's llvm@18)
for _cc in /opt/homebrew/opt/llvm@18/bin/clang /usr/local/opt/llvm@18/bin/clang; do
  [ -z "${XNU_CC:-}" ] && [ -x "$_cc" ] && export XNU_CC=$_cc
done
export XNU_CC=${XNU_CC:-clang}
export XNU_CC_INCLUDE=${XNU_CC_INCLUDE:-$($XNU_CC -print-resource-dir)/include}
# macOS: Homebrew's node@24 is keg-only
[ -d /opt/homebrew/opt/node@24/bin ] && case ":$PATH:" in *:/opt/homebrew/opt/node@24/bin:*) ;; *) export PATH=/opt/homebrew/opt/node@24/bin:$PATH;; esac
# binaryen's wasm-opt (Asyncify for context switches where JSPI is missing)
export WASM_OPT=${WASM_OPT:-$(command -v wasm-opt || ls "$W"/node_modules/.bin/wasm-opt /tmp/bn/node_modules/.bin/wasm-opt 2>/dev/null | head -1)}
# HFS (apple-oss-distributions/hfs core/), built into the kernel as a "kext" component (tri3.py)
export HFS_SRC=${HFS_SRC:-$(ls -d "$ROOT/work/hfs" /tmp/hfs-src 2>/dev/null | head -1)}
export XNU_KEXT_FLAGS=${XNU_KEXT_FLAGS:-"-include $HFS_SRC/core/kext-config.h -I$HFS_SRC/core -I$ROOT/port/include/external -DIOMallocDataShareable=IOMallocDataSharable -DIOFreeDataShareable=IOFreeDataSharable"}
