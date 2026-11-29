# xnu-wasm prep report (Sat Nov 28 14:58:16 PST 2026)

## System facts

```
$ sw_vers
ProductName:		macOS
ProductVersion:		26.6.2
BuildVersion:		25G83
[exit 0]
```

```
$ uname -a
Darwin Lucass-MacBook-Pro.local 25.6.0 Darwin Kernel Version 25.6.0: Fri Jul 31 19:16:20 PDT 2026; root:xnu-12377.161.14~5/RELEASE_ARM64_T8142 arm64
[exit 0]
```

```
$ sysctl -n machdep.cpu.brand_string hw.memsize hw.ncpu
Apple M5
17179869184
10
[exit 0]
```

```
$ xcode-select -p
/Library/Developer/CommandLineTools
[exit 0]
```

```
$ clang --version
Apple clang version 17.0.0 (clang-1700.6.3.2)
Target: arm64-apple-darwin25.6.0
Thread model: posix
InstalledDir: /Library/Developer/CommandLineTools/usr/bin
[exit 0]
```

```
$ ld -v
@(#)PROGRAM:ld PROJECT:ld-1230.1
BUILD 06:36:05 Dec  2 2025
configured to support archs: armv6 armv7 armv7s arm64 arm64e arm64_32 i386 x86_64 x86_64h armv6m armv7k armv7m armv7em armv8m.main armv8.1m.main
will use ld-classic for: armv6 armv7 armv7s i386 armv6m armv7k armv7m armv7em
LTO support using: LLVM version 17.0.0 (static support for 29, runtime is 29)
TAPI support using: Apple TAPI version 17.0.0 (tapi-1700.3.8)
[exit 0]
```

```
$ csrutil status
System Integrity Protection status: enabled.
[exit 0]
```

```
$ ls -la /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/
total 12906376
drwxr-xr-x  33 root  wheel        1056 Aug 12 19:51 .
drwxr-xr-x   7 root  wheel         224 Aug 12 19:51 ..
-rwxr-xr-x   1 root  admin   879924635 Aug 12 19:51 aot_shared_cache.0
-rwxr-xr-x   1 root  admin   942851867 Aug 12 19:51 aot_shared_cache.1
-rwxr-xr-x   1 root  admin   946699163 Aug 12 19:51 aot_shared_cache.2
-rwxr-xr-x   1 root  admin   890376731 Aug 12 19:51 aot_shared_cache.3
-rwxr-xr-x   1 root  admin   790380059 Aug 12 19:51 aot_shared_cache.4
-rwxr-xr-x   1 root  admin   963673499 Aug 12 19:51 aot_shared_cache.5
-rwxr-xr-x   1 root  admin   737789339 Aug 12 19:51 aot_shared_cache.6
-rwxr-xr-x   1 root  admin      573440 Aug 12 19:51 dyld_shared_cache_arm64e
-rwxr-xr-x   1 root  admin  1715355648 Aug 12 19:51 dyld_shared_cache_arm64e.01
-rwxr-xr-x   1 root  admin   234569728 Aug 12 19:51 dyld_shared_cache_arm64e.02.dylddata
-rwxr-xr-x   1 root  admin   127057920 Aug 12 19:51 dyld_shared_cache_arm64e.03.dyldreadonly
-rwxr-xr-x   1 root  admin   601341952 Aug 12 19:51 dyld_shared_cache_arm64e.04.dyldlinkedit
-rwxr-xr-x   1 root  admin  1819885568 Aug 12 19:51 dyld_shared_cache_arm64e.05
-rwxr-xr-x   1 root  admin   237125632 Aug 12 19:51 dyld_shared_cache_arm64e.06.dylddata
-rwxr-xr-x   1 root  admin     7290880 Aug 12 19:51 dyld_shared_cache_arm64e.07.dyldreadonly
-rwxr-xr-x   1 root  admin   617381888 Aug 12 19:51 dyld_shared_cache_arm64e.08.dyldlinkedit
-rwxr-xr-x   1 root  admin   182812672 Aug 12 19:51 dyld_shared_cache_arm64e.09
-rwxr-xr-x   1 root  admin    23199744 Aug 12 19:51 dyld_shared_cache_arm64e.10.dylddata
-rwxr-xr-x   1 root  admin       32768 Aug 12 19:51 dyld_shared_cache_arm64e.11
-rwxr-xr-x   1 root  admin   254345216 Aug 12 19:51 dyld_shared_cache_arm64e.12.dyldlinkedit
-rwxr-xr-x   1 root  admin     2372801 Aug 12 19:51 dyld_shared_cache_arm64e.atlas
-rwxr-xr-x   1 root  admin     1338214 Aug 12 19:51 dyld_shared_cache_arm64e.map
-rwxr-xr-x   1 root  admin   879443968 Aug 12 19:51 dyld_shared_cache_x86_64
-rwxr-xr-x   1 root  admin   794443776 Aug 12 19:51 dyld_shared_cache_x86_64.01
-rwxr-xr-x   1 root  admin   793804800 Aug 12 19:51 dyld_shared_cache_x86_64.02
-rwxr-xr-x   1 root  admin   808550400 Aug 12 19:51 dyld_shared_cache_x86_64.03
-rwxr-xr-x   1 root  admin   758333440 Aug 12 19:51 dyld_shared_cache_x86_64.04
-rwxr-xr-x   1 root  admin   813957120 Aug 12 19:51 dyld_shared_cache_x86_64.05
-rwxr-xr-x   1 root  admin   893534208 Aug 12 19:51 dyld_shared_cache_x86_64.06
-rwxr-xr-x   1 root  admin     1373996 Aug 12 19:51 dyld_shared_cache_x86_64.atlas
-rwxr-xr-x   1 root  admin     1151203 Aug 12 19:51 dyld_shared_cache_x86_64.map
[exit 0]
```

## Toolchain

```
$ brew install llvm@18 lld@18 binaryen node python@3.12 git gh
==> Auto-updating Homebrew...
Adjust how often this is run with `$HOMEBREW_AUTO_UPDATE_SECS` or disable with
`$HOMEBREW_NO_AUTO_UPDATE=1`. Hide these hints with `$HOMEBREW_NO_ENV_HINTS=1` (see `man brew`).
==> Auto-updated Homebrew!
==> Updated Homebrew from 96c963e7eb to f6daa52483.
Updated 2 taps (homebrew/core and homebrew/cask).
==> New Formulae
agrum: C++ Library for Probabilistic Graphical Models
ku: Keyboard-driven Kubernetes terminal interface
verdict: Compute quality functions of 2 and 3-dimensional regions
==> New Casks
bloopemail: Email client

You have 109 outdated formulae and 5 outdated casks installed.

Warning: No available formula with the name "lld@18". Did you mean lld, lld@21, lld@19, lldb or llvm@18?
==> Searching for similarly named formulae and casks...
==> Formulae
lld
lld@21
lld@19
lldb
llvm@18

To install lld, run:
  brew install lld
[exit 1]
```

**Blocked:** `lld@18` doesn't exist in Homebrew (only lld, lld@19, lld@21). `llvm@18` already ships lld, so the retry drops it.
**Blocked:** the data volume has only 3.4 GiB free (926 Gi disk, 874 Gi used). The cryptex dyld folder is about 18 GB, so the 12 GB root image can't work either way. Paused to ask the owner about disk space.

Freed ~16 GB of build outputs and caches (murmur builds except build-mac.noindex, Xcode iOS DeviceSupport, Codex updater cache, npm cache). Free space: 19 GiB.

