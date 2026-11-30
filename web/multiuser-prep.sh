mount -uw /
for n in applekeystored watchdogd; do [ -e /usr/libexec/$n.apple ] || mv /usr/libexec/$n /usr/libexec/$n.apple; cp /usr/bin/true /usr/libexec/$n; done
# applekeystored's stand-in is for launchd's boot task (Apple's "--init" faults here); as a service it never answers (securityd waits for ever at login): job off
D=/private/var/db/com.apple.xpc.launchd/disabled.plist; mkdir -p "${D%/*}"; [ -e $D ] || plutil -create xml1 $D; plutil -replace 'com\.apple\.applekeystored' -bool true $D
# system accounts' homes the image lacks (analyticsd exits without its): owner from master.passwd, mode 0750 (make-disk has this Mac's modes)
awk -F: '$9 ~ /^\/var\/(db\/|networkd$|ma$)/ {print $3":"$4" /private"$9}' /etc/master.passwd | while read o h; do [ -e $h ] || { mkdir -p $h; chown $o $h; chmod 750 $h; }; done
# the desktop user's home is the user's before the login starts (the first-boot chown job took minutes)
[ -d /Users/xnu ] && chown -R 501:20 /Users/xnu; rm -f /System/Library/LaunchDaemons/org.xnu-wasm.home.plist
mkdir -p /private/var/log/com.apple.xpc.launchd /private/var/folders
cat > /System/Library/LaunchDaemons/org.xnu-wasm.console.plist <<'PLIST'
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
# configd's InterfaceNamer waits minutes for IONetworkStack (IONetworkingFamily, not here) before any network plug-in runs
plutil -replace WaitStackTimeout -float 1 /System/Library/SystemConfiguration/InterfaceNamer.bundle/Contents/Info.plist
plutil -replace WaitQuietTimeout -float 5 /System/Library/SystemConfiguration/InterfaceNamer.bundle/Contents/Info.plist
[ -s /etc/master.passwd ] || { awk -F: '/^[^#]/ && NF >= 7 { printf "%s:*:%s:%s::0:0:%s:%s:%s\n", $1, $3, $4, $5, $6, $7 }' /etc/passwd > /etc/master.passwd; chmod 600 /etc/master.passwd; }
# bundles whose top-level symlinks became directories (older make-disk): dlopen of FSEvents failed (cfprefsd crashed)
for d in /System/Library/Frameworks/*.framework/* /System/Library/PrivateFrameworks/*.framework/* /System/Library/Frameworks/*.framework/Versions/A/Frameworks/*.framework/*; do n=${d##*/}; f=${d%/*}; if [ -d "$d" ] && [ ! -L "$d" ] && [ "$n" != Versions ] && [ -d "$f/Versions/Current/$n" ]; then cp -R "$d/" "$f/Versions/Current/$n/" && rm -rf "$d" && ln -s "Versions/Current/$n" "$d" && true; fi; done
# LaunchAgents whose program is not on the disk (older make-disk): launchd holds their event subscriptions (UserEventAgent aborted on ESRCH)
for dir in LaunchAgents; do mkdir -p /System/Library/$dir-missing; for f in /System/Library/$dir/*.plist; do p=$(plutil -extract Program raw "$f" 2>/dev/null || plutil -extract ProgramArguments.0 raw "$f" 2>/dev/null); if [ -n "$p" ] && [ ! -e "$p" ]; then mv "$f" /System/Library/$dir-missing/; fi; done; done
mkdir -p /private/var/db/SystemPolicyConfiguration
# the kernel's swap files go to /System/Volumes/VM (missing: no swap; a full compressor stalls the machine)
mkdir -p /System/Volumes/VM
# launchd jobs whose program is missing (and WindowServer, on images without the GUI's Metal bundle) hold their ports forever: configd's network plug-ins waited (no DHCP)
mkdir -p /System/Library/LaunchDaemons-missing; for f in /System/Library/LaunchDaemons/*.plist; do p=$(plutil -extract Program raw "$f" 2>/dev/null || plutil -extract ProgramArguments.0 raw "$f" 2>/dev/null); if [ -n "$p" ] && [ ! -e "$p" ]; then mv "$f" /System/Library/LaunchDaemons-missing/; fi; done; [ -d /Library/GPUBundles/XnuCpuMetal.bundle ] || mv /System/Library/LaunchDaemons/com.apple.WindowServer.plist /System/Library/LaunchDaemons-missing/ 2>/dev/null; true
echo multi-user prep done
