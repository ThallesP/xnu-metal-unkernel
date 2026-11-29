#!/bin/bash
# Development: prepare an expanded make-disk.sh image (before its first boot:
# a volume this kernel mounted read-write may not be clean for macOS) for
# a multi-user boot, by swapping in stand-ins for daemons that need hardware
# a VM does not have. The originals are kept as NAME.apple.
#   applekeystored: AppleKeyStore / Secure Enclave keybags (keystore-init
#   boot task): a program that exits 0 (tests/darwin/mac-built/hello_static).
#   watchdogd: the hardware watchdog (closed IOWatchdog driver); it traps when
#   the service is missing and launchd panics on its consecutive crashes;
#   an exit-0 stand-in is not restarted (KeepAlive SuccessfulExit = false).
# Adds /System/Library/LaunchDaemons/org.xnu-wasm.console.plist (/Library ones need BTM approval): bash on the
# console once launchd is up (there is no GUI login yet).
# Usage: tools/xnu-node/multiuser-standins.sh IMAGE.img
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
img=$1
mnt=$(mktemp -d)
hdiutil attach -imagekey diskimage-class=CRawDiskImage -nobrowse -noverify -noautofsck -mountpoint "$mnt" "$img" >/dev/null
trap 'hdiutil detach -quiet "$mnt"; rmdir "$mnt"' EXIT
d=$mnt/usr/libexec
for n in applekeystored watchdogd; do
  [ -e "$d/$n.apple" ] || mv "$d/$n" "$d/$n.apple"
  cp "$ROOT/tests/darwin/mac-built/hello_static" "$d/$n"
done
mkdir -p "$mnt/System/Library/LaunchDaemons"
# launchd logs to the console when its log file cannot be opened (floods the shell)
mkdir -p "$mnt/private/var/log/com.apple.xpc.launchd"
cat > "$mnt/System/Library/LaunchDaemons/org.xnu-wasm.console.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>Label</key><string>org.xnu-wasm.console</string>
	<!-- a session with the console as its controlling terminal (TIOCSCTTY), then bash: macOS has no setsid(1) -->
	<key>ProgramArguments</key><array><string>/usr/bin/perl</string><string>-e</string>
	<string>use POSIX qw(setsid); setsid(); open(my $t, "+&lt;", "/dev/console") or die "console: $!"; ioctl($t, 0x20007461, 0); syswrite($t, "xnu-wasm: console shell (pid $$)\n"); open(STDIN, "&lt;&amp;", $t); open(STDOUT, "&gt;&amp;", $t); open(STDERR, "&gt;&amp;", $t); exec "/bin/bash", "-i";</string></array>
	<key>EnvironmentVariables</key><dict><key>PS1</key><string>xnu-wasm# </string><key>HOME</key><string>/var/root</string><key>TERM</key><string>xterm-256color</string></dict>
	<key>RunAtLoad</key><true/>
	<key>KeepAlive</key><true/>
</dict>
</plist>
PLIST
if [ -n "${XNU_MU_DIAG:-}" ]; then   # development: a perl script instead of the shell
  cp "$XNU_MU_DIAG" "$mnt/private/var/xnu-wasm-diag.pl"
  plutil -replace ProgramArguments -json '["/usr/bin/perl", "/private/var/xnu-wasm-diag.pl"]' "$mnt/System/Library/LaunchDaemons/org.xnu-wasm.console.plist"
fi
echo "multiuser-standins: $img: applekeystored, watchdogd -> stand-ins; console shell (org.xnu-wasm.console)"