```
$ brew install llvm@18 binaryen python@3.12 git gh node@24
==> Downloading Homebrew API data
✔︎ JSON API packages.arm64_tahoe.jws.json
Warning: llvm@18 18.1.8 is already installed and up-to-date.
To reinstall 18.1.8, run:
  brew reinstall llvm@18
python@3.12 3.12.12_2 is already installed but outdated (so it will be upgraded).
gh 2.86.0 is already installed but outdated (so it will be upgraded).
==> Downloading bottle manifests
✔︎ Bottle Manifest git (2.56.1)
✔︎ Bottle Manifest binaryen (133)
✔︎ Bottle Manifest gh (2.106.0)
✔︎ Bottle Manifest python@3.12 (3.12.16)
✔︎ Bottle Manifest node@24 (24.22.3_2)
==> Would install 3 formulae:
binaryen  133        (10.4MB)
git       2.56.1     (24.2MB)
node@24   24.22.3_2  (21.2MB)
==> Would upgrade 2 formulae:
python@3.12  3.12.12_2 -> 3.12.16  (18MB)
gh           2.86.0    -> 2.106.0  (13.9MB)
==> Would upgrade 2 dependencies for python@3.12:
ca-certificates  2026-10-20 -> 2026-11-05
openssl@3        3.6.5      -> 3.5.9
==> Would install 8 dependencies for node@24:
c-ares          1.34.9
hdrhistogram_c  0.12.1
libnghttp2      1.71.0
libnghttp3      1.19.0
libngtcp2       1.26.0
libuv           1.53.0
simdjson        5.3.0
uvwasi          0.0.23
==> Would upgrade 3 dependencies for node@24:
ca-certificates  2026-10-20 -> 2026-11-05
lz4              1.10.0     -> 1.11.1
zstd             1.5.7_1    -> 1.6.0
==> Fetching downloads for: binaryen, python@3.12, git, gh and node@24
✔︎ Bottle Manifest ca-certificates (2026-11-05)
✔︎ Bottle Manifest openssl@3 (3.5.9)
✔︎ Bottle Manifest c-ares (1.34.9)
✔︎ Bottle Manifest hdrhistogram_c (0.12.1)
✔︎ Bottle Manifest libnghttp2 (1.71.0)
✔︎ Bottle Manifest libnghttp3 (1.19.0)
✔︎ Bottle Manifest libngtcp2 (1.26.0)
✔︎ Bottle Manifest libuv (1.53.0)
✔︎ Bottle Manifest simdjson (5.3.0)
✔︎ Bottle Manifest uvwasi (0.0.23)
✔︎ Bottle Manifest lz4 (1.11.1)
✔︎ Bottle Manifest zstd (1.6.0)
✔︎ Bottle libnghttp2 (1.71.0)
✔︎ Bottle libnghttp3 (1.19.0)
✔︎ Bottle c-ares (1.34.9)
✔︎ Bottle ca-certificates (2026-11-05)
✔︎ Bottle hdrhistogram_c (0.12.1)
✔︎ Bottle libngtcp2 (1.26.0)
✔︎ Bottle uvwasi (0.0.23)
✔︎ Bottle libuv (1.53.0)
✔︎ Bottle lz4 (1.11.1)
✔︎ Bottle zstd (1.6.0)
✔︎ Bottle simdjson (5.3.0)
✔︎ Bottle openssl@3 (3.5.9)
✔︎ Bottle binaryen (133)
✔︎ Bottle python@3.12 (3.12.16)
✔︎ Bottle gh (2.106.0)
✔︎ Bottle node@24 (24.22.3_2)
✔︎ Bottle git (2.56.1)
==> Pouring binaryen--133.arm64_tahoe.bottle.tar.gz
🍺  /opt/homebrew/Cellar/binaryen/133: 2,231 files, 64.5MB
==> Upgrading python@3.12
  3.12.12_2 -> 3.12.16 
==> Pouring python@3.12--3.12.16.arm64_tahoe.bottle.tar.gz
🍺  /opt/homebrew/Cellar/python@3.12/3.12.16: 3,618 files, 68.5MB
==> Pouring git--2.56.1.arm64_tahoe.bottle.1.tar.gz
🍺  /opt/homebrew/Cellar/git/2.56.1: 1,741 files, 66.4MB
==> Upgrading gh
  2.86.0 -> 2.106.0 
==> Pouring gh--2.106.0.arm64_tahoe.bottle.tar.gz
🍺  /opt/homebrew/Cellar/gh/2.106.0: 252 files, 39.8MB
==> Installing dependencies for node@24: c-ares, hdrhistogram_c, libnghttp2, libnghttp3, ca-certificates, libngtcp2, libuv, simdjson, uvwasi and lz4
==> Installing node@24 dependency: c-ares (1.34.9)
==> Pouring c-ares--1.34.9.arm64_tahoe.bottle.tar.gz
🍺  /opt/homebrew/Cellar/c-ares/1.34.9: 176 files, 1.1MB
==> Installing node@24 dependency: hdrhistogram_c (0.12.1)
==> Pouring hdrhistogram_c--0.12.1.arm64_tahoe.bottle.tar.gz
🍺  /opt/homebrew/Cellar/hdrhistogram_c/0.12.1: 23 files, 182.7KB
==> Installing node@24 dependency: libnghttp2 (1.71.0)
==> Pouring libnghttp2--1.71.0.arm64_tahoe.bottle.tar.gz
🍺  /opt/homebrew/Cellar/libnghttp2/1.71.0: 14 files, 779.4KB
==> Installing node@24 dependency: libnghttp3 (1.19.0)
==> Pouring libnghttp3--1.19.0.arm64_tahoe.bottle.tar.gz
🍺  /opt/homebrew/Cellar/libnghttp3/1.19.0: 20 files, 611.2KB
==> Upgrading node@24 dependency: ca-certificates (2026-10-20 -> 2026-11-05)
==> Pouring ca-certificates--2026-11-05.all.bottle.tar.gz
🍺  /opt/homebrew/Cellar/ca-certificates/2026-11-05: 5 files, 196.1KB
==> Installing node@24 dependency: libngtcp2 (1.26.0)
==> Pouring libngtcp2--1.26.0.arm64_tahoe.bottle.tar.gz
🍺  /opt/homebrew/Cellar/libngtcp2/1.26.0: 21 files, 1.5MB
==> Installing node@24 dependency: libuv (1.53.0)
==> Pouring libuv--1.53.0.arm64_tahoe.bottle.tar.gz
🍺  /opt/homebrew/Cellar/libuv/1.53.0: 35 files, 1.3MB
==> Installing node@24 dependency: simdjson (5.3.0)
==> Pouring simdjson--5.3.0.arm64_tahoe.bottle.tar.gz
🍺  /opt/homebrew/Cellar/simdjson/5.3.0: 19 files, 11.4MB
==> Installing node@24 dependency: uvwasi (0.0.23)
==> Pouring uvwasi--0.0.23.arm64_tahoe.bottle.1.tar.gz
🍺  /opt/homebrew/Cellar/uvwasi/0.0.23: 15 files, 269.3KB
==> Upgrading node@24 dependency: lz4 (1.10.0 -> 1.11.1)
==> Pouring lz4--1.11.1.arm64_tahoe.bottle.tar.gz
🍺  /opt/homebrew/Cellar/lz4/1.11.1: 28 files, 835.7KB
==> Installing node@24
==> Pouring node@24--24.22.3_2.arm64_tahoe.bottle.tar.gz
Error: The `brew link` step did not complete successfully
The formula built, but is not symlinked into /opt/homebrew
Could not symlink lib/node_modules/npm/LICENSE
Target /opt/homebrew/lib/node_modules/npm/LICENSE
already exists. You may want to remove it:
  rm '/opt/homebrew/lib/node_modules/npm/LICENSE'

To force the link and overwrite all conflicting files:
  brew link --overwrite node@24

To list all files that would be deleted:
  brew link --overwrite node@24 --dry-run

Possible conflicting files are:
/opt/homebrew/lib/node_modules/npm/LICENSE
/opt/homebrew/lib/node_modules/npm/README.md
/opt/homebrew/lib/node_modules/npm/bin/node-gyp-bin/node-gyp
/opt/homebrew/lib/node_modules/npm/bin/node-gyp-bin/node-gyp.cmd
/opt/homebrew/lib/node_modules/npm/bin/npm
/opt/homebrew/lib/node_modules/npm/bin/npm-cli.js
/opt/homebrew/lib/node_modules/npm/bin/npm-prefix.js
/opt/homebrew/lib/node_modules/npm/bin/npm.cmd
/opt/homebrew/lib/node_modules/npm/bin/npm.ps1
/opt/homebrew/lib/node_modules/npm/bin/npx
/opt/homebrew/lib/node_modules/npm/bin/npx-cli.js
/opt/homebrew/lib/node_modules/npm/bin/npx.cmd
/opt/homebrew/lib/node_modules/npm/bin/npx.ps1
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-access.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-adduser.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-audit.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-bugs.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-cache.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-ci.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-completion.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-config.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-dedupe.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-deprecate.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-diff.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-dist-tag.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-docs.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-doctor.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-edit.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-exec.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-explain.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-explore.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-find-dupes.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-fund.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-help-search.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-help.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-init.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-install-ci-test.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-install-test.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-install.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-link.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-login.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-logout.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-ls.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-org.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-outdated.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-owner.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-pack.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-ping.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-pkg.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-prefix.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-profile.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-prune.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-publish.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-query.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-rebuild.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-repo.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-restart.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-root.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-run.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-sbom.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-search.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-shrinkwrap.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-star.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-stars.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-start.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-stop.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-team.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-test.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-token.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-undeprecate.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-uninstall.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-unpublish.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-unstar.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-update.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-version.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-view.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm-whoami.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npm.md
/opt/homebrew/lib/node_modules/npm/docs/content/commands/npx.md
/opt/homebrew/lib/node_modules/npm/docs/content/configuring-npm/folders.md
/opt/homebrew/lib/node_modules/npm/docs/content/configuring-npm/install.md
/opt/homebrew/lib/node_modules/npm/docs/content/configuring-npm/npm-shrinkwrap-json.md
/opt/homebrew/lib/node_modules/npm/docs/content/configuring-npm/npmrc.md
/opt/homebrew/lib/node_modules/npm/docs/content/configuring-npm/package-json.md
/opt/homebrew/lib/node_modules/npm/docs/content/configuring-npm/package-lock-json.md
/opt/homebrew/lib/node_modules/npm/docs/content/using-npm/config.md
/opt/homebrew/lib/node_modules/npm/docs/content/using-npm/dependency-selectors.md
/opt/homebrew/lib/node_modules/npm/docs/content/using-npm/developers.md
/opt/homebrew/lib/node_modules/npm/docs/content/using-npm/logging.md
/opt/homebrew/lib/node_modules/npm/docs/content/using-npm/orgs.md
/opt/homebrew/lib/node_modules/npm/docs/content/using-npm/package-spec.md
/opt/homebrew/lib/node_modules/npm/docs/content/using-npm/registry.md
/opt/homebrew/lib/node_modules/npm/docs/content/using-npm/removal.md
/opt/homebrew/lib/node_modules/npm/docs/content/using-npm/scope.md
/opt/homebrew/lib/node_modules/npm/docs/content/using-npm/scripts.md
/opt/homebrew/lib/node_modules/npm/docs/content/using-npm/workspaces.md
/opt/homebrew/lib/node_modules/npm/docs/lib/index.js
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-access.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-adduser.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-audit.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-bugs.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-cache.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-ci.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-completion.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-config.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-dedupe.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-deprecate.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-diff.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-dist-tag.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-docs.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-doctor.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-edit.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-exec.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-explain.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-explore.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-find-dupes.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-fund.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-help-search.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-help.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-init.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-install-ci-test.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-install-test.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-install.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-link.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-login.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-logout.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-ls.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-org.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-outdated.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-owner.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-pack.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-ping.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-pkg.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-prefix.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-profile.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-prune.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-publish.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-query.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-rebuild.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-repo.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-restart.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-root.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-run.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-sbom.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-search.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-shrinkwrap.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-star.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-stars.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-start.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-stop.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-team.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-test.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-token.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-undeprecate.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-uninstall.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-unpublish.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-unstar.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-update.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-version.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-view.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm-whoami.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npm.html
/opt/homebrew/lib/node_modules/npm/docs/output/commands/npx.html
/opt/homebrew/lib/node_modules/npm/docs/output/configuring-npm/folders.html
/opt/homebrew/lib/node_modules/npm/docs/output/configuring-npm/install.html
/opt/homebrew/lib/node_modules/npm/docs/output/configuring-npm/npm-global.html
/opt/homebrew/lib/node_modules/npm/docs/output/configuring-npm/npm-json.html
/opt/homebrew/lib/node_modules/npm/docs/output/configuring-npm/npm-shrinkwrap-json.html
/opt/homebrew/lib/node_modules/npm/docs/output/configuring-npm/npmrc.html
/opt/homebrew/lib/node_modules/npm/docs/output/configuring-npm/package-json.html
/opt/homebrew/lib/node_modules/npm/docs/output/configuring-npm/package-lock-json.html
/opt/homebrew/lib/node_modules/npm/docs/output/using-npm/config.html
/opt/homebrew/lib/node_modules/npm/docs/output/using-npm/dependency-selectors.html
/opt/homebrew/lib/node_modules/npm/docs/output/using-npm/developers.html
/opt/homebrew/lib/node_modules/npm/docs/output/using-npm/logging.html
/opt/homebrew/lib/node_modules/npm/docs/output/using-npm/orgs.html
/opt/homebrew/lib/node_modules/npm/docs/output/using-npm/package-spec.html
/opt/homebrew/lib/node_modules/npm/docs/output/using-npm/registry.html
/opt/homebrew/lib/node_modules/npm/docs/output/using-npm/removal.html
/opt/homebrew/lib/node_modules/npm/docs/output/using-npm/scope.html
/opt/homebrew/lib/node_modules/npm/docs/output/using-npm/scripts.html
/opt/homebrew/lib/node_modules/npm/docs/output/using-npm/workspaces.html
/opt/homebrew/lib/node_modules/npm/index.js
/opt/homebrew/lib/node_modules/npm/lib/arborist-cmd.js
/opt/homebrew/lib/node_modules/npm/lib/base-cmd.js
/opt/homebrew/lib/node_modules/npm/lib/cli/entry.js
/opt/homebrew/lib/node_modules/npm/lib/cli/exit-handler.js
/opt/homebrew/lib/node_modules/npm/lib/cli/update-notifier.js
/opt/homebrew/lib/node_modules/npm/lib/cli/validate-engines.js
/opt/homebrew/lib/node_modules/npm/lib/cli.js
/opt/homebrew/lib/node_modules/npm/lib/commands/access.js
/opt/homebrew/lib/node_modules/npm/lib/commands/adduser.js
/opt/homebrew/lib/node_modules/npm/lib/commands/audit.js
/opt/homebrew/lib/node_modules/npm/lib/commands/bugs.js
/opt/homebrew/lib/node_modules/npm/lib/commands/cache.js
/opt/homebrew/lib/node_modules/npm/lib/commands/ci.js
/opt/homebrew/lib/node_modules/npm/lib/commands/completion.js
/opt/homebrew/lib/node_modules/npm/lib/commands/config.js
/opt/homebrew/lib/node_modules/npm/lib/commands/dedupe.js
/opt/homebrew/lib/node_modules/npm/lib/commands/deprecate.js
/opt/homebrew/lib/node_modules/npm/lib/commands/diff.js
/opt/homebrew/lib/node_modules/npm/lib/commands/dist-tag.js
/opt/homebrew/lib/node_modules/npm/lib/commands/docs.js
/opt/homebrew/lib/node_modules/npm/lib/commands/doctor.js
/opt/homebrew/lib/node_modules/npm/lib/commands/edit.js
/opt/homebrew/lib/node_modules/npm/lib/commands/exec.js
/opt/homebrew/lib/node_modules/npm/lib/commands/explain.js
/opt/homebrew/lib/node_modules/npm/lib/commands/explore.js
/opt/homebrew/lib/node_modules/npm/lib/commands/find-dupes.js
/opt/homebrew/lib/node_modules/npm/lib/commands/fund.js
/opt/homebrew/lib/node_modules/npm/lib/commands/get.js
/opt/homebrew/lib/node_modules/npm/lib/commands/help-search.js
/opt/homebrew/lib/node_modules/npm/lib/commands/help.js
/opt/homebrew/lib/node_modules/npm/lib/commands/init.js
/opt/homebrew/lib/node_modules/npm/lib/commands/install-ci-test.js
/opt/homebrew/lib/node_modules/npm/lib/commands/install-test.js
/opt/homebrew/lib/node_modules/npm/lib/commands/install.js
/opt/homebrew/lib/node_modules/npm/lib/commands/link.js
/opt/homebrew/lib/node_modules/npm/lib/commands/ll.js
/opt/homebrew/lib/node_modules/npm/lib/commands/login.js
/opt/homebrew/lib/node_modules/npm/lib/commands/logout.js
/opt/homebrew/lib/node_modules/npm/lib/commands/ls.js
/opt/homebrew/lib/node_modules/npm/lib/commands/org.js
/opt/homebrew/lib/node_modules/npm/lib/commands/outdated.js
/opt/homebrew/lib/node_modules/npm/lib/commands/owner.js
/opt/homebrew/lib/node_modules/npm/lib/commands/pack.js
/opt/homebrew/lib/node_modules/npm/lib/commands/ping.js
/opt/homebrew/lib/node_modules/npm/lib/commands/pkg.js
/opt/homebrew/lib/node_modules/npm/lib/commands/prefix.js
/opt/homebrew/lib/node_modules/npm/lib/commands/profile.js
/opt/homebrew/lib/node_modules/npm/lib/commands/prune.js
/opt/homebrew/lib/node_modules/npm/lib/commands/publish.js
/opt/homebrew/lib/node_modules/npm/lib/commands/query.js
/opt/homebrew/lib/node_modules/npm/lib/commands/rebuild.js
/opt/homebrew/lib/node_modules/npm/lib/commands/repo.js
/opt/homebrew/lib/node_modules/npm/lib/commands/restart.js
/opt/homebrew/lib/node_modules/npm/lib/commands/root.js
/opt/homebrew/lib/node_modules/npm/lib/commands/run.js
/opt/homebrew/lib/node_modules/npm/lib/commands/sbom.js
/opt/homebrew/lib/node_modules/npm/lib/commands/search.js
/opt/homebrew/lib/node_modules/npm/lib/commands/set.js
/opt/homebrew/lib/node_modules/npm/lib/commands/shrinkwrap.js
/opt/homebrew/lib/node_modules/npm/lib/commands/star.js
/opt/homebrew/lib/node_modules/npm/lib/commands/stars.js
/opt/homebrew/lib/node_modules/npm/lib/commands/start.js
/opt/homebrew/lib/node_modules/npm/lib/commands/stop.js
/opt/homebrew/lib/node_modules/npm/lib/commands/team.js
/opt/homebrew/lib/node_modules/npm/lib/commands/test.js
/opt/homebrew/lib/node_modules/npm/lib/commands/token.js
/opt/homebrew/lib/node_modules/npm/lib/commands/undeprecate.js
/opt/homebrew/lib/node_modules/npm/lib/commands/uninstall.js
/opt/homebrew/lib/node_modules/npm/lib/commands/unpublish.js
/opt/homebrew/lib/node_modules/npm/lib/commands/unstar.js
/opt/homebrew/lib/node_modules/npm/lib/commands/update.js
/opt/homebrew/lib/node_modules/npm/lib/commands/version.js
/opt/homebrew/lib/node_modules/npm/lib/commands/view.js
/opt/homebrew/lib/node_modules/npm/lib/commands/whoami.js
/opt/homebrew/lib/node_modules/npm/lib/lifecycle-cmd.js
/opt/homebrew/lib/node_modules/npm/lib/npm.js
/opt/homebrew/lib/node_modules/npm/lib/package-url-cmd.js
/opt/homebrew/lib/node_modules/npm/lib/utils/audit-error.js
/opt/homebrew/lib/node_modules/npm/lib/utils/auth.js
/opt/homebrew/lib/node_modules/npm/lib/utils/cmd-list.js
/opt/homebrew/lib/node_modules/npm/lib/utils/completion.fish
/opt/homebrew/lib/node_modules/npm/lib/utils/completion.sh
/opt/homebrew/lib/node_modules/npm/lib/utils/did-you-mean.js
/opt/homebrew/lib/node_modules/npm/lib/utils/display.js
/opt/homebrew/lib/node_modules/npm/lib/utils/error-message.js
/opt/homebrew/lib/node_modules/npm/lib/utils/explain-dep.js
/opt/homebrew/lib/node_modules/npm/lib/utils/explain-eresolve.js
/opt/homebrew/lib/node_modules/npm/lib/utils/format-bytes.js
/opt/homebrew/lib/node_modules/npm/lib/utils/format-search-stream.js
/opt/homebrew/lib/node_modules/npm/lib/utils/format.js
/opt/homebrew/lib/node_modules/npm/lib/utils/get-identity.js
/opt/homebrew/lib/node_modules/npm/lib/utils/get-workspaces.js
/opt/homebrew/lib/node_modules/npm/lib/utils/installed-deep.js
/opt/homebrew/lib/node_modules/npm/lib/utils/installed-shallow.js
/opt/homebrew/lib/node_modules/npm/lib/utils/is-windows.js
/opt/homebrew/lib/node_modules/npm/lib/utils/log-file.js
/opt/homebrew/lib/node_modules/npm/lib/utils/npm-usage.js
/opt/homebrew/lib/node_modules/npm/lib/utils/oidc.js
/opt/homebrew/lib/node_modules/npm/lib/utils/open-url.js
/opt/homebrew/lib/node_modules/npm/lib/utils/output-error.js
/opt/homebrew/lib/node_modules/npm/lib/utils/ping.js
/opt/homebrew/lib/node_modules/npm/lib/utils/queryable.js
/opt/homebrew/lib/node_modules/npm/lib/utils/read-user-info.js
/opt/homebrew/lib/node_modules/npm/lib/utils/reify-finish.js
/opt/homebrew/lib/node_modules/npm/lib/utils/reify-output.js
/opt/homebrew/lib/node_modules/npm/lib/utils/sbom-cyclonedx.js
/opt/homebrew/lib/node_modules/npm/lib/utils/sbom-spdx.js
/opt/homebrew/lib/node_modules/npm/lib/utils/tar.js
/opt/homebrew/lib/node_modules/npm/lib/utils/timers.js
/opt/homebrew/lib/node_modules/npm/lib/utils/update-workspaces.js
/opt/homebrew/lib/node_modules/npm/lib/utils/validate-lockfile.js
/opt/homebrew/lib/node_modules/npm/lib/utils/verify-signatures.js
/opt/homebrew/lib/node_modules/npm/man/man1/npm-access.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-adduser.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-audit.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-bugs.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-cache.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-ci.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-completion.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-config.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-dedupe.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-deprecate.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-diff.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-dist-tag.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-docs.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-doctor.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-edit.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-exec.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-explain.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-explore.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-find-dupes.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-fund.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-help-search.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-help.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-init.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-install-ci-test.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-install-test.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-install.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-link.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-login.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-logout.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-ls.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-org.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-outdated.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-owner.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-pack.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-ping.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-pkg.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-prefix.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-profile.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-prune.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-publish.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-query.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-rebuild.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-repo.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-restart.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-root.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-run.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-sbom.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-search.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-shrinkwrap.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-star.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-stars.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-start.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-stop.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-team.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-test.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-token.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-undeprecate.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-uninstall.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-unpublish.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-unstar.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-update.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-version.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-view.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm-whoami.1
/opt/homebrew/lib/node_modules/npm/man/man1/npm.1
/opt/homebrew/lib/node_modules/npm/man/man1/npx.1
/opt/homebrew/lib/node_modules/npm/man/man5/folders.5
/opt/homebrew/lib/node_modules/npm/man/man5/install.5
/opt/homebrew/lib/node_modules/npm/man/man5/npm-global.5
/opt/homebrew/lib/node_modules/npm/man/man5/npm-json.5
/opt/homebrew/lib/node_modules/npm/man/man5/npm-shrinkwrap-json.5
/opt/homebrew/lib/node_modules/npm/man/man5/npmrc.5
/opt/homebrew/lib/node_modules/npm/man/man5/package-json.5
/opt/homebrew/lib/node_modules/npm/man/man5/package-lock-json.5
/opt/homebrew/lib/node_modules/npm/man/man7/config.7
/opt/homebrew/lib/node_modules/npm/man/man7/dependency-selectors.7
/opt/homebrew/lib/node_modules/npm/man/man7/developers.7
/opt/homebrew/lib/node_modules/npm/man/man7/logging.7
/opt/homebrew/lib/node_modules/npm/man/man7/orgs.7
/opt/homebrew/lib/node_modules/npm/man/man7/package-spec.7
/opt/homebrew/lib/node_modules/npm/man/man7/registry.7
/opt/homebrew/lib/node_modules/npm/man/man7/removal.7
/opt/homebrew/lib/node_modules/npm/man/man7/scope.7
/opt/homebrew/lib/node_modules/npm/man/man7/scripts.7
/opt/homebrew/lib/node_modules/npm/man/man7/workspaces.7
/opt/homebrew/lib/node_modules/npm/node_modules/@isaacs/fs-minipass/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@isaacs/fs-minipass/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@isaacs/fs-minipass/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@isaacs/fs-minipass/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@isaacs/fs-minipass/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@isaacs/fs-minipass/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@isaacs/string-locale-compare/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@isaacs/string-locale-compare/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@isaacs/string-locale-compare/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/agent/lib/agents.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/agent/lib/dns.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/agent/lib/errors.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/agent/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/agent/lib/options.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/agent/lib/proxy.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/agent/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/actual.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/audit.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/funding.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/ideal.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/lib/logging.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/lib/options.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/lib/print-tree.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/lib/timers.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/license.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/prune.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/reify.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/shrinkwrap.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/bin/virtual.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/add-rm-pkg-deps.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/arborist/build-ideal-tree.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/arborist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/arborist/isolated-reifier.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/arborist/load-actual.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/arborist/load-virtual.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/arborist/rebuild.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/arborist/reify.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/audit-report.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/calc-dep-flags.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/can-place-dep.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/case-insensitive-map.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/consistent-resolve.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/debug.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/deepest-nesting-target.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/dep-valid.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/diff.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/edge.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/from-path.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/gather-dep-set.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/inventory.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/link.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/node.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/optional-set.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/override-resolves.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/override-set.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/packument-cache.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/peer-entry-sets.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/place-dep.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/printable.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/query-selector-all.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/realpath.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/relpath.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/reset-dep-flags.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/retire-path.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/shrinkwrap.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/signal-handling.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/signals.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/spec-from-lock.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/tracker.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/tree-check.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/version-from-tgz.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/vuln.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/lib/yarn-lock.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/arborist/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/definitions/definition.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/definitions/definitions.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/definitions/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/env-replace.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/errors.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/nerf-dart.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/parse-field.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/set-envs.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/type-defs.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/type-description.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/lib/umask.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/config/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/lib/common/get-options.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/lib/common/node.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/lib/cp/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/lib/cp/errors.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/lib/cp/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/lib/cp/polyfill.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/lib/move-file.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/lib/readdir-scoped.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/lib/with-temp-dir.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/fs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/clone.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/errors.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/find.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/is-clean.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/is.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/lines-to-revs.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/make-error.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/opts.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/revs.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/spawn.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/utils.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/lib/which.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/git/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/installed-package-contents/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/installed-package-contents/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/installed-package-contents/bin/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/installed-package-contents/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/installed-package-contents/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/map-workspaces/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/map-workspaces/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/map-workspaces/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/metavuln-calculator/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/metavuln-calculator/lib/advisory.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/metavuln-calculator/lib/get-dep-spec.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/metavuln-calculator/lib/hash.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/metavuln-calculator/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/metavuln-calculator/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/name-from-folder/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/name-from-folder/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/name-from-folder/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/node-gyp/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/node-gyp/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/node-gyp/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/package-json/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/package-json/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/package-json/lib/normalize-data.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/package-json/lib/normalize.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/package-json/lib/read-package.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/package-json/lib/sort.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/package-json/lib/update-dependencies.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/package-json/lib/update-scripts.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/package-json/lib/update-workspaces.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/package-json/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/promise-spawn/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/promise-spawn/lib/escape.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/promise-spawn/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/promise-spawn/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/query/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/query/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/query/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/redact/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/redact/lib/deep-map.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/redact/lib/error.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/redact/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/redact/lib/matchers.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/redact/lib/server.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/redact/lib/utils.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/redact/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/lib/is-server-package.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/lib/make-spawn-args.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/lib/node-gyp-bin/node-gyp
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/lib/node-gyp-bin/node-gyp.cmd
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/lib/package-envs.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/lib/run-script-pkg.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/lib/run-script.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/lib/set-path.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/lib/signal-manager.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/lib/validate-options.js
/opt/homebrew/lib/node_modules/npm/node_modules/@npmcli/run-script/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/bundle/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/bundle/dist/build.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/bundle/dist/bundle.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/bundle/dist/error.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/bundle/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/bundle/dist/serialized.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/bundle/dist/utility.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/bundle/dist/validate.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/bundle/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/asn1/error.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/asn1/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/asn1/length.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/asn1/obj.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/asn1/parse.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/asn1/tag.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/crypto.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/dsse.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/encoding.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/json.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/oid.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/pem.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/rfc3161/error.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/rfc3161/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/rfc3161/timestamp.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/rfc3161/tstinfo.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/stream.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/x509/cert.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/x509/ext.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/x509/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/dist/x509/sct.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/core/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/envelope.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/events.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/google/api/field_behavior.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/google/protobuf/any.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/google/protobuf/descriptor.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/google/protobuf/timestamp.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/rekor/v2/dsse.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/rekor/v2/entry.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/rekor/v2/hashedrekord.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/rekor/v2/verifier.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/sigstore_bundle.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/sigstore_common.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/sigstore_rekor.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/sigstore_trustroot.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/__generated__/sigstore_verification.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/dist/rekor/v2/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/protobuf-specs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/bundler/base.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/bundler/bundle.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/bundler/dsse.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/bundler/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/bundler/message.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/config.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/error.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/external/error.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/external/fetch.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/external/fulcio.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/external/rekor-v2.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/external/rekor.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/external/tsa.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/identity/ci.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/identity/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/identity/provider.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/signer/fulcio/ca.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/signer/fulcio/ephemeral.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/signer/fulcio/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/signer/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/signer/signer.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/types/fetch.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/util/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/util/oidc.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/util/ua.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/witness/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/witness/tlog/client.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/witness/tlog/entry.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/witness/tlog/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/witness/tsa/client.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/witness/tsa/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/dist/witness/witness.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/sign/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/tuf/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/tuf/dist/appdata.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/tuf/dist/client.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/tuf/dist/error.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/tuf/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/tuf/dist/target.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/tuf/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/tuf/seeds.json
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/bundle/dsse.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/bundle/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/bundle/message.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/error.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/key/certificate.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/key/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/key/sct.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/policy.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/shared.types.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/timestamp/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/timestamp/tsa.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/tlog/checkpoint.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/tlog/dsse.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/tlog/hashedrekord.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/tlog/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/tlog/intoto.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/tlog/merkle.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/tlog/set.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/trust/filter.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/trust/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/trust/trust.types.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/dist/verifier.js
/opt/homebrew/lib/node_modules/npm/node_modules/@sigstore/verify/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/canonical-json/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/canonical-json/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/canonical-json/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/base.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/delegations.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/error.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/file.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/key.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/metadata.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/role.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/root.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/signature.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/snapshot.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/targets.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/timestamp.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/utils/guard.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/utils/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/utils/key.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/utils/oid.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/utils/types.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/dist/utils/verify.js
/opt/homebrew/lib/node_modules/npm/node_modules/@tufjs/models/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/abbrev/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/abbrev/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/abbrev/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/agent-base/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/agent-base/dist/helpers.js
/opt/homebrew/lib/node_modules/npm/node_modules/agent-base/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/agent-base/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/aproba/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/aproba/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/aproba/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/archy/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/archy/examples/beep.js
/opt/homebrew/lib/node_modules/npm/node_modules/archy/examples/multi_line.js
/opt/homebrew/lib/node_modules/npm/node_modules/archy/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/archy/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/bin-target.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/check-bin.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/check-bins.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/fix-bin.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/get-node-modules.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/get-paths.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/get-prefix.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/is-windows.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/link-bin.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/link-bins.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/link-gently.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/link-mans.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/man-target.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/lib/shim-bin.js
/opt/homebrew/lib/node_modules/npm/node_modules/bin-links/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/binary-extensions/binary-extensions.json
/opt/homebrew/lib/node_modules/npm/node_modules/binary-extensions/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/binary-extensions/license
/opt/homebrew/lib/node_modules/npm/node_modules/binary-extensions/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/content/path.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/content/read.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/content/rm.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/content/write.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/entry-index.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/get.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/memoization.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/put.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/rm.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/util/glob.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/util/hash-to-segments.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/util/tmp.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/lib/verify.js
/opt/homebrew/lib/node_modules/npm/node_modules/cacache/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/chalk/license
/opt/homebrew/lib/node_modules/npm/node_modules/chalk/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/chalk/source/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/chalk/source/utilities.js
/opt/homebrew/lib/node_modules/npm/node_modules/chalk/source/vendor/ansi-styles/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/chalk/source/vendor/supports-color/browser.js
/opt/homebrew/lib/node_modules/npm/node_modules/chalk/source/vendor/supports-color/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/chownr/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/chownr/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/chownr/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/chownr/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/chownr/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/chownr/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/ci-info/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/ci-info/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/ci-info/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/ci-info/vendors.json
/opt/homebrew/lib/node_modules/npm/node_modules/cidr-regex/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/cidr-regex/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/cidr-regex/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/cmd-shim/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/cmd-shim/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/cmd-shim/lib/to-batch-syntax.js
/opt/homebrew/lib/node_modules/npm/node_modules/cmd-shim/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/common-ancestor-path/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/common-ancestor-path/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/common-ancestor-path/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/common-ancestor-path/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/common-ancestor-path/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/common-ancestor-path/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/cssesc/LICENSE-MIT.txt
/opt/homebrew/lib/node_modules/npm/node_modules/cssesc/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/cssesc/bin/cssesc
/opt/homebrew/lib/node_modules/npm/node_modules/cssesc/cssesc.js
/opt/homebrew/lib/node_modules/npm/node_modules/cssesc/man/cssesc.1
/opt/homebrew/lib/node_modules/npm/node_modules/cssesc/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/debug/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/debug/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/debug/src/browser.js
/opt/homebrew/lib/node_modules/npm/node_modules/debug/src/common.js
/opt/homebrew/lib/node_modules/npm/node_modules/debug/src/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/debug/src/node.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/CONTRIBUTING.md
/opt/homebrew/lib/node_modules/npm/node_modules/diff/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/diff/dist/diff.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/dist/diff.min.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/eslint.config.mjs
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/convert/dmp.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/convert/xml.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/diff/array.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/diff/base.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/diff/character.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/diff/css.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/diff/json.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/diff/line.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/diff/sentence.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/diff/word.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/patch/apply.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/patch/create.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/patch/line-endings.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/patch/parse.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/patch/reverse.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/types.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/util/array.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/util/distance-iterator.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/util/params.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libcjs/util/string.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/convert/dmp.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/convert/xml.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/diff/array.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/diff/base.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/diff/character.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/diff/css.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/diff/json.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/diff/line.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/diff/sentence.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/diff/word.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/patch/apply.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/patch/create.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/patch/line-endings.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/patch/parse.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/patch/reverse.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/types.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/util/array.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/util/distance-iterator.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/util/params.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/libesm/util/string.js
/opt/homebrew/lib/node_modules/npm/node_modules/diff/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/diff/release-notes.md
/opt/homebrew/lib/node_modules/npm/node_modules/env-paths/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/env-paths/license
/opt/homebrew/lib/node_modules/npm/node_modules/env-paths/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/dist/backoff.js
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/dist/delay/always/always.delay.js
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/dist/delay/delay.base.js
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/dist/delay/delay.factory.js
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/dist/delay/delay.interface.js
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/dist/delay/skip-first/skip-first.delay.js
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/dist/jitter/full/full.jitter.js
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/dist/jitter/jitter.factory.js
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/dist/jitter/no/no.jitter.js
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/dist/options.js
/opt/homebrew/lib/node_modules/npm/node_modules/exponential-backoff/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/fastest-levenshtein/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/fastest-levenshtein/bench.js
/opt/homebrew/lib/node_modules/npm/node_modules/fastest-levenshtein/esm/mod.js
/opt/homebrew/lib/node_modules/npm/node_modules/fastest-levenshtein/mod.js
/opt/homebrew/lib/node_modules/npm/node_modules/fastest-levenshtein/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/fastest-levenshtein/test.js
/opt/homebrew/lib/node_modules/npm/node_modules/fs-minipass/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/fs-minipass/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/fs-minipass/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/glob/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/commonjs/glob.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/commonjs/has-magic.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/commonjs/ignore.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/commonjs/pattern.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/commonjs/processor.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/commonjs/walker.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/esm/glob.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/esm/has-magic.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/esm/ignore.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/esm/pattern.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/esm/processor.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/dist/esm/walker.js
/opt/homebrew/lib/node_modules/npm/node_modules/glob/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/graceful-fs/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/graceful-fs/clone.js
/opt/homebrew/lib/node_modules/npm/node_modules/graceful-fs/graceful-fs.js
/opt/homebrew/lib/node_modules/npm/node_modules/graceful-fs/legacy-streams.js
/opt/homebrew/lib/node_modules/npm/node_modules/graceful-fs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/graceful-fs/polyfills.js
/opt/homebrew/lib/node_modules/npm/node_modules/hosted-git-info/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/hosted-git-info/lib/from-url.js
/opt/homebrew/lib/node_modules/npm/node_modules/hosted-git-info/lib/hosts.js
/opt/homebrew/lib/node_modules/npm/node_modules/hosted-git-info/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/hosted-git-info/lib/parse-url.js
/opt/homebrew/lib/node_modules/npm/node_modules/hosted-git-info/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/http-cache-semantics/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/http-cache-semantics/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/http-cache-semantics/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/http-proxy-agent/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/http-proxy-agent/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/http-proxy-agent/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/https-proxy-agent/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/https-proxy-agent/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/https-proxy-agent/dist/parse-proxy-response.js
/opt/homebrew/lib/node_modules/npm/node_modules/https-proxy-agent/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/dbcs-codec.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/dbcs-data.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/internal.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/sbcs-codec.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/sbcs-data-generated.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/sbcs-data.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/tables/big5-added.json
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/tables/cp936.json
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/tables/cp949.json
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/tables/cp950.json
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/tables/eucjp.json
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/tables/gb18030-ranges.json
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/tables/gbk-added.json
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/tables/shiftjis.json
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/utf16.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/utf32.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/encodings/utf7.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/lib/bom-handling.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/lib/streams.js
/opt/homebrew/lib/node_modules/npm/node_modules/iconv-lite/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/ignore-walk/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/ignore-walk/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/ignore-walk/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/ini/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/ini/lib/ini.js
/opt/homebrew/lib/node_modules/npm/node_modules/ini/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/init-package-json/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/init-package-json/lib/default-input.js
/opt/homebrew/lib/node_modules/npm/node_modules/init-package-json/lib/init-package-json.js
/opt/homebrew/lib/node_modules/npm/node_modules/init-package-json/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/ip-address/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/ip-address/dist/address-error.js
/opt/homebrew/lib/node_modules/npm/node_modules/ip-address/dist/common.js
/opt/homebrew/lib/node_modules/npm/node_modules/ip-address/dist/ip-address.js
/opt/homebrew/lib/node_modules/npm/node_modules/ip-address/dist/ipv4.js
/opt/homebrew/lib/node_modules/npm/node_modules/ip-address/dist/ipv6.js
/opt/homebrew/lib/node_modules/npm/node_modules/ip-address/dist/v4/constants.js
/opt/homebrew/lib/node_modules/npm/node_modules/ip-address/dist/v6/constants.js
/opt/homebrew/lib/node_modules/npm/node_modules/ip-address/dist/v6/helpers.js
/opt/homebrew/lib/node_modules/npm/node_modules/ip-address/dist/v6/regular-expressions.js
/opt/homebrew/lib/node_modules/npm/node_modules/ip-address/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/is-cidr/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/is-cidr/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/is-cidr/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/isexe/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/json-parse-even-better-errors/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/json-parse-even-better-errors/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/json-parse-even-better-errors/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/json-stringify-nice/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/json-stringify-nice/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/json-stringify-nice/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/jsonparse/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/jsonparse/bench.js
/opt/homebrew/lib/node_modules/npm/node_modules/jsonparse/examples/twitterfeed.js
/opt/homebrew/lib/node_modules/npm/node_modules/jsonparse/jsonparse.js
/opt/homebrew/lib/node_modules/npm/node_modules/jsonparse/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/jsonparse/samplejson/basic.json
/opt/homebrew/lib/node_modules/npm/node_modules/jsonparse/samplejson/basic2.json
/opt/homebrew/lib/node_modules/npm/node_modules/just-diff/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/just-diff/index.cjs
/opt/homebrew/lib/node_modules/npm/node_modules/just-diff/index.mjs
/opt/homebrew/lib/node_modules/npm/node_modules/just-diff/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/just-diff/rollup.config.js
/opt/homebrew/lib/node_modules/npm/node_modules/just-diff-apply/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/just-diff-apply/index.cjs
/opt/homebrew/lib/node_modules/npm/node_modules/just-diff-apply/index.mjs
/opt/homebrew/lib/node_modules/npm/node_modules/just-diff-apply/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/just-diff-apply/rollup.config.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmaccess/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmaccess/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmaccess/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmaccess/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmdiff/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmdiff/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmdiff/lib/format-diff.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmdiff/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmdiff/lib/should-print-patch.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmdiff/lib/tarball.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmdiff/lib/untar.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmdiff/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmexec/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmexec/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmexec/lib/file-exists.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmexec/lib/get-bin-from-manifest.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmexec/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmexec/lib/is-windows.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmexec/lib/no-tty.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmexec/lib/run-script.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmexec/lib/with-lock.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmexec/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmfund/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmfund/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmfund/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmfund/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmorg/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmorg/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmorg/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmorg/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmpack/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmpack/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmpack/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmpack/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmpublish/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmpublish/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmpublish/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmpublish/lib/provenance.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmpublish/lib/publish.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmpublish/lib/unpublish.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmpublish/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmsearch/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmsearch/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmsearch/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmsearch/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmteam/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmteam/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmteam/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmteam/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmversion/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmversion/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmversion/lib/commit.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmversion/lib/enforce-clean.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmversion/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmversion/lib/read-json.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmversion/lib/retrieve-tag.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmversion/lib/tag.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmversion/lib/version.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmversion/lib/write-json.js
/opt/homebrew/lib/node_modules/npm/node_modules/libnpmversion/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/lru-cache/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/lru-cache/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/lru-cache/dist/commonjs/index.min.js
/opt/homebrew/lib/node_modules/npm/node_modules/lru-cache/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/lru-cache/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/lru-cache/dist/esm/index.min.js
/opt/homebrew/lib/node_modules/npm/node_modules/lru-cache/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/lru-cache/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/lib/cache/entry.js
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/lib/cache/errors.js
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/lib/cache/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/lib/cache/key.js
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/lib/cache/policy.js
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/lib/fetch.js
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/lib/options.js
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/lib/pipeline.js
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/lib/remote.js
/opt/homebrew/lib/node_modules/npm/node_modules/make-fetch-happen/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/commonjs/assert-valid-pattern.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/commonjs/ast.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/commonjs/brace-expressions.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/commonjs/escape.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/commonjs/unescape.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/esm/assert-valid-pattern.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/esm/ast.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/esm/brace-expressions.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/esm/escape.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/dist/esm/unescape.js
/opt/homebrew/lib/node_modules/npm/node_modules/minimatch/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minipass/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minipass/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minipass/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-collect/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-collect/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-collect/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-fetch/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-fetch/lib/abort-error.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-fetch/lib/blob.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-fetch/lib/body.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-fetch/lib/fetch-error.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-fetch/lib/headers.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-fetch/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-fetch/lib/request.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-fetch/lib/response.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-fetch/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-flush/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-flush/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-pipeline/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-pipeline/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-pipeline/node_modules/minipass/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-pipeline/node_modules/minipass/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-pipeline/node_modules/minipass/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-pipeline/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-sized/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/minipass-sized/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minizlib/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/minizlib/dist/commonjs/constants.js
/opt/homebrew/lib/node_modules/npm/node_modules/minizlib/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/minizlib/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minizlib/dist/esm/constants.js
/opt/homebrew/lib/node_modules/npm/node_modules/minizlib/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/minizlib/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/minizlib/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/ms/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/ms/license.md
/opt/homebrew/lib/node_modules/npm/node_modules/ms/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/mute-stream/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/mute-stream/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/mute-stream/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/negotiator/HISTORY.md
/opt/homebrew/lib/node_modules/npm/node_modules/negotiator/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/negotiator/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/negotiator/lib/charset.js
/opt/homebrew/lib/node_modules/npm/node_modules/negotiator/lib/encoding.js
/opt/homebrew/lib/node_modules/npm/node_modules/negotiator/lib/language.js
/opt/homebrew/lib/node_modules/npm/node_modules/negotiator/lib/mediaType.js
/opt/homebrew/lib/node_modules/npm/node_modules/negotiator/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/.release-please-manifest.json
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/CHANGELOG.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/CODE_OF_CONDUCT.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/CONTRIBUTING.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/SECURITY.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/addon.gypi
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/bin/node-gyp.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/eslint.config.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/.release-please-manifest.json
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/data/ninja/build.ninja
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/data/win/large-pdb-shim.cc
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/docs/GypVsCMake.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/docs/Hacking.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/docs/InputFormatReference.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/docs/LanguageSpecification.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/docs/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/docs/Testing.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/docs/UserDocumentation.md
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/gyp
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/gyp.bat
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/gyp_main.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/MSVSNew.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/MSVSProject.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/MSVSSettings.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/MSVSSettings_test.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/MSVSToolFile.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/MSVSUserFile.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/MSVSUtil.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/MSVSVersion.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/__init__.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/common.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/common_test.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/easy_xml.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/easy_xml_test.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/flock_tool.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/__init__.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/analyzer.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/android.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/cmake.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/compile_commands_json.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/dump_dependency_json.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/eclipse.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/gypd.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/gypsh.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/make.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/msvs.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/msvs_test.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/ninja.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/ninja_test.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/xcode.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/generator/xcode_test.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/input.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/input_test.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/mac_tool.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/msvs_emulation.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/ninja_syntax.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/simple_copy.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/win_tool.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/xcode_emulation.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/xcode_emulation_test.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/xcode_ninja.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/xcodeproj_file.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/gyp/xml_fix.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/LICENSE.APACHE
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/LICENSE.BSD
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/__init__.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/_elffile.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/_manylinux.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/_musllinux.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/_parser.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/_structures.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/_tokenizer.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/markers.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/metadata.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/py.typed
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/requirements.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/specifiers.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/tags.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/utils.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pylib/packaging/version.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/pyproject.toml
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/release-please-config.json
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/gyp/test_gyp.py
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/Find-VisualStudio.cs
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/build.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/clean.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/configure.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/create-config-gypi.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/download.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/find-node-directory.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/find-python.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/find-visualstudio.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/install.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/list.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/log.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/node-gyp.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/process-release.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/rebuild.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/remove.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/lib/util.js
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/macOS_Catalina_acid_test.sh
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/release-please-config.json
/opt/homebrew/lib/node_modules/npm/node_modules/node-gyp/src/win_delay_load_hook.cc
/opt/homebrew/lib/node_modules/npm/node_modules/nopt/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/nopt/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/nopt/bin/nopt.js
/opt/homebrew/lib/node_modules/npm/node_modules/nopt/lib/debug.js
/opt/homebrew/lib/node_modules/npm/node_modules/nopt/lib/nopt-lib.js
/opt/homebrew/lib/node_modules/npm/node_modules/nopt/lib/nopt.js
/opt/homebrew/lib/node_modules/npm/node_modules/nopt/lib/type-defs.js
/opt/homebrew/lib/node_modules/npm/node_modules/nopt/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/npm-audit-report/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/npm-audit-report/lib/colors.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-audit-report/lib/exit-code.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-audit-report/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-audit-report/lib/reporters/detail.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-audit-report/lib/reporters/install.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-audit-report/lib/reporters/json.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-audit-report/lib/reporters/quiet.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-audit-report/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/npm-bundled/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/npm-bundled/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-bundled/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/npm-install-checks/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/npm-install-checks/lib/current-env.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-install-checks/lib/dev-engines.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-install-checks/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-install-checks/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/npm-normalize-package-bin/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/npm-normalize-package-bin/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-normalize-package-bin/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/npm-package-arg/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/npm-package-arg/lib/npa.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-package-arg/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/npm-packlist/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/npm-packlist/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-packlist/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/npm-pick-manifest/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/npm-pick-manifest/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-pick-manifest/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/npm-profile/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/npm-profile/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-profile/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/npm-registry-fetch/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/npm-registry-fetch/lib/auth.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-registry-fetch/lib/check-response.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-registry-fetch/lib/default-opts.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-registry-fetch/lib/errors.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-registry-fetch/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-registry-fetch/lib/json-stream.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-registry-fetch/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/npm-user-validate/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/npm-user-validate/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/npm-user-validate/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/p-map/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/p-map/license
/opt/homebrew/lib/node_modules/npm/node_modules/p-map/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/bin/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/dir.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/fetcher.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/file.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/git.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/registry.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/remote.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/util/add-git-sha.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/util/cache-dir.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/util/is-package-bin.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/util/npm.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/util/protected.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/util/tar-create-options.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/lib/util/trailing-slashes.js
/opt/homebrew/lib/node_modules/npm/node_modules/pacote/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/parse-conflict-json/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/parse-conflict-json/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/parse-conflict-json/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/path-scurry/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/path-scurry/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/path-scurry/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/path-scurry/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/path-scurry/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/path-scurry/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/API.md
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/LICENSE-MIT
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/parser.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/processor.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/attribute.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/className.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/combinator.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/comment.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/constructors.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/container.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/guards.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/id.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/namespace.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/nesting.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/node.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/pseudo.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/root.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/selector.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/string.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/tag.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/types.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/selectors/universal.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/sortAscending.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/tokenTypes.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/tokenize.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/util/ensureObject.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/util/getProp.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/util/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/util/stripComments.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/dist/util/unesc.js
/opt/homebrew/lib/node_modules/npm/node_modules/postcss-selector-parser/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/proc-log/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/proc-log/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/proc-log/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/proggy/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/proggy/lib/client.js
/opt/homebrew/lib/node_modules/npm/node_modules/proggy/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/proggy/lib/tracker.js
/opt/homebrew/lib/node_modules/npm/node_modules/proggy/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/promise-all-reject-late/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/promise-all-reject-late/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/promise-all-reject-late/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/promise-call-limit/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/promise-call-limit/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/promise-call-limit/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/promise-call-limit/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/promise-call-limit/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/promise-call-limit/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/promzard/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/promzard/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/promzard/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/.travis.yml
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/bin/qrcode-terminal.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/example/basic.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/example/basic.png
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/example/callback.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/example/small-qrcode.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/lib/main.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/vendor/QRCode/QR8bitByte.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/vendor/QRCode/QRBitBuffer.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/vendor/QRCode/QRErrorCorrectLevel.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/vendor/QRCode/QRMaskPattern.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/vendor/QRCode/QRMath.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/vendor/QRCode/QRMode.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/vendor/QRCode/QRPolynomial.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/vendor/QRCode/QRRSBlock.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/vendor/QRCode/QRUtil.js
/opt/homebrew/lib/node_modules/npm/node_modules/qrcode-terminal/vendor/QRCode/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/read/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/read/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/read/dist/commonjs/read.js
/opt/homebrew/lib/node_modules/npm/node_modules/read/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/read/dist/esm/read.js
/opt/homebrew/lib/node_modules/npm/node_modules/read/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/read-cmd-shim/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/read-cmd-shim/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/read-cmd-shim/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/safer-buffer/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/safer-buffer/Porting-Buffer.md
/opt/homebrew/lib/node_modules/npm/node_modules/safer-buffer/dangerous.js
/opt/homebrew/lib/node_modules/npm/node_modules/safer-buffer/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/safer-buffer/safer.js
/opt/homebrew/lib/node_modules/npm/node_modules/safer-buffer/tests.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/semver/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/semver/bin/semver.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/classes/comparator.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/classes/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/classes/range.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/classes/semver.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/clean.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/cmp.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/coerce.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/compare-build.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/compare-loose.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/compare.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/diff.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/eq.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/gt.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/gte.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/inc.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/lt.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/lte.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/major.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/minor.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/neq.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/parse.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/patch.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/prerelease.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/rcompare.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/rsort.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/satisfies.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/sort.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/functions/valid.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/internal/constants.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/internal/debug.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/internal/identifiers.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/internal/lrucache.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/internal/parse-options.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/internal/re.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/semver/preload.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/range.bnf
/opt/homebrew/lib/node_modules/npm/node_modules/semver/ranges/gtr.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/ranges/intersects.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/ranges/ltr.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/ranges/max-satisfying.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/ranges/min-satisfying.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/ranges/min-version.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/ranges/outside.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/ranges/simplify.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/ranges/subset.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/ranges/to-comparators.js
/opt/homebrew/lib/node_modules/npm/node_modules/semver/ranges/valid.js
/opt/homebrew/lib/node_modules/npm/node_modules/signal-exit/LICENSE.txt
/opt/homebrew/lib/node_modules/npm/node_modules/signal-exit/dist/cjs/browser.js
/opt/homebrew/lib/node_modules/npm/node_modules/signal-exit/dist/cjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/signal-exit/dist/cjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/signal-exit/dist/cjs/signals.js
/opt/homebrew/lib/node_modules/npm/node_modules/signal-exit/dist/mjs/browser.js
/opt/homebrew/lib/node_modules/npm/node_modules/signal-exit/dist/mjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/signal-exit/dist/mjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/signal-exit/dist/mjs/signals.js
/opt/homebrew/lib/node_modules/npm/node_modules/signal-exit/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/sigstore/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/sigstore/dist/config.js
/opt/homebrew/lib/node_modules/npm/node_modules/sigstore/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/sigstore/dist/sigstore.js
/opt/homebrew/lib/node_modules/npm/node_modules/sigstore/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/smart-buffer/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/smart-buffer/build/smartbuffer.js
/opt/homebrew/lib/node_modules/npm/node_modules/smart-buffer/build/utils.js
/opt/homebrew/lib/node_modules/npm/node_modules/smart-buffer/docs/ROADMAP.md
/opt/homebrew/lib/node_modules/npm/node_modules/smart-buffer/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/socks/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/socks/build/client/socksclient.js
/opt/homebrew/lib/node_modules/npm/node_modules/socks/build/common/constants.js
/opt/homebrew/lib/node_modules/npm/node_modules/socks/build/common/helpers.js
/opt/homebrew/lib/node_modules/npm/node_modules/socks/build/common/receivebuffer.js
/opt/homebrew/lib/node_modules/npm/node_modules/socks/build/common/util.js
/opt/homebrew/lib/node_modules/npm/node_modules/socks/build/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/socks/docs/examples/index.md
/opt/homebrew/lib/node_modules/npm/node_modules/socks/docs/examples/javascript/associateExample.md
/opt/homebrew/lib/node_modules/npm/node_modules/socks/docs/examples/javascript/bindExample.md
/opt/homebrew/lib/node_modules/npm/node_modules/socks/docs/examples/javascript/connectExample.md
/opt/homebrew/lib/node_modules/npm/node_modules/socks/docs/examples/typescript/associateExample.md
/opt/homebrew/lib/node_modules/npm/node_modules/socks/docs/examples/typescript/bindExample.md
/opt/homebrew/lib/node_modules/npm/node_modules/socks/docs/examples/typescript/connectExample.md
/opt/homebrew/lib/node_modules/npm/node_modules/socks/docs/index.md
/opt/homebrew/lib/node_modules/npm/node_modules/socks/docs/migratingFromV1.md
/opt/homebrew/lib/node_modules/npm/node_modules/socks/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/socks-proxy-agent/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/socks-proxy-agent/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/socks-proxy-agent/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-exceptions/deprecated.json
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-exceptions/index.json
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-exceptions/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-expression-parse/AUTHORS
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-expression-parse/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-expression-parse/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-expression-parse/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-expression-parse/parse.js
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-expression-parse/scan.js
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-license-ids/deprecated.json
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-license-ids/index.json
/opt/homebrew/lib/node_modules/npm/node_modules/spdx-license-ids/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/ssri/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/ssri/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/ssri/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/supports-color/browser.js
/opt/homebrew/lib/node_modules/npm/node_modules/supports-color/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/supports-color/license
/opt/homebrew/lib/node_modules/npm/node_modules/supports-color/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/tar/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/create.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/cwd-error.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/extract.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/get-write-flag.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/header.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/large-numbers.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/list.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/make-command.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/mkdir.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/mode-fix.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/normalize-unicode.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/normalize-windows-path.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/options.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/pack.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/parse.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/path-reservations.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/pax.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/read-entry.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/replace.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/strip-absolute-path.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/strip-trailing-slashes.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/symlink-error.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/types.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/unpack.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/update.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/warn-method.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/winchars.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/commonjs/write-entry.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/create.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/cwd-error.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/extract.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/get-write-flag.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/header.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/large-numbers.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/list.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/make-command.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/mkdir.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/mode-fix.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/normalize-unicode.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/normalize-windows-path.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/options.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/pack.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/parse.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/path-reservations.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/pax.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/read-entry.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/replace.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/strip-absolute-path.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/strip-trailing-slashes.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/symlink-error.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/types.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/unpack.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/update.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/warn-method.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/winchars.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/dist/esm/write-entry.js
/opt/homebrew/lib/node_modules/npm/node_modules/tar/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/text-table/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/text-table/example/align.js
/opt/homebrew/lib/node_modules/npm/node_modules/text-table/example/center.js
/opt/homebrew/lib/node_modules/npm/node_modules/text-table/example/dotalign.js
/opt/homebrew/lib/node_modules/npm/node_modules/text-table/example/doubledot.js
/opt/homebrew/lib/node_modules/npm/node_modules/text-table/example/table.js
/opt/homebrew/lib/node_modules/npm/node_modules/text-table/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/text-table/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/lib/factory.js
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/src/factory.js
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/src/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/translations/da.js
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/translations/de.js
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/translations/en-short.js
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/translations/en.js
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/translations/es.js
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/translations/fa.js
/opt/homebrew/lib/node_modules/npm/node_modules/tiny-relative-date/translations/ne.js
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/dist/index.cjs
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/dist/index.d.cts
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/dist/index.d.mts
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/dist/index.mjs
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/fdir/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/fdir/dist/index.cjs
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/fdir/dist/index.d.cts
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/fdir/dist/index.d.mts
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/fdir/dist/index.mjs
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/fdir/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/picomatch/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/picomatch/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/picomatch/lib/constants.js
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/picomatch/lib/parse.js
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/picomatch/lib/picomatch.js
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/picomatch/lib/scan.js
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/picomatch/lib/utils.js
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/picomatch/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/node_modules/picomatch/posix.js
/opt/homebrew/lib/node_modules/npm/node_modules/tinyglobby/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/treeverse/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/treeverse/lib/breadth.js
/opt/homebrew/lib/node_modules/npm/node_modules/treeverse/lib/depth-descent.js
/opt/homebrew/lib/node_modules/npm/node_modules/treeverse/lib/depth.js
/opt/homebrew/lib/node_modules/npm/node_modules/treeverse/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/treeverse/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/tuf-js/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/tuf-js/dist/config.js
/opt/homebrew/lib/node_modules/npm/node_modules/tuf-js/dist/error.js
/opt/homebrew/lib/node_modules/npm/node_modules/tuf-js/dist/fetcher.js
/opt/homebrew/lib/node_modules/npm/node_modules/tuf-js/dist/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/tuf-js/dist/store.js
/opt/homebrew/lib/node_modules/npm/node_modules/tuf-js/dist/updater.js
/opt/homebrew/lib/node_modules/npm/node_modules/tuf-js/dist/utils/tmpfile.js
/opt/homebrew/lib/node_modules/npm/node_modules/tuf-js/dist/utils/url.js
/opt/homebrew/lib/node_modules/npm/node_modules/tuf-js/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/util-deprecate/History.md
/opt/homebrew/lib/node_modules/npm/node_modules/util-deprecate/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/util-deprecate/browser.js
/opt/homebrew/lib/node_modules/npm/node_modules/util-deprecate/node.js
/opt/homebrew/lib/node_modules/npm/node_modules/util-deprecate/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/validate-npm-package-name/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/validate-npm-package-name/lib/builtin-modules.json
/opt/homebrew/lib/node_modules/npm/node_modules/validate-npm-package-name/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/validate-npm-package-name/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/walk-up-path/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/walk-up-path/dist/commonjs/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/walk-up-path/dist/commonjs/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/walk-up-path/dist/esm/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/walk-up-path/dist/esm/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/walk-up-path/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/which/LICENSE
/opt/homebrew/lib/node_modules/npm/node_modules/which/README.md
/opt/homebrew/lib/node_modules/npm/node_modules/which/bin/which.js
/opt/homebrew/lib/node_modules/npm/node_modules/which/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/which/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/write-file-atomic/LICENSE.md
/opt/homebrew/lib/node_modules/npm/node_modules/write-file-atomic/lib/index.js
/opt/homebrew/lib/node_modules/npm/node_modules/write-file-atomic/package.json
/opt/homebrew/lib/node_modules/npm/node_modules/yallist/package.json
/opt/homebrew/lib/node_modules/npm/npmrc
/opt/homebrew/lib/node_modules/npm/package.json
==> Summary
🍺  /opt/homebrew/Cellar/node@24/24.22.3_2: 2,103 files, 82.7MB
==> Cleanup
Removing: /opt/homebrew/Cellar/gh/2.86.0... (222 files, 36.3MB)
Removing: /opt/homebrew/Cellar/python@3.12/3.12.12_2... (4,001 files, 78.2MB)
Disable this behaviour by setting `HOMEBREW_NO_INSTALL_CLEANUP=1`.
Hide these hints with `HOMEBREW_NO_ENV_HINTS=1` (see `man brew`).
==> Caveats
zsh completions and functions have been installed to:
  /opt/homebrew/share/zsh/site-functions
zsh completions have been installed to:
  /opt/homebrew/share/zsh/site-functions
==> python@3.12
Python is installed as
  /opt/homebrew/bin/python3.12

Unversioned and major-versioned symlinks `python`, `python3`, `python-config`, `python3-config`, `pip`, `pip3`, etc. pointing to
`python3.12`, `python3.12-config`, `pip3.12` etc., respectively, are installed into
  /opt/homebrew/opt/python@3.12/libexec/bin

If you do not need a specific version of Python, and always want Homebrew's `python3` in your PATH:
  brew install python3

`idle3.12` requires tkinter, which is available separately:
  brew install python-tk@3.12

`dbm.gnu` is available separately:
  brew install python-gdbm@3.12

For more information about Homebrew and Python, see: https://docs.brew.sh/Homebrew-and-Python
==> git
The Tcl/Tk GUIs (e.g. gitk, git-gui) are now in the `git-gui` formula.
Subversion interoperability (git-svn) is now in the `git-svn` formula.
==> node@24
node@24 is keg-only, which means it was not symlinked into /opt/homebrew,
because this is an alternate version of another formula.

If you need to have node@24 first in your PATH, run:
  printf '%s
' export\ PATH\=/opt/homebrew/opt/node@24/bin:\$PATH >> ~/.zshrc

For compilers to find node@24 you may need to set:
  export LDFLAGS=-L/opt/homebrew/opt/node@24/lib
  export CPPFLAGS=-I/opt/homebrew/opt/node@24/include
[exit 1]
```

