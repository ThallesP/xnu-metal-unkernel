# regenerate patches/kwemu/0003 from work/unkernel (= 0001 + 0002 + ours)
R=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd); S=${1:?scratch directory}
cd $R/work/unkernel && rm -rf $S/uk && git worktree add -q --detach $S/uk HEAD
(cd $S/uk && for p in $R/patches/kwemu/000[12]*.patch; do git apply "$p"; done && git add -A && git -c user.name=x -c user.email=x@x commit -qm base &&
 for f in $(cd $R/work/unkernel && git diff --name-only); do cp $R/work/unkernel/$f $f; done && git diff > $R/patches/kwemu/0003-pauth-nop-rcpc-dotprod-tbi.patch && git diff --stat | tail -1)
git worktree remove --force $S/uk
