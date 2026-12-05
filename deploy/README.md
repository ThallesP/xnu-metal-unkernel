# Public hosting for xnu-metal-unkernel

There are two pieces, both on Cloudflare:

- **The site** (Cloudflare Pages) serves the page, the host, the kernel, xterm.js, `make-disk.sh`, the
  license texts and the corresponding source. `build-site.sh` assembles it into `deploy/site/`.
  A Pages Function (`functions/build/[name].js`) serves the one file that is too large for Pages.
- **The Wisp proxy** (a Worker, `wisp-worker/`) carries the guest's TCP to the internet, the job
  `web/wisp-server.mjs` does for the dev server.

| File | What it is |
|---|---|
| `build-site.sh` | assembles `site/` (git-ignored) |
| `wrangler.jsonc`, `functions/build/[name].js` | the Pages project; the Function that serves split files |
| `preview.mjs` | a local server for `site/` with Pages' `_headers`/`_routes.json` rules |
| `wisp-worker/` | `src/index.js` (the proxy), `wrangler.jsonc`, `smoke.mjs` (a protocol test) |

## Decide first

- **Account and plan.** Use Workers Paid for the proxy. A proxy session is, as far as Cloudflare
  documents, one invocation, so its CPU time accumulates; the Free plan's 10 ms per invocation is
  far too little (see below). Pages itself works on Free.
- **Domain.** The default names are the Pages project `xnu-wasm` (`https://xnu-wasm.pages.dev` if
  that name is free) and the Worker `xnu-wasm-wisp`
  (`wss://xnu-wasm-wisp.<account subdomain>.workers.dev/wisp/`). If you use a custom domain, change
  `ALLOWED_ORIGINS` in `wisp-worker/wrangler.jsonc` and pass `XNU_SITE_URL` to `build-site.sh`.
- **Licensing.** The project needs a license, and you must choose how its source is published.
  See the checklist at the end.

## 1. Build the site

Inputs: the one-CPU kernel build (`work/site-bi`, or the CI `kernel` artifact; `XNU_BUILD=DIR`), the several-CPU build (`work/site-smp`,
`shared/{xnu,xnu-cpu,kwemu,kwemu-cpu}.wasm`; `XNU_SMP_BUILD=DIR`), `work/vendor`
(`node tools/xnu-node/vendor-net.mjs`), `web/node_modules` (`cd web && npm ci --ignore-scripts`)
and the upstream checkouts in `work/` (`scripts/setup.sh`, `scripts/xnu-prepare.sh`), which supply
the license texts and unkernel's source.

```sh
XNU_SITE_URL=https://xnu-wasm.pages.dev deploy/build-site.sh   # -> deploy/site
node deploy/preview.mjs --wisp     # http://localhost:8788/?net=1, served the way Pages serves it
```

`build-site.sh` refuses to build from a tree with uncommitted changes, because the notices link the
source at the commit. `XNU_SITE_ALLOW_DIRTY=1` overrides this and bundles the diff. Build the
kernel from the commit you deploy. For example, take the `kernel` artifact of that commit's
`browser` workflow run:

```sh
gh run download <run-id> -n kernel -D /tmp/kernel && XNU_BUILD=/tmp/kernel deploy/build-site.sh
```

The script cannot tell which commit the kernel builds came from. The 2026-12-02 pair was built from a `git archive` of the commit
recorded in `work/site-build/HEAD` (one-CPU: tools/xnu-node/boot-iter.sh as for bi-d19, kwemu patches 0001-0024, `-Dkwemu-mib=32`; several CPUs:
`XNU_SMP=1 XNU_SHARED_MIB=8192`, kwemu `-Dkwemu-atomics -Dkwemu-mib=16`, XNU 6023558 + `patches/xnu-smp/`).

What lands where (these are the URLs `main.mjs` and `worker.mjs` already use):

| URL | From |
|---|---|
| `/`, `/main.mjs`, `/worker.mjs`, `/multiuser-prep.sh` | `web/` |
| `/host/*.mjs` | `host/` (`worker.mjs` imports `../host/kernel.mjs`) |
| `/build/xnu.wasm`, `/build/kwemu.wasm` | the kernel build, each with a `license` custom section appended |
| `/build/shared/{xnu,xnu-cpu,kwemu,kwemu-cpu}.wasm`, `/host/smp/` | the several-CPU kernel (`?cpus=N`; the default of a desktop boot, `web/compat.mjs` `defaultCpus`), same notices |
| `/vendor/*.mjs` | `work/vendor`, unkernel's MIT network stack (`/vendor/net.mjs`, `/vendor/net-wisp.mjs`) |
| `/assets/…` | the Svelte build (`web/ui`, `npm run build` in `web/`), xterm.js and Svelte bundled in |
| `/make-disk.sh` | `scripts/make-disk.sh`; with `XNU_SITE_URL`, its default site name becomes the site's host (`Upload me to <host>.dmg`) |
| `/THIRD_PARTY_NOTICES.md` | the repo's file, plus a generated "Sources for this deployment" section |
| `/licenses/`, `/source/` | license texts; `unkernel-<rev>.tar.gz`, `xnu-metal-unkernel-<commit>.tar.gz` |