```
$ /opt/homebrew/opt/python@3.12/bin/python3.12 -m pip install --user --break-system-packages ziglang==0.16.0

```
$ /opt/homebrew/opt/python@3.12/bin/python3.12 -m pip install --user --break-system-packages ziglang==0.16.0 2>&1 | tail -2
  Consider adding this directory to PATH or, if you prefer to suppress this warning, use --no-warn-script-location.
Successfully installed ziglang-0.16.0
[exit 0]
```

```
$ node --version
v24.22.3
[exit 0]
```

```
$ /opt/homebrew/opt/llvm@18/bin/clang --print-targets | grep -i wasm
    wasm32      - WebAssembly 32-bit
    wasm64      - WebAssembly 64-bit
[exit 0]
```

## JSPI check

```
$ /opt/homebrew/opt/llvm@18/bin/clang --target=wasm32 -O1 -nostdlib -Wl,--no-entry -o t.wasm t.c

[exit 0]
```

```
$ node jspi.mjs
14
[exit 0]
```

## Test binaries

```
$ clang -arch arm64e -O1 -o hello_dyn hello.c

[exit 0]
```

```
$ clang -arch arm64 -O1 -o hello_dyn_arm64 hello.c

[exit 0]
```

```
$ clang -arch arm64e -static -nostdlib -e _start -o hello_static static.c
static.c:3:18: error: unknown AArch64 fixup kind!
    3 |     "mov x0, #1
 adr x1, msg
 mov x2, #3
 mov x16, #4
 svc #0x80
