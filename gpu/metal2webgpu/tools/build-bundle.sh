#!/bin/bash
# SPDX-License-Identifier: MIT
# The host-GPU XnuCpuMetal.bundle, built locally (docs/gpu-install.md section 1):
# xnulinux's plugin + our patches 0002 and 0003, linked against our libxnu_m2v.dylib alone
# (no lavapipe, Mesa, Vulkan loader or metal2vulkan), relabeled arm64e as
# stage-host-backend.sh does, ad-hoc signed.
#   gpu/metal2webgpu/tools/build-bundle.sh OUT          build into the new directory OUT
#   gpu/metal2webgpu/tools/build-bundle.sh --check DIR  check a bundle directory
# OUT gets: XnuCpuMetal.bundle/, XnuCpuMetal-bundle.tar.gz (+ .sha256: reproducible),
#           xnu-cpu-metal-src.tar.gz (+ .sha256: the plugin source, patch, our guest files,
#           this script, licenses). The same script, run from the unpacked source archive,
#           makes the same bundle. Needs: clang, a macOS SDK with IOGPU, python3, git (repo mode).
# Reads work/xnulinux through git only (b180a6a); writes nowhere but OUT and its own temp dir.
set -euo pipefail

XNULINUX_REV=b180a6a
ALLOW_RE='^(/System/|/usr/lib/|@rpath/libxnu_m2v\.dylib$)'

# ---------------------------------------------------------------- check
check_bundle() {
	local B=$1 bad=0 f l
	[ -d "$B/Contents/MacOS" ] || { echo "check: $B is not a bundle" >&2; return 1; }
	local files=()
	while IFS= read -r f; do files+=("$f"); done < <(find "$B" -type f \( -path '*/Contents/MacOS/*' -o -name '*.dylib' \) | sort)
	for f in "${files[@]}"; do
		while IFS= read -r l; do
			[[ $l =~ $ALLOW_RE ]] || { echo "check: $f links $l" >&2; bad=1; }
		done < <(otool -L "$f" | tail -n +2 | awk '{print $1}')
		codesign -dv "$f" >/dev/null 2>&1 || { echo "check: $f has no signature" >&2; bad=1; }
		codesign --verify "$f" 2>/dev/null || { echo "check: $f signature does not verify" >&2; bad=1; }
	done
	codesign --verify --deep --strict "$B" 2>/dev/null || { echo "check: bundle signature does not verify" >&2; bad=1; }
	# no build-machine path or account name anywhere in the bundle
	local pat
	for pat in /Users/ "$(id -un)" "$(basename "$HOME")"; do
		[ -n "$pat" ] || continue
		if grep -rqaF -- "$pat" "$B"; then echo "check: '$pat' appears in: $(grep -rlaF -- "$pat" "$B" | tr '\n' ' ')" >&2; bad=1; fi
	done
	[ $bad = 0 ] && echo "check: ok ($B: ${#files[@]} binaries; libraries only /System, /usr/lib and our dylib; signed; no /Users or account name)"
	return $bad
}
if [ "${1:-}" = --check ]; then check_bundle "$2"; exit $?; fi