Cloudflare Pages rejects files over 25 MiB, and `xnu.wasm` is about 28 MiB (`build/shared/xnu-cpu.wasm` 26 MB too). `build-site.sh` splits each
into `build/xnu.wasm.part000…` plus `build/xnu.wasm.parts.json` (in `build/shared/` for the several-CPU ones). `_routes.json` routes only
`/build/xnu.wasm` and its like to the Functions (`functions/build/[name].js`, `functions/build/shared/[name].js`), which streams the parts back as one response (Content-Length,
an ETag from the SHA-256, 304 on revalidation). If a future kernel fits under 25 MiB, it is copied
whole and the Function passes through. `_headers` sets COOP `same-origin` and COEP `require-corp`
(plus CORP and nosniff) on every path, `application/wasm` on the modules, and `text/plain` on the
scripts and notices. Pages does not apply `_headers` to Function responses, so the Function sets
the same headers itself.

## 2. Deploy the site (Pages)

```sh
cd deploy
npx wrangler login                                   # or CLOUDFLARE_API_TOKEN (Pages: Edit)
npx wrangler pages project create xnu-wasm --production-branch main
npx wrangler pages deploy                            # wrangler.jsonc: ./site, and ./functions
```

Run `pages deploy` from `deploy/` (or pass `--cwd deploy`). Wrangler looks for `functions/` in the
working directory. Then check:

```sh
curl -sI https://xnu-wasm.pages.dev/build/xnu.wasm | grep -i -E 'content-(type|length)|cross-origin'
curl -fsSL https://xnu-wasm.pages.dev/make-disk.sh | head -5
```

To add a custom domain, open the Pages project in the dashboard and use Custom domains. Each Pages
deployment also stays reachable at its own `<hash>.xnu-wasm.pages.dev` URL.

## 3. Deploy the Wisp proxy (Worker)

```sh
cd deploy/wisp-worker
npm install                       # wrangler 4.73.0, pinned; a global wrangler works too
npx wrangler deploy --dry-run     # packaging check
npx wrangler deploy
node smoke.mjs wss://xnu-wasm-wisp.<subdomain>.workers.dev/wisp/ --origin https://xnu-wasm.pages.dev
```

For local development, run `npx wrangler dev --var ALLOWED_ORIGINS:*`. The proxy is then at
`ws://localhost:8787/wisp/`. WebSockets are not subject to COEP, so a page on another origin can
use it.

The proxy speaks the protocol of `web/wisp-server.mjs`: Wisp v1, an opening CONTINUE on stream 0,
and DATA/CONTINUE/CLOSE per stream. It opens TCP with `connect()` from `cloudflare:sockets`. It
differs from the Node server in these ways:

- **No UDP.** Workers cannot open UDP sockets, so a UDP CONNECT gets CLOSE 0x48 ("blocked by the
  proxy"). The Wisp spec defines no reason code for "no UDP", and the page's client handles 0x41 and
  0x48 the same way here. DNS keeps working because the page's network stack never sends DNS
  through Wisp. NetStack answers the guest's A queries to 10.0.2.3 itself, with placeholder
  addresses in 198.18.0.0/15 (`net-wisp.mjs` `lookup`). It then puts the hostname into the CONNECT,
  and `connect()` resolves it on Cloudflare's side.

  The consequences:
  - Names resolve, and curl, git and HTTPS work.
  - Only IPv4 is answered: AAAA queries get an empty answer, as with the Node server.
  - All UDP fails: NTP (macOS's `timed`), QUIC/HTTP/3, and `dig @8.8.8.8`. The guest console shows
    `[net] the wisp server refused a UDP stream; it may not carry UDP` once.
  - DNS over TCP (`dig +tcp @8.8.8.8`) and DoH work. 1.1.1.1 does not, because it is a Cloudflare
    address (see the next point).
- **Cloudflare's own address ranges are unreachable.** `connect()` refuses Cloudflare IPs, so sites
  proxied by Cloudflare cannot be reached through this Worker. Two of them, checked 2026-11-29:
  example.com (104.20.x, 172.66.x) and registry.npmjs.org (104.16.x), so `npm install` in the guest
  fails. The guest sees those connections reset. GitHub is not on Cloudflare: github.com,
  codeload.github.com and `*.githubusercontent.com` are on 140.82.x and 185.199.x, so the README's
  demo (curl downloading jq, ripgrep and fzf from GitHub release assets) is unaffected. PyPI is on
  Fastly. For full reach, run `web/wisp-server.mjs` (or any Wisp server) on a VM and point the page
  at it with `?wisp=`.
- **Abuse limits.** The limits below are set in `wrangler.jsonc` `vars`, and the smoke test checks
  the refusals:

  | Limit | Default |
  |---|---|
  | Refused destinations (CLOSE 0x48) | private, loopback, link-local (cloud metadata), CGNAT, multicast, benchmarking (198.18/15) and documentation ranges; non-global IPv6; single-label and numeric-form hostnames (`2130706433`); `localhost`, `.local`, `.internal`, `.lan`, `home.arpa`, … |
  | `BLOCKED_PORTS` | 25, 465, 587, 2525 (SMTP). `ALLOWED_PORTS`, if set, allows only the listed ports. |
  | `MAX_STREAMS` | 32 open streams per connection; more get CLOSE 0x49 |
  | `NEW_STREAMS_PER_MINUTE` | 240 per connection |
  | `SESSION_LIMITER`, `STREAM_LIMITER` | 30 connections and 600 streams per minute per client IP (Workers Rate Limiting; pick your own `namespace_id`s) |
  | `ALLOWED_ORIGINS` | the page origins allowed to connect, including `*.xnu-wasm.pages.dev` for preview deployments; other origins and requests without an Origin header get 403 |
  | `DOWNLOAD_MBIT_PER_SECOND` | 32 per connection |

- **Flow control.** The proxy sends CONTINUE as upstream writes drain, so a slow destination slows
  the client down. A client that ignores its credit is cut off (CLOSE 0x49).

  The download direction has no such signal. Workers' server-side WebSocket has no
  `bufferedAmount`; local workerd 1.20260312 does not expose it, and Wisp v1 has no
  server-to-client credit. Whatever the Worker sends faster than a slow client can receive
  therefore queues in the Worker's memory (128 MB per isolate). The download cap bounds that
  growth: past the cap, the Worker stops reading the socket, and TCP slows the origin.

  Raise the cap if your users have fast links. Lowering it helps if sessions are dropped for memory.
- **CPU.** `limits.cpu_ms` is 300000 (5 minutes, the Paid maximum). Cloudflare documents
  per-message CPU resets only for Durable Objects, so treat a WebSocket on a plain Worker as one
  invocation whose CPU time accumulates. Waiting on I/O does not count; only parsing and copying
  do. If a session runs out, the page's client reconnects for new streams, and open streams reset.
  Watch CPU time in the Worker's metrics after launch. On the Free plan, delete the line; the proxy
  will then barely work. If CPU turns out to be the limit, the next step is a Durable Object per
  session, since a Durable Object's CPU limit resets with each message.
- **Keepalive.** Every 30 s, the proxy sends a CONTINUE on stream 0. The page's client ignores packets
  for unknown streams, and the traffic keeps an idle WebSocket from being closed in between.
- **Privacy.** The proxy logs one line per session with counts only, and no destinations or
  addresses. Workers observability is on. The guest's HTTPS is end-to-end TLS, so the proxy sees
  hostnames and ports, not contents.

## 4. Point the page at the proxy

The page needs no change. Either URL turns on the network through the Worker:

    https://xnu-wasm.pages.dev/?net=1&wisp=wss://xnu-wasm-wisp.<subdomain>.workers.dev/wisp/
    https://xnu-wasm.pages.dev/?wisp=wss://xnu-wasm-wisp.<subdomain>.workers.dev/wisp/

(`main.mjs`: with `?net=1`, the URL is `?wisp=` or `/wisp/`; a bare `?wisp=` also enables the
network.)

To make the Worker the deployed default, make one edit in `web/main.mjs` (proposed here, not
applied). In the `worker.postMessage({ … wisp: … })` line, replace the default `'/wisp/'` in
`q.get('wisp') || '/wisp/'` with:

```js
(location.hostname === 'localhost' ? '/wisp/' : 'wss://xnu-wasm-wisp.<subdomain>.workers.dev/wisp/')
```

`?net=1` stays opt-in. On localhost, `web/serve.mjs` keeps using its own `/wisp/`. To turn the
network on by default as well, also change `q.get('net') === '1'` to `q.get('net') !== '0'` on the
same line. This is cheap: the client opens the WebSocket only when the guest opens its first
stream.

There is also a same-origin option, but verify it before relying on it. With the site on a custom
domain in a Cloudflare zone, a Worker route `<domain>/wisp/*` (commented out in
`wisp-worker/wrangler.jsonc`) would make the existing `/wisp/` default work with no page change.
Cloudflare documents that Worker routes take precedence over Custom Domains. I found nothing that
states this for Pages custom domains.

## 5. Licensing checklist

The obligations come from `THIRD_PARTY_NOTICES.md` and the license texts. "Met" means the site from
`build-site.sh` meets the obligation as built. Open items are for the owner.

| Obligation | How the site meets it |
|---|---|
| Pinned revisions linked | Met. The served notices end with "Sources for this deployment". It links every upstream at its full pinned commit, read from `scripts/setup.sh` and `scripts/xnu-prepare.sh` (XNU, HFS+, libpthread, libdispatch, PureDarwin headers, Droid-VM iig, unkernel, xterm.js 5.5.0), and this repository at the deployed commit. |
| APSL-2.0 §2.1(b), a copy of the license | Met: `/licenses/APSL-2.0.txt` (XNU's `APPLE_LICENSE`), linked from the notices. |
| APSL-2.0 §2.2(c), publish the source of the modifications (`patches/xnu`, `patches/libpthread`, `port/`) for as long as deployed or 12 months, whichever is longer | Met for the current deployment: `/source/xnu-metal-unkernel-<commit>.tar.gz` holds the repository minus `docs/`, `experiments/` and `agent-log.md`. **Open:** keep each deployed commit's source available for 12 months, for example by making the repository public or keeping old deployments' tarballs. |
| APSL-2.0 §2.3, a notice "in the code itself as well as in related documentation" that the source is available, and where | Met: `build-site.sh` appends a `license` custom section to the served `xnu.wasm` (and `kwemu.wasm`) naming the license and the source locations. The notices are the documentation. The built modules had no such notice. The proper long-term place for it is the link step. |
| APSL-2.0 §2.2(b), modified files keep Exhibit A and carry dated change notices | **Open, source-side:** the patches are `git format-patch` files (author, date, description). Check that files in `port/` derived from APSL files carry the notice. |
| Apache-2.0 §4 (libdispatch's firehose buffer): license copy, change notices, NOTICE | Met: `/licenses/Apache-2.0.txt`. The change is `patches/libdispatch/0001-…` in the source tarball. libdispatch has no NOTICE file at the pinned revision. |
| GPL-2.0-or-later (`kwemu.wasm`) §3, complete corresponding source | Met: offered from the same place as the binary, for as long as it is served. This is `/source/unkernel-<rev>.tar.gz` (unkernel at the pin) with `patches/kwemu/`, `scripts/setup.sh` (builds it) and `tools/xnu-node/boot-iter.sh` (links it) from the project tarball. `/licenses/GPL-2.0.txt` is the license. `XNU_SITE_CONTACT=` adds a written offer, which is optional when the source is alongside. Do not use `XNU_SITE_SOURCE=link` while the repository is private: `patches/kwemu/` would then be unavailable. |
| MIT (unkernel's network stack, xterm.js), keep the copyright and permission notice with copies | Met: `/licenses/MIT-unkernel.txt`, `/licenses/MIT-xterm.txt` and `/xterm/LICENSE`. The served `vendor/*.mjs` and `xterm.js` carry no notice of their own. |
| zlib (in XNU) | Met: no notice is required for binary distribution. |
| No Apple closed-source software served | Met: the site serves only the files above. `make-disk.sh` runs on the visitor's Mac, and the image stays in their browser's storage. |

Owner decisions:

- **The project license.** The repository has no LICENSE file, yet `THIRD_PARTY_NOTICES.md` says
  "see the project license" for `port/`, `host/`, `web/` and `tools/`. Choose one before publishing.
  Changes to APSL files must remain APSL-2.0.
- **Repository visibility.** The repository is private (checked with `gh repo view`), so the
  notices' GitHub links return 404 for visitors. The bundled tarball is then the published source.
  Make the repository public, or keep the default bundle.
- **Whether to bundle at all.** The default bundle publishes the repository's tracked files at the
  deployed commit, except `docs/`, `experiments/` and `agent-log.md`, in
  `/source/xnu-metal-unkernel-<commit>.tar.gz`. Check that you are content to publish them.