"
      |                  ^
<inline asm>:2:2: note: instantiated into assembly here
    2 |  adr x1, msg
      |  ^
1 error generated.
[exit 1]
```

```
$ clang -arch arm64e -nostdlib -e _start -Wl,-static -o hello_static static.c
static.c:3:18: error: unknown AArch64 fixup kind!
    3 |     "mov x0, #1
 adr x1, msg
 mov x2, #3
 mov x16, #4
 svc #0x80
"
      |                  ^
<inline asm>:2:2: note: instantiated into assembly here
    2 |  adr x1, msg
      |  ^
1 error generated.
[exit 1]
```

```
$ file hello_dyn
hello_dyn: Mach-O 64-bit executable arm64e
[exit 0]
```

```
$ otool -hlv hello_dyn | head -60
hello_dyn:
Mach header
      magic  cputype cpusubtype  caps    filetype ncmds sizeofcmds      flags
MH_MAGIC_64    ARM64          E USR01     EXECUTE    17       1136   NOUNDEFS DYLDLINK TWOLEVEL PIE
Load command 0
      cmd LC_SEGMENT_64
  cmdsize 72
  segname __PAGEZERO
   vmaddr 0x0000000000000000
   vmsize 0x0000000100000000
  fileoff 0
 filesize 0
  maxprot ---
 initprot ---
   nsects 0
    flags (none)
