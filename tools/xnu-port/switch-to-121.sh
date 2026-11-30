#!/bin/bash
# Switch the kernel base from xnu-12377.1.9 (macOS 26.0) to xnu-12377.121.6, the
# newest public xnu and the closest to the 26.6 user space make-disk copies
# (this Mac's kernel is xnu-12377.161.14, not published). Prepared by the
# rebase in work/w121 (agent-log "Rebase onto xnu-12377.121.6"). Run it when no
# other session is building: it replaces work/xnu, work/xnugen, work/triage.
#   tools/xnu-port/switch-to-121.sh            # check + switch the repo files and work/
#   tools/xnu-port/switch-to-121.sh --check    # only report what would change
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd); cd "$ROOT"
W=$ROOT/work; N=$W/w121/xnu; P=$ROOT/patches
TAG=xnu-12377.121.6; REV=ac9718fb1af618d5ce8678d0dc6e8a58f252216f
CHECK=${1:-}
GIT="git -c user.name=xnu-wasm -c user.email=xnu-wasm@localhost"

# 1. patches/xnu written against 12377.1.9 since the rebase was staged: the
# changed ones (same number, other content) and new ones (0041 and up) go onto
# the new tree's wasm branch (3-way; a conflict stops here).
[ -d "$N/.git" ] || { echo "no $N (the staged tree)"; exit 1; }
git -C "$N" diff --quiet && git -C "$N" diff --cached --quiet || { echo "$N has uncommitted changes"; exit 1; }
# patches/xnu-121/STAGED-FROM.md5: the 12377.1.9 patch files the staged series was rebased from
todo=()
for p in "$P"/xnu/*.patch; do
	n=$(basename "$p" | cut -c1-4)
	[ "$n" = 0039 ] && continue          # deferred reclaim backport: 12377.121.6 has that interface itself
	if ! grep -q " $(basename "$p")\$" "$P"/xnu-121/STAGED-FROM.md5; then todo+=("$p"); echo "new:     $(basename "$p")"
	elif ! grep -q "^$(md5 -q "$p") $(basename "$p")\$" "$P"/xnu-121/STAGED-FROM.md5; then
		echo "CHANGED since staging: $(basename "$p") (port the change onto $N's commit and re-export)"; fi
done
[ "$CHECK" = --check ] && exit 0
for p in ${todo[@]+"${todo[@]}"}; do (cd "$N" && $GIT am -q -3 "$p") || { echo "conflict: $(basename "$p"); resolve in $N, git am --continue, rerun"; exit 1; }; done

# 2. the patch series: the new tree's wasm branch, numbers kept (0039 retired;
# 0101-0104 are the rebase's own: NEON typedefs, ipc_port size, map store, ledger)
T=$(mktemp -d); $GIT -C "$N" format-patch -N -q -o "$T" "$TAG"..wasm
nums=($(ls "$P"/xnu-121/*.patch | xargs -n1 basename | cut -c1-4))      # the staged series, in order
for p in ${todo[@]+"${todo[@]}"}; do nums+=("$(basename "$p" | cut -c1-4)"); done   # then the ones applied above
out=("$T"/*.patch)
[ ${#out[@]} -eq ${#nums[@]} ] || { echo "series length ${#out[@]} != ${#nums[@]} numbers"; exit 1; }
git rm -q -r "$P/xnu"; mkdir -p "$P/xnu"
for p in ${todo[@]+"${todo[@]}"}; do rm -f "$p"; done   # untracked ones not removed by git rm
for i in "${!out[@]}"; do mv "${out[$i]}" "$P/xnu/${nums[$i]}-$(basename "${out[$i]}" | cut -c6-)"; done
git rm -q -r "$P/xnu-121"; git add "$P/xnu"
# the files in name order (how xnu-prepare.sh applies them) must give the branch's tree
V=$(mktemp -d); git -C "$N" worktree add -q --detach "$V/t" "$TAG"
for p in "$P"/xnu/*.patch; do (cd "$V/t" && $GIT am -q -3 "$p") || { echo "series does not apply in name order at $(basename "$p")"; exit 1; }; done
git -C "$V/t" diff --quiet HEAD wasm || { echo "name-order tree differs from $N's wasm branch"; exit 1; }
git -C "$N" worktree remove --force "$V/t"

# 3. pins and the port's one switch
sed -i '' "s|^XNU_REV=[0-9a-f]*  *# apple-oss-distributions/xnu, xnu-12377.1.9|XNU_REV=$REV        # apple-oss-distributions/xnu, $TAG|" scripts/setup.sh
grep -q "XNU_REV=$REV" scripts/setup.sh || { echo "setup.sh XNU_REV not updated"; exit 1; }
grep -q '^#define XNU_WASM_BASE_121' port/include/wasm_compat.h ||
	sed -i '' 's|^#define XNU_WASM_COMPAT_H$|#define XNU_WASM_COMPAT_H\n/* the kernel base is xnu-12377.121.6 (tools/xnu-port/switch-to-121.sh): port/ code for 12377.1.9 is under !XNU_WASM_BASE_121 */\n#define XNU_WASM_BASE_121 1|' port/include/wasm_compat.h
# HFS names IOMalloc/IOFreeDataShareable, which 12377.121 defines (12377.1.9 said "Sharable")
sed -i '' 's| -DIOMallocDataShareable=IOMallocDataSharable -DIOFreeDataShareable=IOFreeDataSharable||' tools/env.sh

# 4. work/: the new tree in place of the old one, generated sources, objects
mv "$W/xnu" "$W/xnu-12377.1.9"
mv "$N" "$W/xnu"
python3 tools/xnu-port/kext_aliases.py "$W/xnu" > port/include/kext_aliases.gen.h
W=$W bash scripts/xnu-prepare.sh >/dev/null
rm -rf "$W/triage"; W=$W bash scripts/xnu-triage-all.sh "$W/triage" | tail -3
echo "switched to $TAG. Commit: patches/xnu scripts/setup.sh port/include/wasm_compat.h port/include/kext_aliases.gen.h tools/env.sh;"
echo "then every build dir: bash tools/xnu-node/boot-iter.sh work/xnugen/cfg work/triage/objects/obj work/bi-NAME"
echo "(work/xnu-12377.1.9 can be deleted once the new base is trusted)"
