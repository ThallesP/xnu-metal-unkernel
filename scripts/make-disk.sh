#!/bin/bash
# Make the disk image xnu-wasm boots, from this Mac's own macOS, in one command:
#
#   curl -fsSL <site>/make-disk.sh | bash
#
# It runs as you: no administrator password, no Full Disk Access. System files
# are readable by every user (SIP protects writing them, not reading them).
# It copies the system pieces programs need (dyld and its shared cache,
# launchd, the command-line tools, /usr) into a case-sensitive HFS+ image and
# leaves it on the Desktop as "Upload me to <site>.dmg". Opening that file in
# the site reads it locally; nothing leaves this computer.
#
# Status: works (2026-11-29, macOS 26.6.2: cli profile in ~1 min, 2.5 GB
# UDZO; no macOS prompts when run from a terminal that already has access).
# The site inflates it into OPFS (host/udif.mjs) and makes the files
# root:wheel (host/hfs-rootown.mjs).
#
# Notes:
# - plain cp, not ditto: ditto copies SIP's "restricted" file flag, which only
#   root may set, and fails ("Operation not permitted").
# - the files end up owned by you; the site makes them root's when it imports
#   the image (macOS system files are root:wheel).
# - UDZO (zlib) so the browser can inflate it with its built-in
#   DecompressionStream, no decompressor of ours.
set -euo pipefail
SITE=${XNU_WASM_SITE:-xnu-wasm}
PROFILE=${1:-cli}                # cli: no frameworks' resources (smaller); full: with them;
                                 # dev: cli + the Command Line Tools (clang, git, python3), if installed
# XNU_WASM_SIZE: the volume size (default 16g; cli uses ~7.5 GB). The site
# expands the image to a disk of that size in browser storage.
OUT=${XNU_WASM_OUT:-$HOME/Desktop/Upload me to $SITE.dmg}
CACHE=/System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld

[ "$(uname -s)" = Darwin ] && [ "$(uname -m)" = arm64 ] || { echo "make-disk: needs an Apple silicon Mac" >&2; exit 1; }
ls "$CACHE"/dyld_shared_cache_arm64e >/dev/null || { echo "make-disk: no shared cache at $CACHE" >&2; exit 1; }

WORK=$(mktemp -d "${TMPDIR:-/tmp}/xnu-wasm-disk.XXXXXX")
IMG=$WORK/root.sparseimage
cleanup() { [ -n "${MNT:-}" ] && hdiutil detach -quiet "$MNT" 2>/dev/null; rm -rf "$WORK"; }
trap cleanup EXIT

echo "make-disk: $(sw_vers -productName) $(sw_vers -productVersion) ($(sw_vers -buildVersion)), profile $PROFILE"
hdiutil create -quiet -size "${XNU_WASM_SIZE:-16g}" -type SPARSE -fs "Case-sensitive Journaled HFS+" -volname xnuroot "$WORK/root"
MNT=$(hdiutil attach -nobrowse -noverify -noautoopen "$IMG" | awk -F'\t' '/Apple_HFS/ {print $NF}')
echo "make-disk: building in $MNT"

copy() {  # copy SRC [DST]: a file or a tree, symlinks kept, errors on single files reported, not fatal
	local src=$1 dst=${2:-$1}
	[ -e "$src" ] || [ -L "$src" ] || { echo "  skip (missing) $src"; return 0; }
	if [ -d "$src" ] && [ ! -L "$src" ]; then
		# trailing slash: BSD cp copies the contents (into an existing dir it would nest src)
		mkdir -p "$MNT$dst"
		cp -R "$src/" "$MNT$dst/" 2>>"$WORK/copy-errors.txt" || true
	else
		mkdir -p "$MNT$(dirname "$dst")"
		cp -R "$src" "$MNT$dst" 2>>"$WORK/copy-errors.txt" || true
	fi
}

mkdir -p "$MNT"/{dev,tmp,private/var/tmp,private/var/db,private/var/log,Library,System/Library/dyld,Users,Volumes,cores}
ln -s private/etc "$MNT/etc"; ln -s private/var "$MNT/var"
chmod 1777 "$MNT/tmp" "$MNT/private/var/tmp"

echo "make-disk: dyld shared cache (arm64e)"
for f in "$CACHE"/dyld_shared_cache_arm64e*; do cp "$f" "$MNT/System/Library/dyld/"; done
echo "make-disk: dyld, launchd, command-line tools, /usr"
for p in /sbin /bin /usr/bin /usr/sbin /usr/lib /usr/libexec /usr/share /usr/standalone /private/etc /private/var/db/timezone; do
	copy "$p"
done
# what boot tasks and daemons reach through /System/Library (e.g. /sbin/fsck_hfs
# is a symlink into Filesystems/hfs.fs; LaunchDaemons name CoreServices binaries)
for p in LaunchDaemons LaunchAgents CoreServices Filesystems Sandbox Security Preferences UserEventPlugins Perl OpenSSL Displays; do
	copy "/System/Library/$p"
done
if [ "$PROFILE" = dev ] && [ -d /Library/Developer/CommandLineTools ]; then
	echo "make-disk: Command Line Tools (clang, git, python3)"
	copy /Library/Developer/CommandLineTools
fi
if [ "$PROFILE" = full ]; then
	echo "make-disk: frameworks' resources (the code is in the shared cache)"
	copy /System/Library/Frameworks
	copy /System/Library/PrivateFrameworks
	copy /System/Library/Fonts
fi

sw_vers > "$MNT/.xnu-wasm-source"
du -sh "$MNT" | sed 's/^/make-disk: contents /'
[ -s "$WORK/copy-errors.txt" ] && echo "make-disk: $(wc -l < "$WORK/copy-errors.txt" | tr -d ' ') files not readable as you (skipped; see below)" && head -5 "$WORK/copy-errors.txt"

hdiutil detach -quiet "$MNT"; MNT=
echo "make-disk: compressing"
rm -f "$OUT"
hdiutil convert -quiet "$IMG" -format UDZO -o "$OUT"
echo "make-disk: wrote $OUT ($(du -h "$OUT" | cut -f1))"
echo "Open https://$SITE (or the local page) and drop that file in."
[ -n "${XNU_WASM_OUT:-}" ] || open -R "$OUT" 2>/dev/null || true