Load command 1
      cmd LC_SEGMENT_64
  cmdsize 392
  segname __TEXT
   vmaddr 0x0000000100000000
   vmsize 0x0000000000004000
  fileoff 0
 filesize 16384
  maxprot r-x
 initprot r-x
   nsects 4
    flags (none)
Section
  sectname __text
   segname __TEXT
      addr 0x00000001000004b0
      size 0x0000000000000058
    offset 1200
     align 2^2 (4)
    reloff 0
    nreloc 0
      type S_REGULAR
attributes PURE_INSTRUCTIONS SOME_INSTRUCTIONS
 reserved1 0
 reserved2 0
Section
  sectname __auth_stubs
   segname __TEXT
      addr 0x0000000100000508
      size 0x0000000000000040
    offset 1288
     align 2^2 (4)
    reloff 0
    nreloc 0
      type S_SYMBOL_STUBS
attributes PURE_INSTRUCTIONS SOME_INSTRUCTIONS
 reserved1 0 (index into indirect symbol table)
 reserved2 16 (size of stubs)
Section
  sectname __cstring
   segname __TEXT
      addr 0x0000000100000548
      size 0x000000000000001d
    offset 1352
[exit 0]
```

```
$ codesign -dv hello_dyn
Executable=/Users/lucasgelfond/xnu-wasm-prep/bin/hello_dyn
Identifier=hello_dyn
Format=Mach-O thin (arm64e)
CodeDirectory v=20400 size=386 flags=0x20002(adhoc,linker-signed) hashes=9+0 location=embedded
Signature=adhoc
Info.plist=not bound
TeamIdentifier=not set
Sealed Resources=none
Internal requirements=none
[exit 0]
```

```
$ file hello_dyn_arm64
hello_dyn_arm64: Mach-O 64-bit executable arm64
[exit 0]
```

```
$ otool -hlv hello_dyn_arm64 | head -60
hello_dyn_arm64:
Mach header
      magic  cputype cpusubtype  caps    filetype ncmds sizeofcmds      flags
