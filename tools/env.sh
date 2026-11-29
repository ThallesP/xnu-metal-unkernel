# Source me: environment for tri3.py / boot-iter.sh, given a work dir
# prepared by scripts/xnu-prepare.sh (W defaults to the repo's work/, setup.sh's
# default, else /tmp/e2e as in the cloud sessions).
ROOT=${ROOT:-$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)}
if [ -z "${W:-}" ]; then [ -d "$ROOT/work/xnu" ] && W=$ROOT/work || W=/tmp/e2e; fi
export W
if [ -z "${XNU_SRC:-}" ]; then [ -d "$W/xnu/osfmk" ] && XNU_SRC=$W/xnu || XNU_SRC=/tmp/xnu/src; fi
export XNU_SRC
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
# zig 0.16 from scripts/setup.sh's venv (when the system has no zig 0.16)
[ -x "$W/bin/zig" ] && case ":$PATH:" in *:"$W/bin":*) ;; *) export PATH=$W/bin:$PATH;; esac
# macOS: Homebrew's node@24 is keg-only
[ -d /opt/homebrew/opt/node@24/bin ] && case ":$PATH:" in *:/opt/homebrew/opt/node@24/bin:*) ;; *) export PATH=/opt/homebrew/opt/node@24/bin:$PATH;; esac
# binaryen's wasm-opt (Asyncify for context switches where JSPI is missing)
export WASM_OPT=${WASM_OPT:-$(command -v wasm-opt || ls "$W"/node_modules/.bin/wasm-opt /tmp/bn/node_modules/.bin/wasm-opt 2>/dev/null | head -1)}
# HFS (apple-oss-distributions/hfs core/), built into the kernel as a "kext" component (tri3.py)
export HFS_SRC=${HFS_SRC:-$(ls -d "$ROOT/work/hfs" /tmp/hfs-src 2>/dev/null | head -1)}
export XNU_KEXT_FLAGS=${XNU_KEXT_FLAGS:-"-include $HFS_SRC/core/kext-config.h -I$HFS_SRC/core -I$ROOT/port/include/external -DIOMallocDataShareable=IOMallocDataSharable -DIOFreeDataShareable=IOFreeDataSharable"}
# libpthread kern/ (apple-oss-distributions/libpthread, pinned in setup.sh): the
# pthread kext, built into the kernel as tri3.py's "pthread" component with
# kext.xcconfig's defines; a kext has its own symbol namespace, so the two
# names it shares with the kernel (same meaning) are renamed
export PTHREAD_SRC=${PTHREAD_SRC:-$W/libpthread}
export XNU_PTHREAD_FLAGS=${XNU_PTHREAD_FLAGS:-"-iquote $PTHREAD_SRC -idirafter $PTHREAD_SRC/private -idirafter $PTHREAD_SRC/include -idirafter $ROOT/port/include/external -D__PTHREAD_EXPOSE_INTERNALS__ -DABSOLUTETIME_SCALAR_TYPE -DNEEDS_SCHED_CALL_T -Wno-int-conversion -Dpthread_kern=pthread_kext_kern -Dcurrent_uthread=pthread_kext_current_uthread"}
# libdispatch's firehose_buffer.c, built into the kernel (Apple links it as
# libfirehose_kernel.a): the kernel half of os_log, which logd maps
export XNU_FIREHOSE_FLAGS=${XNU_FIREHOSE_FLAGS:-"-iquote $W/libdispatch/src/firehose -I$XNU_SRC/libkern/firehose -DOS_FIREHOSE_SPI=1"}