[ $# = 1 ] || { echo "usage: $0 OUT | $0 --check DIR" >&2; exit 2; }
OUT=$1
[ ! -e "$OUT" ] || { echo "build-bundle: $OUT exists; give a new directory" >&2; exit 1; }
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
HERE="$(cd "$(dirname "$0")" && pwd)"
T=$(mktemp -d "${TMPDIR:-/tmp}/xnu-bundle.XXXXXX")
trap 'rm -rf "$T"' EXIT
export COPYFILE_DISABLE=1 LC_ALL=C TZ=UTC

# ---------------------------------------------------------------- the source tree (S)
# Layout, the same in the repo build and in the served archive:
#   build-bundle.sh relabel-arm64e.py NOTICE  patches/{0002,0003}-*.patch  plugin/{XnuCpuMetalPlugin.mm,XnuCpuMetalShim.h,Info.plist,xnu_m2v.h}
#   guest/{m2w_guest.c,m2w_proto.h,m2w_args.h}  LICENSES/{GPL-2.0-or-later.txt,BSD-2-Clause-Patent.txt,MIT.txt}
S=$T/xnu-cpu-metal-src
if [ -f "$HERE/plugin/XnuCpuMetalPlugin.mm" ]; then
	S=$HERE; SRC_CLEAN=1       # run from the unpacked source archive
else
	SRC_CLEAN=0
	REPO="$(cd "$HERE/../../.." && pwd)"
	X="$REPO/work/xnulinux"
	[ "$(git -C "$X" rev-parse --short=7 HEAD)" = "$XNULINUX_REV" ] || { echo "build-bundle: work/xnulinux is not at $XNULINUX_REV" >&2; exit 1; }
	P=gpu/xnu-cpu-metal/src
	mkdir -p "$S/plugin" "$S/guest" "$S/patches" "$S/LICENSES"
	g() { git -C "$X" show "$XNULINUX_REV:$1" > "$2"; }       # committed bytes, not the shared working tree
	g $P/xnu-cpu-metal-bundle/XnuCpuMetalPlugin.mm "$S/plugin/XnuCpuMetalPlugin.mm"
	g $P/xnu-cpu-metal-bundle/XnuCpuMetalShim.h "$S/plugin/XnuCpuMetalShim.h"
	g $P/xnu-cpu-metal-bundle/Info.plist "$S/plugin/Info.plist"
	g $P/xnu-m2v-bridge/include/xnu_m2v.h "$S/plugin/xnu_m2v.h"
	for l in GPL-2.0-or-later BSD-2-Clause-Patent MIT; do g LICENSES/$l.txt "$S/LICENSES/$l.txt"; done
	cp "$REPO"/patches/xnulinux/000[23]-*.patch "$S/patches/"
	cp "$REPO/gpu/metal2webgpu/guest/m2w_guest.c" "$REPO/gpu/metal2webgpu/guest/m2w_proto.h" "$REPO/gpu/metal2webgpu/guest/m2w_args.h" "$S/guest/"
	cp "$REPO/tools/xnu-gpu/relabel-arm64e.py" "$S/"
	cp "$HERE/build-bundle.sh" "$S/"
	cat > "$S/NOTICE" <<EOF
XnuCpuMetal.bundle (host-GPU build)

MacOS/XnuCpuMetal      xnulinux's XnuCpuMetal plugin (revision $XNULINUX_REV) with patch 0002 of xnu-wasm.
                       GPL-2.0-or-later; XnuCpuMetalShim.h BSD-2-Clause-Patent. Texts: LICENSES/.
Frameworks/libxnu_m2v.dylib   xnu-wasm's guest side of the host GPU protocol (guest/m2w_guest.c).
                       MIT (xnu-wasm's own code, offered under MIT so it combines with GPL-2.0).

The complete corresponding source, with the script that makes exactly this bundle (build-bundle.sh),
is the archive xnu-cpu-metal-src.tar.gz served beside this bundle. Nothing from Mesa, lavapipe,
Vulkan or metal2vulkan is in it.
EOF
	cp "$REPO/LICENSE" "$S/LICENSES/MIT-xnu-wasm.txt"
fi

# ---------------------------------------------------------------- build, from fixed relative paths in a private copy
W=$T/w; mkdir -p "$W"
cp -R "$S/plugin" "$S/guest" "$S/patches" "$S/relabel-arm64e.py" "$W/"
cd "$W"
# the patches name gpu/xnu-cpu-metal/src/xnu-cpu-metal-bundle/XnuCpuMetalPlugin.mm (-p1)
PD=gpu/xnu-cpu-metal/src/xnu-cpu-metal-bundle; mkdir -p "$PD"; cp plugin/XnuCpuMetalPlugin.mm "$PD/"
for p in patches/*.patch; do patch -p1 -s --no-backup-if-mismatch < "$p"; done
cp "$PD/XnuCpuMetalPlugin.mm" plugin/XnuCpuMetalPlugin.mm; rm -rf gpu
SDK="$(xcrun --show-sdk-path)"
B=XnuCpuMetal.bundle
mkdir -p "$B/Contents/MacOS" "$B/Contents/Frameworks" "$B/Contents/Resources"
cp plugin/Info.plist "$B/Contents/Info.plist"
clang -arch arm64 -dynamiclib -O2 -install_name @rpath/libxnu_m2v.dylib -Wl,-fixup_chains -framework IOKit -lobjc \
	-ffile-prefix-map="$W"=. -o "$B/Contents/Frameworks/libxnu_m2v.dylib" guest/m2w_guest.c
clang++ -arch arm64 -bundle -O2 -std=c++20 -fobjc-arc -isysroot "$SDK" -F"$SDK/System/Library/PrivateFrameworks" \
	-Iplugin -ffile-prefix-map="$W"=. -Wl,-fixup_chains \
	plugin/XnuCpuMetalPlugin.mm -L"$B/Contents/Frameworks" -lxnu_m2v -Wl,-rpath,@loader_path/../Frameworks \
	-framework Foundation -framework Metal -framework IOKit -framework IOSurface -framework IOGPU \
	-o "$B/Contents/MacOS/XnuCpuMetal"
strip -x "$B/Contents/MacOS/XnuCpuMetal" "$B/Contents/Frameworks/libxnu_m2v.dylib"
python3 relabel-arm64e.py "$B/Contents/MacOS/XnuCpuMetal" "$B/Contents/Frameworks/libxnu_m2v.dylib" >/dev/null
cp "$S/NOTICE" "$B/Contents/Resources/NOTICE"
mkdir "$B/Contents/Resources/LICENSES"; cp "$S"/LICENSES/* "$B/Contents/Resources/LICENSES/"
for f in "$B/Contents/Frameworks/libxnu_m2v.dylib" "$B/Contents/MacOS/XnuCpuMetal" "$B"; do codesign -s - --force "$f" 2>/dev/null; done
check_bundle "$B"

# ---------------------------------------------------------------- reproducible archives
# fixed mtime, owner, mode, order; gzip without name or time
STAMP=202601010000
norm() { find "$1" -exec touch -h -t $STAMP {} +; find "$1" -type d -exec chmod 755 {} +; find "$1" -type f -exec chmod 644 {} +
	find "$1" -type f \( -path '*/MacOS/*' -o -name '*.sh' \) -exec chmod 755 {} +; }
pack() { # DIR-parent NAME ARCHIVE
	(cd "$1" && find "$2" | sort > "$T/list" && tar --no-recursion --uid 0 --gid 0 --uname root --gname wheel --no-xattrs --format ustar -cf - -T "$T/list" | gzip -n -9 > "$3"); }
norm "$B"
pack "$W" "$B" "$OUT/XnuCpuMetal-bundle.tar.gz"
cp -R "$B" "$OUT/XnuCpuMetal.bundle"
# source archive: the tree S as it is (repo build: the staged copy), under one top directory
if [ $SRC_CLEAN = 0 ]; then
	mkdir "$T/srcpack"; cp -R "$S" "$T/srcpack/xnu-cpu-metal-src"; norm "$T/srcpack/xnu-cpu-metal-src"
	pack "$T/srcpack" xnu-cpu-metal-src "$OUT/xnu-cpu-metal-src.tar.gz"
fi
(cd "$OUT" && for a in XnuCpuMetal-bundle.tar.gz xnu-cpu-metal-src.tar.gz; do [ -f $a ] && shasum -a 256 $a > $a.sha256; done; true)
echo "build-bundle: $OUT"; ls -l "$OUT"; cat "$OUT"/*.sha256