MH_MAGIC_64    ARM64        ALL  0x00     EXECUTE    17       1056   NOUNDEFS DYLDLINK TWOLEVEL PIE
Load command 0
      cmd LC_SEGMENT_64
  cmdsize 72
  segname __PAGEZERO
   vmaddr 0x0000000000000000
   vmsize 0x0000000100000000
  fileoff 0
 filesize 0
  maxprot ---
 initprot ---
   nsects 0
    flags (none)
Load command 1
      cmd LC_SEGMENT_64
  cmdsize 392
  segname __TEXT
   vmaddr 0x0000000100000000
   vmsize 0x0000000000004000
  fileoff 0
 filesize 16384
  maxprot r-x
 initprot r-x
   nsects 4
    flags (none)
Section
  sectname __text
   segname __TEXT
      addr 0x0000000100000460
      size 0x0000000000000054
    offset 1120
     align 2^2 (4)
    reloff 0
    nreloc 0
      type S_REGULAR
attributes PURE_INSTRUCTIONS SOME_INSTRUCTIONS
 reserved1 0
 reserved2 0
Section
  sectname __stubs
   segname __TEXT
      addr 0x00000001000004b4
      size 0x0000000000000030
    offset 1204
     align 2^2 (4)
    reloff 0
    nreloc 0
      type S_SYMBOL_STUBS
attributes PURE_INSTRUCTIONS SOME_INSTRUCTIONS
 reserved1 0 (index into indirect symbol table)
 reserved2 12 (size of stubs)
Section
  sectname __cstring
   segname __TEXT
      addr 0x00000001000004e4
      size 0x000000000000001d
    offset 1252
[exit 0]
```

```
$ codesign -dv hello_dyn_arm64
Executable=/Users/lucasgelfond/xnu-wasm-prep/bin/hello_dyn_arm64
Identifier=hello_dyn_arm64
Format=Mach-O thin (arm64)
CodeDirectory v=20400 size=392 flags=0x20002(adhoc,linker-signed) hashes=9+0 location=embedded
Signature=adhoc
Info.plist=not bound
TeamIdentifier=not set
Sealed Resources=none
Internal requirements=none
[exit 0]
```

```
$ ./hello_dyn
hello from pid 71232
write ok
[exit 0]
```

```
$ ./hello_dyn_arm64
hello from pid 71234
write ok
[exit 0]
```

```
$ ./hello_static
(eval):1: no such file or directory: ./hello_static
[exit 127]
```

```
$ clang -arch arm64e -static -nostdlib -e _start -o hello_static static.c
Undefined symbols for architecture arm64e:
  "_start", referenced from:
      <initial-undefines>
ld: symbol(s) not found for architecture arm64e
clang: error: linker command failed with exit code 1 (use -v to see invocation)
[exit 1]
```

```
$ clang -arch arm64e -nostdlib -e _start -Wl,-static -o hello_static static.c
Undefined symbols for architecture arm64e:
  "_start", referenced from:
      <initial-undefines>
ld: symbol(s) not found for architecture arm64e
clang: error: linker command failed with exit code 1 (use -v to see invocation)
[exit 1]
```

```
$ file hello_static
hello_static: cannot open `hello_static' (No such file or directory)
[exit 0]
```

```
$ otool -hlv hello_static | head -30
error: /Library/Developer/CommandLineTools/usr/bin/otool-classic: can't open file: hello_static (No such file or directory)
[exit 0]
```

```
$ codesign -dv hello_static
hello_static: No such file or directory
[exit 1]
```

```
$ ./hello_static
(eval):1: no such file or directory: ./hello_static
[exit 127]
```

```
$ clang -arch arm64e -static -nostdlib -e __start -o hello_static static.c

[exit 0]
```

```
$ file hello_static
hello_static: Mach-O 64-bit executable arm64e
[exit 0]
```

```
$ otool -hlv hello_static | head -40
hello_static:
Mach header
      magic  cputype cpusubtype  caps    filetype ncmds sizeofcmds      flags
MH_MAGIC_64    ARM64          E USR00     EXECUTE     7        648   NOUNDEFS
Load command 0
      cmd LC_SEGMENT_64
  cmdsize 72
  segname __PAGEZERO
   vmaddr 0x0000000000000000
   vmsize 0x0000000100000000
  fileoff 0
 filesize 0
  maxprot ---
 initprot ---
   nsects 0
    flags (none)
Load command 1
      cmd LC_SEGMENT_64
  cmdsize 152
  segname __TEXT
   vmaddr 0x0000000100000000
   vmsize 0x0000000000004000
  fileoff 0
 filesize 16384
  maxprot r-x
 initprot r-x
   nsects 1
    flags (none)
Section
  sectname __text
   segname __TEXT
      addr 0x00000001000002e8
      size 0x0000000000000028
    offset 744
     align 2^2 (4)
    reloff 0
    nreloc 0
      type S_REGULAR
attributes PURE_INSTRUCTIONS SOME_INSTRUCTIONS
 reserved1 0
[exit 0]
```

```
$ codesign -dv hello_static
hello_static: code object is not signed at all
[exit 1]
```

```
$ ./hello_static

[exit 137]
```

```
$ codesign -s - hello_static_signed

[exit 0]
```

```
$ ./hello_static_signed

[exit 137]
```

```
$ log show --last 1m --predicate 'sender == "AppleMobileFileIntegrity" OR eventMessage CONTAINS "hello_static"' --style compact | tail -5
(eval):log:1: too many arguments
[exit 0]
```

## Root filesystem image
hello_static: ad-hoc-signed copy also SIGKILLed (137); the host refuses static arm64e binaries, so it has to run on the emulator.

```
$ hdiutil create -size 12g -type SPARSE -fs "Case-sensitive HFS+" -volname xnuroot /Users/lucasgelfond/xnu-wasm-prep/xnuroot
created: /Users/lucasgelfond/xnu-wasm-prep/xnuroot.sparseimage
[exit 0]
```

```
$ hdiutil attach /Users/lucasgelfond/xnu-wasm-prep/xnuroot.sparseimage
/dev/disk10         	GUID_partition_scheme          	
/dev/disk10s1       	EFI                            	
/dev/disk10s2       	Apple_HFS                      	/Volumes/xnuroot
[exit 0]
```
Deviation: 22 GiB free on the host, and the full cryptex dyld folder is ~18 GB, so only the arm64e cache files (dyld_shared_cache_arm64e*) were copied. x86_64 and the AOT caches were skipped.

```
$ ditto /usr/lib/dyld /Volumes/xnuroot/usr/lib/dyld
ditto: /Volumes/xnuroot/usr/lib/dyld: Operation not permitted
[exit 1]
```

```
$ for f in /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e*; do ditto $f /Volumes/xnuroot/System/Library/dyld/$(basename $f) || echo FAIL $f; done
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.01: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.01
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.02.dylddata: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.02.dylddata
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.03.dyldreadonly: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.03.dyldreadonly
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.04.dyldlinkedit: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.04.dyldlinkedit
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.05: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.05
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.06.dylddata: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.06.dylddata
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.07.dyldreadonly: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.07.dyldreadonly
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.08.dyldlinkedit: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.08.dyldlinkedit
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.09: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.09
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.10.dylddata: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.10.dylddata
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.11: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.11
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.12.dyldlinkedit: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.12.dyldlinkedit
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.atlas: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.atlas
ditto: /Volumes/xnuroot/System/Library/dyld/dyld_shared_cache_arm64e.map: Operation not permitted
FAIL /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e.map
[exit 0]
```

```
$ ditto /sbin/launchd /Volumes/xnuroot/sbin/launchd
ditto: /Volumes/xnuroot/sbin/launchd: Operation not permitted
[exit 1]
```

```
$ for f in /bin/sh /bin/zsh /bin/ls /bin/echo /bin/cat /bin/ps /usr/bin/env /usr/bin/uname; do ditto $f /Volumes/xnuroot$f || echo FAIL $f; done
ditto: /Volumes/xnuroot/bin/sh: Operation not permitted
FAIL /bin/sh
ditto: /Volumes/xnuroot/bin/zsh: Operation not permitted
FAIL /bin/zsh
ditto: /Volumes/xnuroot/bin/ls: Operation not permitted
FAIL /bin/ls
ditto: /Volumes/xnuroot/bin/echo: Operation not permitted
FAIL /bin/echo
ditto: /Volumes/xnuroot/bin/cat: Operation not permitted
FAIL /bin/cat
ditto: /Volumes/xnuroot/bin/ps: Operation not permitted
FAIL /bin/ps
ditto: /Volumes/xnuroot/usr/bin/env: Operation not permitted
FAIL /usr/bin/env
ditto: /Volumes/xnuroot/usr/bin/uname: Operation not permitted
FAIL /usr/bin/uname
[exit 0]
```

```
$ test -f /usr/lib/libSystem.B.dylib && ditto /usr/lib/libSystem.B.dylib /Volumes/xnuroot/usr/lib/ || echo 'libSystem.B.dylib not present as a file (shared cache only)'
libSystem.B.dylib not present as a file (shared cache only)
[exit 0]
```

```
$ ditto /Users/lucasgelfond/xnu-wasm-prep/bin /Volumes/xnuroot/test

[exit 0]
```

```
$ mkdir -p /Volumes/xnuroot/dev /Volumes/xnuroot/tmp /Volumes/xnuroot/var/tmp /Volumes/xnuroot/private/var /Volumes/xnuroot/etc /Volumes/xnuroot/System/Library/LaunchDaemons

[exit 0]
```

```
$ du -sh /Volumes/xnuroot
140K	/Volumes/xnuroot
[exit 0]
```

```
$ ls -la /Volumes/xnuroot/System/Library/dyld /Volumes/xnuroot/sbin /Volumes/xnuroot/bin /Volumes/xnuroot/usr/bin /Volumes/xnuroot/usr/lib /Volumes/xnuroot/test
/Volumes/xnuroot/bin:
total 0
drwxr-xr-x@  2 lucasgelfond  staff   68 Nov 28 15:20 .
drwxr-xr-x  13 lucasgelfond  staff  510 Nov 28 15:20 ..

/Volumes/xnuroot/sbin:
total 0
drwxr-xr-x@  2 lucasgelfond  staff   68 Nov 28 15:20 .
drwxr-xr-x  13 lucasgelfond  staff  510 Nov 28 15:20 ..

/Volumes/xnuroot/System/Library/dyld:
total 0
drwxr-xr-x@ 2 lucasgelfond  staff   68 Nov 28 15:20 .
drwxr-xr-x@ 4 lucasgelfond  staff  136 Nov 28 15:20 ..

/Volumes/xnuroot/test:
total 272
drwxr-xr-x@  2 lucasgelfond  staff    272 Nov 28 15:20 .
drwxr-xr-x  13 lucasgelfond  staff    510 Nov 28 15:20 ..
-rwxr-xr-x@  1 lucasgelfond  staff  33608 Nov 28 15:20 hello_dyn
-rwxr-xr-x@  1 lucasgelfond  staff  33616 Nov 28 15:20 hello_dyn_arm64
-rwxr-xr-x@  1 lucasgelfond  staff  16448 Nov 28 15:20 hello_static
-rwxr-xr-x@  1 lucasgelfond  staff  34784 Nov 28 15:20 hello_static_signed
-rw-r--r--@  1 lucasgelfond  staff    152 Nov 28 15:20 hello.c
-rw-r--r--@  1 lucasgelfond  staff    229 Nov 28 15:20 static.c

/Volumes/xnuroot/usr/bin:
total 0
drwxr-xr-x@ 2 lucasgelfond  staff   68 Nov 28 15:20 .
drwxr-xr-x@ 4 lucasgelfond  staff  136 Nov 28 15:20 ..

/Volumes/xnuroot/usr/lib:
total 0
drwxr-xr-x@ 2 lucasgelfond  staff   68 Nov 28 15:20 .
drwxr-xr-x@ 4 lucasgelfond  staff  136 Nov 28 15:20 ..
[exit 0]
```
Retry: ditto fails with EPERM because the sources carry the SIP 'restricted' BSD flag. Used plain cp, which drops the flags and keeps the bytes and embedded signatures identical (checked with cmp and codesign).

```
$ for f in /usr/lib/dyld /sbin/launchd /bin/sh /bin/zsh /bin/echo /bin/cat /bin/ps /usr/bin/env /usr/bin/uname; do cp $f /Volumes/xnuroot$f && cmp -s $f /Volumes/xnuroot$f || echo FAIL $f; done; echo files done
files done
[exit 0]
```

```
$ for f in /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_arm64e*; do cp $f /Volumes/xnuroot/System/Library/dyld/ || echo FAIL $f; done; echo cache done
cache done
[exit 0]
```

```
$ du -sh /Volumes/xnuroot
5.4G	/Volumes/xnuroot
[exit 0]
```

```
$ ls -la /Volumes/xnuroot/System/Library/dyld /Volumes/xnuroot/sbin /Volumes/xnuroot/bin /Volumes/xnuroot/usr/bin /Volumes/xnuroot/usr/lib
/Volumes/xnuroot/bin:
total 3936
drwxr-xr-x@  2 lucasgelfond  staff      272 Nov 28 15:21 .
drwxr-xr-x  13 lucasgelfond  staff      510 Nov 28 15:20 ..
-rwxr-xr-x@  1 lucasgelfond  staff   118800 Nov 28 15:21 cat
-rwxr-xr-x@  1 lucasgelfond  staff   100944 Nov 28 15:21 echo
-rwxr-xr-x@  1 lucasgelfond  staff   154208 Nov 28 15:21 ls
-rwxr-xr-x@  1 lucasgelfond  staff   170432 Nov 28 15:21 ps
-rwxr-xr-x@  1 lucasgelfond  staff   101040 Nov 28 15:21 sh
-rwxr-xr-x@  1 lucasgelfond  staff  1357312 Nov 28 15:21 zsh

/Volumes/xnuroot/sbin:
total 2416
drwxr-xr-x@  2 lucasgelfond  staff      102 Nov 28 15:21 .
drwxr-xr-x  13 lucasgelfond  staff      510 Nov 28 15:20 ..
-rwxr-xr-x@  1 lucasgelfond  staff  1236160 Nov 28 15:21 launchd

/Volumes/xnuroot/System/Library/dyld:
total 11376344
drwxr-xr-x@ 2 lucasgelfond  staff         578 Nov 28 15:21 .
drwxr-xr-x@ 4 lucasgelfond  staff         136 Nov 28 15:20 ..
-rwxr-xr-x@ 1 lucasgelfond  staff      573440 Nov 28 15:21 dyld_shared_cache_arm64e
-rwxr-xr-x@ 1 lucasgelfond  staff  1715355648 Nov 28 15:21 dyld_shared_cache_arm64e.01
-rwxr-xr-x@ 1 lucasgelfond  staff   234569728 Nov 28 15:21 dyld_shared_cache_arm64e.02.dylddata
-rwxr-xr-x@ 1 lucasgelfond  staff   127057920 Nov 28 15:21 dyld_shared_cache_arm64e.03.dyldreadonly
-rwxr-xr-x@ 1 lucasgelfond  staff   601341952 Nov 28 15:21 dyld_shared_cache_arm64e.04.dyldlinkedit
-rwxr-xr-x@ 1 lucasgelfond  staff  1819885568 Nov 28 15:21 dyld_shared_cache_arm64e.05
-rwxr-xr-x@ 1 lucasgelfond  staff   237125632 Nov 28 15:21 dyld_shared_cache_arm64e.06.dylddata
-rwxr-xr-x@ 1 lucasgelfond  staff     7290880 Nov 28 15:21 dyld_shared_cache_arm64e.07.dyldreadonly
-rwxr-xr-x@ 1 lucasgelfond  staff   617381888 Nov 28 15:21 dyld_shared_cache_arm64e.08.dyldlinkedit
-rwxr-xr-x@ 1 lucasgelfond  staff   182812672 Nov 28 15:21 dyld_shared_cache_arm64e.09
-rwxr-xr-x@ 1 lucasgelfond  staff    23199744 Nov 28 15:21 dyld_shared_cache_arm64e.10.dylddata
-rwxr-xr-x@ 1 lucasgelfond  staff       32768 Nov 28 15:21 dyld_shared_cache_arm64e.11
-rwxr-xr-x@ 1 lucasgelfond  staff   254345216 Nov 28 15:21 dyld_shared_cache_arm64e.12.dyldlinkedit
-rwxr-xr-x@ 1 lucasgelfond  staff     2372801 Nov 28 15:21 dyld_shared_cache_arm64e.atlas
-rwxr-xr-x@ 1 lucasgelfond  staff     1338214 Nov 28 15:21 dyld_shared_cache_arm64e.map

/Volumes/xnuroot/usr/bin:
total 400
drwxr-xr-x@ 2 lucasgelfond  staff     136 Nov 28 15:21 .
drwxr-xr-x@ 4 lucasgelfond  staff     136 Nov 28 15:20 ..
-rwxr-xr-x@ 1 lucasgelfond  staff  102176 Nov 28 15:21 env
-rwxr-xr-x@ 1 lucasgelfond  staff  101264 Nov 28 15:21 uname

/Volumes/xnuroot/usr/lib:
total 5008
drwxr-xr-x@ 2 lucasgelfond  staff      102 Nov 28 15:21 .
drwxr-xr-x@ 4 lucasgelfond  staff      136 Nov 28 15:20 ..
-rwxr-xr-x@ 1 lucasgelfond  staff  2562000 Nov 28 15:21 dyld
[exit 0]
```

```
$ codesign -dv /Volumes/xnuroot/sbin/launchd /Volumes/xnuroot/usr/lib/dyld 2>&1 | grep -E 'Executable|Identifier|Format'
Executable=/Volumes/xnuroot/sbin/launchd
Identifier=com.apple.xpc.launchd
Format=Mach-O universal (x86_64 arm64e)
TeamIdentifier=not set
Executable=/Volumes/xnuroot/usr/lib/dyld
Identifier=com.apple.darwin.ignition
Format=Mach-O universal (x86_64 arm64e)
TeamIdentifier=not set
[exit 0]
```

```
$ hdiutil detach /Volumes/xnuroot
"disk10" ejected.
[exit 0]
```

```
$ ls -la /Users/lucasgelfond/xnu-wasm-prep/xnuroot.sparseimage
-rw-r--r--@ 1 lucasgelfond  staff  5872050176 Nov 28 15:21 /Users/lucasgelfond/xnu-wasm-prep/xnuroot.sparseimage
[exit 0]
```

## Sources

```
$ git clone -q --depth 1 -b xnu-12377.1.9 https://github.com/apple-oss-distributions/xnu
warning: refs/tags/xnu-12377.1.9 922377cef03530cfab6543b4020679f5270a9d83 is not a commit!
Note: switching to 'f6217f891ac0bb64f3d375211650a4c1ff8ca1ea'.

You are in 'detached HEAD' state. You can look around, make experimental
changes and commit them, and you can discard any commits you make in this
state without impacting any branches by switching back to a branch.

If you want to create a new branch to retain commits you create, you may
do so (now or later) by using -c with the switch command. Example:

  git switch -c <new-branch-name>

Or undo this operation with:

  git switch -

Turn off this advice by setting config variable advice.detachedHead to false
[exit 0]
```

```
$ git clone -q --depth 1 -b hfs-715.120.4 https://github.com/apple-oss-distributions/hfs
warning: refs/tags/hfs-715.120.4 fa6f37df5ceb82c4149fa5caff89f75662457fc9 is not a commit!
Note: switching to '124b970fd5390f1c2cd6f985478616a04f6eeb1f'.

You are in 'detached HEAD' state. You can look around, make experimental
changes and commit them, and you can discard any commits you make in this
state without impacting any branches by switching back to a branch.

If you want to create a new branch to retain commits you create, you may
do so (now or later) by using -c with the switch command. Example:

  git switch -c <new-branch-name>

Or undo this operation with:

  git switch -

Turn off this advice by setting config variable advice.detachedHead to false
[exit 0]
```

```
$ git clone -q --depth 1 -b dyld-1378 https://github.com/apple-oss-distributions/dyld
warning: refs/tags/dyld-1378 79fdd08288695d6dbbdac41f022a2851d20fa647 is not a commit!
Note: switching to 'fd8d0c4d52320ebf64db34f3cb280310d905c5ae'.

You are in 'detached HEAD' state. You can look around, make experimental
changes and commit them, and you can discard any commits you make in this
state without impacting any branches by switching back to a branch.

If you want to create a new branch to retain commits you create, you may
do so (now or later) by using -c with the switch command. Example:

  git switch -c <new-branch-name>

Or undo this operation with:

  git switch -

Turn off this advice by setting config variable advice.detachedHead to false
[exit 0]
```

```
$ git clone -q --depth 1 -b Libsystem-1356 https://github.com/apple-oss-distributions/Libsystem
warning: refs/tags/Libsystem-1356 b52db840efad3a839de6599fbdb7a219e8dbf861 is not a commit!
Note: switching to 'c23b51183e46e613375dc7639fb4bf11fbf59ba8'.

You are in 'detached HEAD' state. You can look around, make experimental
changes and commit them, and you can discard any commits you make in this
state without impacting any branches by switching back to a branch.

If you want to create a new branch to retain commits you create, you may
do so (now or later) by using -c with the switch command. Example:

  git switch -c <new-branch-name>

Or undo this operation with:

  git switch -

Turn off this advice by setting config variable advice.detachedHead to false
[exit 0]
```

```
$ git -C xnu describe --tags --always; git -C xnu rev-parse HEAD
xnu-12377.1.9
f6217f891ac0bb64f3d375211650a4c1ff8ca1ea
[exit 0]
```

```
$ git -C hfs describe --tags --always; git -C hfs rev-parse HEAD
hfs-715.120.4
124b970fd5390f1c2cd6f985478616a04f6eeb1f
[exit 0]
```

```
$ git -C dyld describe --tags --always; git -C dyld rev-parse HEAD
dyld-1378
fd8d0c4d52320ebf64db34f3cb280310d905c5ae
[exit 0]
```

```
$ git -C Libsystem describe --tags --always; git -C Libsystem rev-parse HEAD
Libsystem-1356
c23b51183e46e613375dc7639fb4bf11fbf59ba8
[exit 0]
```

```
$ gh auth status
github.com
  ✓ Logged in to github.com account lucasgelfond (keyring)
  - Active account: true
  - Git operations protocol: https
  - Token: gho_************************************
  - Token scopes: 'gist', 'read:org', 'read:packages', 'repo', 'workflow'
[exit 0]
```

```
$ gh repo clone lucasgelfond/xnu-wasm -- -q

[exit 0]
```

```
$ du -sh ~/xnu-wasm-prep/src/*
 12M	/Users/lucasgelfond/xnu-wasm-prep/src/dyld
 10M	/Users/lucasgelfond/xnu-wasm-prep/src/hfs
292K	/Users/lucasgelfond/xnu-wasm-prep/src/Libsystem
109M	/Users/lucasgelfond/xnu-wasm-prep/src/xnu
956K	/Users/lucasgelfond/xnu-wasm-prep/src/xnu-wasm
[exit 0]
```

## Summary

| Item | Result | Detail |
|---|---|---|
| Host | ok | macOS 26.6.2 (25G83), Apple M5, 16 GB, 10 cores, SIP enabled; running kernel xnu-12377.161.14 |
| Apple toolchain | ok | Apple clang 17.0.0 (clang-1700.6.3.2), ld-1230.1, CLT at /Library/Developer/CommandLineTools |
| Homebrew | ok (adjusted) | llvm@18 18.1.8 (includes lld; `lld@18` doesn't exist), binaryen 133, python@3.12 3.12.16, git 2.56.1, gh 2.106.0, node@24 24.22.3 (keg-only: /opt/homebrew/opt/node@24/bin) |
| ziglang | ok | 0.16.0, pip --user under python3.12 |
| llvm@18 wasm targets | ok | wasm32, wasm64 |
| JSPI | ok | Node 24.22.3, `await run(3)` = 14 |
| hello_dyn (arm64e), hello_dyn_arm64 | ok | built, ad-hoc linker-signed, run on the host |
| hello_static (arm64e) | built, won't run on the host | needed `-e __start` (C `_start` is the Mach-O symbol `__start`) and an `L`-local asm label; host SIGKILLs it unsigned and ad-hoc signed alike, so it needs the emulator |
| Root image | ok (adjusted) | xnuroot.sparseimage, 5.9 GB on disk, 5.4 GB of contents, Case-sensitive HFS+. Arm64e shared cache only (full dyld folder ~18 GB, too big for the free space). Used cp, not ditto, because of SIP's `restricted` flag. No libSystem.B.dylib file (shared cache only). Host /usr/lib/dyld is `com.apple.darwin.ignition` |
| xnu | ok | xnu-12377.1.9 @ f6217f8 (109 MB). Older than the running 12377.161.14 |
| hfs | ok | hfs-715.120.4 @ 124b970 |
| dyld | ok | dyld-1378 @ fd8d0c4 |
| Libsystem | ok | Libsystem-1356 @ c23b511 |
| gh / xnu-wasm | ok | logged in; cloned to src/xnu-wasm (also at ~/Projects/xnu-wasm) |
| Disk | freed ~16 GB | murmur build outputs (build-mac.noindex blocked and kept), Xcode iOS DeviceSupport, Codex updater cache, npm cache |

## Notes

- Test sources are on disk: `bin/hello.c`, `bin/static.c`, `jspi/t.c`, `jspi/jspi.mjs` (and `jspi/t.wasm`). Copies of the `bin/` sources are also in `/test` on the image.
- static.c fix 1: `adr x1, msg` gave "unknown AArch64 fixup kind" because Mach-O treats a non-`L` label as a separate atom. Renamed it to `Lmsg` (assembler-local).
- static.c fix 2: `-e _start` gave "undefined symbol _start". The C function `_start` becomes the Mach-O symbol `__start`, so the entry flag is `-e __start`. `-static` worked, so `-Wl,-static` wasn't needed.
- ziglang was installed with python3.12 (`--break-system-packages`), because the default `python3` is 3.15.1.
- One cleanup deletion (`~/Projects/murmur/build-mac.noindex`, 5.4 GB) was blocked by the permission classifier and kept.

## Round 2 (2026-11-28)

| Item | Result | Detail |
|---|---|---|
| Real dyld in image | not needed | No standalone dyld in Cryptexes/OS. `find` only finds ExclaveOS/System/ExclaveKit/usr/lib/dyld. The cache's image 3 is /usr/lib/dyld (1387) with the same LC_UUID (74E52480-…) as on-disk /usr/lib/dyld, which the image already has. Its "ignition" path maps the cache and continues in the cached copy. Image left unchanged. See dyld-loadcmds.txt |
| Shared cache | ok | ipsw 3.1.752. 3649 images, 12 subcaches, slide info v5, max slide 0x10000000. Shared region 0x180000000–0x2E6464000 (5 GB). dyld is inside the cache at 0x180114000 (_dyld_start 0x1801189C0). See shared-cache.txt |
| Commpage | ok | 4 KB at 0x0000000FFFFFC000, begins "commpage 64-bit". See commpage.txt |
| sysctl | ok | 148 lines, hw.targettype J704, kern.osrelease 25.6.0. See sysctl.txt |
| trap/mem/file_static | ok | arm64e, -static -nostdlib -fno-builtin -fno-stack-protector -e __start, no undefined symbols. Shared helpers are in sys.h. The host SIGKILLs them (137), as with hello_static. Copied into /test on the image |
| Dynamic twins | ok | trap_dyn, mem_dyn, file_dyn are the same sources built without -DSTATIC, using the same raw svc calls. Outputs are in *_dyn.out. file_dyn takes a path argument (it ran on hello.c, which is byte-identical to /test/hello.c). Port names in trap_dyn.out come from a process where libSystem already ran, so compare the format, not the exact values |

## Kernel.framework (2026-11-28)

No macOS SDK on this Mac ships Kernel.framework/PrivateHeaders: not CLT MacOSX26.2 (the default), CLT MacOSX15.4, or Xcode MacOSX27.2. Each has only Versions/A/Headers (1153–1186 files, ~9 MB). hfs/ has only hfs_encodings.h, hfs_format.h, hfs_mount.h and hfs_unistr.h, and there are no pthread kext headers (only voucher/ipc_pthread_priority_types.h). Full listing is in kernel-framework.txt.
