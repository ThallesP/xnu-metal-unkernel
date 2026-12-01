/* SPDX-License-Identifier: MIT
 * libxnu_m2v.dylib, host backend: the C ABI xnulinux's XnuCpuMetal plugin
 * calls (its xnu-m2v-bridge, "xm2v_*"), implemented by encoding the calls
 * into the metal2webgpu protocol (m2w_proto.h) for the host's WebGPU
 * (host/gpu.mjs) instead of running metal2vulkan + lavapipe in the guest.
 * Drop-in: the plugin loads @rpath/libxnu_m2v.dylib from its Frameworks/.
 * Our code; the ABI is declared here, not included.
 *
 * Build (on the Mac, then relabeled arm64e like the rest of the bundle):
 *   clang -arch arm64 -dynamiclib -O2 -install_name @rpath/libxnu_m2v.dylib \
 *     -Wl,-fixup_chains -framework IOKit -o libxnu_m2v.dylib m2w_guest.c
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <pthread.h>
#include <unistd.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <dispatch/dispatch.h>
#include <objc/runtime.h>
#include <objc/message.h>
#include "m2w_proto.h"
#include "m2w_args.h"

#define EXPORT __attribute__((visibility("default")))

/* ---- the ABI's descriptor structs (xnu_m2v.h layout) ---- */
typedef struct { uint64_t texture_type, pixel_format, width, height, depth, mipmap_level_count, sample_count,
	array_length, resource_options, usage; } TexDesc;
typedef struct { uint64_t pixel_format; bool blending_enabled; uint64_t rgb_blend_op, alpha_blend_op, src_rgb_blend,
	dst_rgb_blend, src_alpha_blend, dst_alpha_blend, write_mask; } ColorDesc;
typedef struct { uint32_t index; uint64_t format; uint32_t offset; uint32_t buffer_index; } VAttr;
typedef struct { uint32_t index; uint64_t stride; uint64_t step_function; uint32_t step_rate; bool dynamic_stride; } VLayout;
struct Fn;
typedef struct {
	struct Fn *vertex_function, *fragment_function;
	uint32_t color_attachment_count;
	ColorDesc color_attachments[8];
	uint64_t depth_attachment_pixel_format, stencil_attachment_pixel_format, sample_count;
	struct Fn *const *vertex_linked_functions; uint32_t vertex_linked_function_count;
	struct Fn *const *vertex_private_linked_functions; uint32_t vertex_private_linked_function_count;
	struct Fn *const *fragment_linked_functions; uint32_t fragment_linked_function_count;
	struct Fn *const *fragment_private_linked_functions; uint32_t fragment_private_linked_function_count;
	const VAttr *vertex_attributes; uint32_t vertex_attribute_count;
	const VLayout *vertex_layouts; uint32_t vertex_layout_count;
} RPDesc;
struct Tex;
typedef struct { struct Tex *texture; uint64_t level, slice, load_action, store_action; double r, g, b, a; } PassColor;
typedef struct {
	uint32_t color_attachment_count; PassColor color_attachments[8];
	struct Tex *depth_texture; uint64_t depth_load_action, depth_store_action; double clear_depth;
	struct Tex *stencil_texture; uint64_t stencil_load_action, stencil_store_action; uint32_t clear_stencil;
} PassDesc;
typedef struct { uint64_t min_filter, mag_filter, mip_filter, s, t, r, max_anisotropy, compare;
	float lod_min, lod_max; bool normalized; } SampDesc;
typedef struct { bool enabled; uint64_t cmp, fail, dfail, pass; uint32_t rmask, wmask; } StencilDesc;
typedef struct { uint64_t depth_compare_function; bool depth_write_enabled; StencilDesc front, back; } DSDesc;
typedef struct { uint64_t data_type; uint32_t index; const char *name; const void *bytes; size_t length; } Constant;
typedef void (*DeallocFn)(void *ptr, uint64_t length, void *ctx);
typedef void (*NotifyFn)(void *ctx, uint64_t value);

/* ---- errors, logging ---- */
static __thread char g_err[256];
static void note(uint64_t kind, const char *text);   /* to the host's log (a launchd job's stderr goes nowhere) */
static void err(const char *fmt, ...) {
	va_list ap; va_start(ap, fmt); vsnprintf(g_err, sizeof(g_err), fmt, ap); va_end(ap);
	static int reported;
	if (getenv("XNU_M2W_TRACE") || reported++ < 100) { fprintf(stderr, "m2w: %s\n", g_err); note(1, g_err); }
}
static int tracing(void) { static int t = -1; if (t < 0) t = getenv("XNU_M2W_TRACE") != NULL; return t; }
EXPORT const char *xm2v_last_error(void) { return g_err[0] ? g_err : NULL; }

/* ---- the arena ---- */
static io_connect_t g_conn;
static uint8_t *g_arena;           /* user address */
static uint64_t g_arena_size, g_info_version;
static struct m2w_header *g_hdr;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

typedef struct Blk { uint64_t off, len; struct Blk *next; } Blk;   /* free list, sorted by offset */
/* the arena (type 0), and memory asked for when it was full (info version 3): each contiguous for the host */
typedef struct Seg { uint8_t *base; uint64_t size, h; uint32_t type; Blk *free; } Seg;
#define SEGS 17
static Seg g_seg[SEGS];
#define SPARE (16ull << 20)   /* what is asked for at least; one empty segment no larger is kept */

static Seg *seg_of(const void *p) {
	for (int i = 0; i < SEGS; i++) { uint8_t *b = __atomic_load_n(&g_seg[i].base, __ATOMIC_ACQUIRE); if (b && (const uint8_t *)p >= b && (const uint8_t *)p < b + g_seg[i].size) return &g_seg[i]; }
	return NULL;
}
static uint64_t h_of(const void *p) { Seg *s = seg_of(p); return s ? s->h + (uint64_t)((const uint8_t *)p - s->base) : 0; }

static void *seg_alloc(Seg *s, uint64_t len, uint64_t align) {
	for (Blk **pp = &s->free; *pp; pp = &(*pp)->next) {
		Blk *b = *pp;
		uint64_t start = (b->off + align - 1) & ~(align - 1);
		if (start + len > b->off + b->len) continue;
		uint64_t head = start - b->off, tail = b->off + b->len - (start + len);
		if (head) {   /* keep the head free, split the rest */
			Blk *t = malloc(sizeof *t); t->off = start + len; t->len = tail; t->next = b->next;
			b->len = head; if (tail) b->next = t; else free(t);
		} else if (tail) { b->off += len; b->len = tail; }
		else { *pp = b->next; free(b); }
		return s->base + start;
	}
	return NULL;
}
/* under g_lock */
static Seg *seg_grow(uint64_t len) {
	if (g_info_version < 3) return NULL;
	Seg *s = NULL;
	for (int i = 1; i < SEGS && !s; i++) if (!g_seg[i].base) s = &g_seg[i];
	if (!s) return NULL;
	uint64_t in[1] = { len > SPARE ? len : SPARE }, out[3] = {0}; uint32_t outn = 3;
	if (IOConnectCallScalarMethod(g_conn, kM2WGrow, in, 1, out, &outn) != KERN_SUCCESS) {
		if (in[0] == len) return NULL;
		in[0] = len; outn = 3;   /* (no room for more than is asked) */
		if (IOConnectCallScalarMethod(g_conn, kM2WGrow, in, 1, out, &outn) != KERN_SUCCESS) return NULL;
	}
	mach_vm_address_t addr = 0; mach_vm_size_t size = 0;
	if (IOConnectMapMemory64(g_conn, (uint32_t)out[0], mach_task_self(), &addr, &size, kIOMapAnywhere) != KERN_SUCCESS || size < len) {
		if (addr) IOConnectUnmapMemory64(g_conn, (uint32_t)out[0], mach_task_self(), addr);   /* (mapped, it stays wired) */
		IOConnectCallScalarMethod(g_conn, kM2WRelease, out, 1, NULL, NULL); return NULL;
	}
	s->type = (uint32_t)out[0]; s->h = out[1]; s->size = size; s->free = malloc(sizeof *s->free); s->free->off = 0; s->free->len = size; s->free->next = NULL;
	__atomic_store_n(&s->base, (uint8_t *)addr, __ATOMIC_RELEASE);
	return s;
}
/* a segment nothing is allocated in (so no batch uses it: theirs is freed when they are done) goes back, but for one spare */
static void seg_trim(Seg *s) {
	if (s == &g_seg[0] || !s->free || s->free->len != s->size) return;
	bool spare = s->size > SPARE;
	for (int i = 1; i < SEGS && !spare; i++) spare = &g_seg[i] != s && g_seg[i].base && g_seg[i].free && g_seg[i].free->len == g_seg[i].size;
	if (!spare) return;
	uint8_t *base = s->base; uint64_t in[1] = { s->type };
	__atomic_store_n(&s->base, NULL, __ATOMIC_RELEASE); free(s->free); s->free = NULL;
	IOConnectUnmapMemory64(g_conn, s->type, mach_task_self(), (mach_vm_address_t)(uintptr_t)base);
	IOConnectCallScalarMethod(g_conn, kM2WRelease, in, 1, NULL, NULL);
}
static void *arena_alloc(uint64_t len, uint64_t align) {
	if (align < 256) align = 256;
	len = (len + 255) & ~255ull;
	void *p = NULL;
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < SEGS && !p; i++) if (g_seg[i].base) p = seg_alloc(&g_seg[i], len, align);
	if (!p) { Seg *s = seg_grow(len); if (s) p = seg_alloc(s, len, align); }
	pthread_mutex_unlock(&g_lock);
	if (!p) err("GPU arena full (%llu bytes asked)", (unsigned long long)len);
	return p;
}
static void arena_free(void *p, uint64_t len) {
	Seg *s = p ? seg_of(p) : NULL;
	if (!s) return;
	uint64_t off = (uint64_t)((uint8_t *)p - s->base);
	len = (len + 255) & ~255ull;
	pthread_mutex_lock(&g_lock);
	Blk **pp = &s->free;
	while (*pp && (*pp)->off < off) pp = &(*pp)->next;
	Blk *b = malloc(sizeof *b); b->off = off; b->len = len; b->next = *pp; *pp = b;
	if (b->next && b->off + b->len == b->next->off) { Blk *n = b->next; b->len += n->len; b->next = n->next; free(n); }
	for (Blk *q = s->free; q && q->next; q = q->next)
		if (q->off + q->len == q->next->off) { Blk *n = q->next; q->len += n->len; q->next = n->next; free(n); }
	seg_trim(s);
	pthread_mutex_unlock(&g_lock);
}

/* ---- command encoding ---- */
typedef struct { uint8_t *p; size_t n, cap; } Vec;
static void vgrow(Vec *v, size_t more) {
	if (v->n + more <= v->cap) return;
	size_t c = v->cap ? v->cap * 2 : 4096; while (c < v->n + more) c *= 2;
	v->p = realloc(v->p, c); v->cap = c;
}
static size_t cmd_begin(Vec *v, uint32_t op) { vgrow(v, 8); size_t at = v->n; memcpy(v->p + at, &op, 4); v->n += 8; return at; }
static void put(Vec *v, uint64_t x) { vgrow(v, 8); memcpy(v->p + v->n, &x, 8); v->n += 8; }
static void putd(Vec *v, double d) { uint64_t x; memcpy(&x, &d, 8); put(v, x); }
static void putf(Vec *v, float f) { uint32_t x; memcpy(&x, &f, 4); put(v, x); }
static void putbytes(Vec *v, const void *b, size_t n) {
	put(v, n); vgrow(v, (n + 7) & ~7ull); memcpy(v->p + v->n, b, n); memset(v->p + v->n + n, 0, ((n + 7) & ~7ull) - n);
	v->n += (n + 7) & ~7ull;
}
static void cmd_end(Vec *v, size_t at) { uint32_t len = (uint32_t)(v->n - at); memcpy(v->p + at + 4, &len, 4); }
#define CMD(v, op, ...) do { size_t _at = cmd_begin(v, op); uint64_t _a[] = { __VA_ARGS__ }; \
	for (size_t _i = 0; _i < sizeof _a / sizeof _a[0]; _i++) put(v, _a[_i]); cmd_end(v, _at); } while (0)

/* resource commands not yet sent: they go out ahead of the next batch */
static Vec g_pre;
static pthread_mutex_t g_pre_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_open;
static uint32_t g_next_id = 1;
static uint32_t new_id(void) { return __atomic_fetch_add(&g_next_id, 1, __ATOMIC_RELAXED); }
#define PRE(op, ...) do { pthread_mutex_lock(&g_pre_lock); CMD(&g_pre, op, __VA_ARGS__); pthread_mutex_unlock(&g_pre_lock); } while (0)

/* ---- batches in flight ---- */
typedef struct Sig { uint64_t *value_slot; uint64_t value; struct SharedEv *ev; struct Sig *next; } Sig;
typedef struct Shadows { struct Buf *b; uint8_t *was; struct Shadows *next; } Shadows;   /* a batch's no-copy buffers over ordinary memory */
typedef struct Pending { uint64_t seq; void *mem; uint64_t len; Sig *sigs; Shadows *shadows; struct Pending *next; } Pending;
static Pending *g_pending;
static pthread_mutex_t g_pend_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_pend_cv = PTHREAD_COND_INITIALIZER;
static uint64_t g_seq;
static void reap(void);
static void shadows_out(Shadows *s);
static void shadows_done(Shadows *s);
static void shadows_at(Shadows *s, uint64_t seq);

/* send `cmds` (after the queued resource commands) as one batch; returns its seq, 0 on failure */
static void note(uint64_t kind, const char *text) {
	if (!g_open || pthread_mutex_trylock(&g_pre_lock)) return;   /* it goes with the next batch; a busy lock drops it */
	size_t at = cmd_begin(&g_pre, M2W_NOTE); put(&g_pre, kind); putbytes(&g_pre, text, strlen(text)); cmd_end(&g_pre, at);
	pthread_mutex_unlock(&g_pre_lock);
}
static uint64_t submit_with(Vec *cmds, Sig *sigs, Shadows *shadows) {
	pthread_mutex_lock(&g_pre_lock);
	size_t n = g_pre.n + (cmds ? cmds->n : 0);
	uint8_t *mem = n ? arena_alloc(n, 256) : NULL;
	if (n && !mem) { reap(); mem = arena_alloc(n, 256); }
	if (n && !mem) { pthread_mutex_unlock(&g_pre_lock); shadows_done(shadows); return 0; }
	if (g_pre.n) memcpy(mem, g_pre.p, g_pre.n);
	if (cmds && cmds->n) memcpy(mem + g_pre.n, cmds->p, cmds->n);
	g_pre.n = 0;
	pthread_mutex_lock(&g_pend_lock);
	uint64_t seq = ++g_seq;
	Pending *p = calloc(1, sizeof *p); p->seq = seq; p->mem = mem; p->len = n; p->sigs = sigs; p->shadows = shadows;
	shadows_at(shadows, seq);
	Pending **pp = &g_pending; while (*pp) pp = &(*pp)->next; *pp = p;
	g_hdr->submit_seq = seq;
	uint64_t in[3] = { mem ? h_of(mem) : 0, n, seq };
	kern_return_t kr = IOConnectCallScalarMethod(g_conn, kM2WSubmit, in, 3, NULL, NULL);
	pthread_cond_broadcast(&g_pend_cv);
	pthread_mutex_unlock(&g_pend_lock);
	pthread_mutex_unlock(&g_pre_lock);
	if (kr != KERN_SUCCESS) { err("GPU submit failed: 0x%x", kr); return 0; }
	if (tracing()) fprintf(stderr, "m2w: batch %llu: %zu bytes\n", (unsigned long long)seq, n);
	if (sigs && g_hdr->done_seq >= seq) reap();   /* done in the doorbell (no read-back): its events signal now */
	return seq;
}
static uint64_t submit(Vec *cmds, Sig *sigs) { return submit_with(cmds, sigs, NULL); }

/* kev: an IOSurfaceSharedEvent (a kernel event other processes and the display see, newSharedEventWithMachPort:);
 * its value follows this one's */
struct SharedEv { uint64_t value; pthread_mutex_t m; pthread_cond_t cv; NotifyFn fn; void *ctx; uint64_t notify_at; id kev; };
static void kev_set(struct SharedEv *e, uint64_t v) {
	if (e->kev) ((void (*)(id, SEL, uint64_t))objc_msgSend)(e->kev, sel_registerName("setSignaledValue:"), v);
}
static void sig_apply(Sig *s) {
	while (s) {
		Sig *n = s->next;
		if (s->ev) {
			pthread_mutex_lock(&s->ev->m);
			if (s->value > s->ev->value) s->ev->value = s->value;
			NotifyFn fn = NULL; void *ctx = NULL;
			if (s->ev->fn && s->ev->value >= s->ev->notify_at) { fn = s->ev->fn; ctx = s->ev->ctx; s->ev->fn = NULL; }
			pthread_cond_broadcast(&s->ev->cv);
			uint64_t kv = s->ev->value;
			pthread_mutex_unlock(&s->ev->m);
			kev_set(s->ev, kv);
			if (fn) fn(ctx, s->value);
		}
		free(s); s = n;
	}
}
/* free completed batches, apply their event signals */
static void bury(uint64_t done);
static void reap(void) {
	uint64_t done = g_hdr->done_seq;
	pthread_mutex_lock(&g_pend_lock);
	while (g_pending && g_pending->seq <= done) {
		Pending *p = g_pending;
		shadows_out(p->shadows);   /* before anyone can see the batch as done: whoever waits takes this lock in reap() */
		g_pending = p->next;
		pthread_mutex_unlock(&g_pend_lock);
		shadows_done(p->shadows); arena_free(p->mem, p->len); sig_apply(p->sigs); free(p);
		pthread_mutex_lock(&g_pend_lock);
	}
	pthread_mutex_unlock(&g_pend_lock);
	bury(done);   /* after the copies out: a buffer's memory is its owner's again */
}
static void *reaper(void *arg) {
	(void)arg;
	for (;;) {
		pthread_mutex_lock(&g_pend_lock);
		while (!g_pending) pthread_cond_wait(&g_pend_cv, &g_pend_lock);
		pthread_mutex_unlock(&g_pend_lock);
		reap();
		usleep(500);
	}
	return NULL;
}
static bool wait_seq(uint64_t seq, uint64_t timeout_ms) {
	uint64_t spins = 0, us = 20;
	while (g_hdr->done_seq < seq) {
		usleep((useconds_t)us);
		if (us < 1000) us += us / 2 + 1;
		spins += us;
		if (timeout_ms && spins / 1000 > timeout_ms) { err("GPU batch %llu timed out", (unsigned long long)seq); return false; }
	}
	reap();
	return true;
}
/* send what is queued plus `cmds` and wait for it */
static bool roundtrip(Vec *cmds) { uint64_t s = submit(cmds, NULL); return s && wait_seq(s, 60000); }

/* ---- device ---- */
typedef struct Dev { int dummy; } Dev;
static Dev g_dev;
static Dev *open_device(void) {
	if (g_conn) return &g_dev;
	io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("XNUWasmGPU"));
	if (!s) { err("no XNUWasmGPU service (host GPU)"); return NULL; }
	kern_return_t kr = IOServiceOpen(s, mach_task_self(), 0, &g_conn);
	IOObjectRelease(s);
	if (kr != KERN_SUCCESS) { err("IOServiceOpen(XNUWasmGPU): 0x%x", kr); g_conn = 0; return NULL; }
	mach_vm_address_t addr = 0; mach_vm_size_t size = 0;
	kr = IOConnectMapMemory64(g_conn, 0, mach_task_self(), &addr, &size, kIOMapAnywhere);
	if (kr != KERN_SUCCESS) { err("arena map: 0x%x", kr); return NULL; }
	uint64_t out[3] = {0}; uint32_t outn = 3;
	kr = IOConnectCallScalarMethod(g_conn, kM2WInfo, NULL, 0, out, &outn);
	if (kr != KERN_SUCCESS) { err("arena info: 0x%x", kr); return NULL; }
	g_arena = (uint8_t *)addr; g_arena_size = size; g_info_version = out[2];
	g_hdr = (struct m2w_header *)g_arena;
	Blk *all = malloc(sizeof *all); all->off = M2W_HEADER_SIZE; all->len = size - M2W_HEADER_SIZE; all->next = NULL;
	g_seg[0] = (Seg){ g_arena, size, out[0], 0, all };
	pthread_t t; pthread_create(&t, NULL, reaper, NULL); pthread_detach(t);
	if (tracing()) fprintf(stderr, "m2w: arena %llu MiB at %p (host 0x%llx)\n", (unsigned long long)(size >> 20), g_arena,
	    (unsigned long long)out[0]);
	g_open = true;
	char who[96]; snprintf(who, sizeof who, "%d %s (uid %u)", getpid(), getprogname(), getuid());
	note(0, who);
	submit(NULL, NULL);          /* at once: which processes hold the device shows without a command buffer of theirs */
	return &g_dev;
}
EXPORT Dev *xm2v_device_open(const char *a, const char *b, const char *c) { (void)a; (void)b; (void)c; return open_device(); }
static void add_device_methods(void);
EXPORT Dev *xm2v_device_open_direct(const char *a, void *f, const char *b, const char *c) { (void)a; (void)f; (void)b; (void)c; add_device_methods(); return open_device(); }
EXPORT void xm2v_device_release(Dev *d) { (void)d; }
static void add_device_methods(void);
EXPORT size_t xm2v_device_name(const Dev *d, char *out, size_t size) {
	(void)d; add_device_methods(); const char *n = "xnu-wasm host GPU (WebGPU)";
	if (out && size) snprintf(out, size, "%s", n);
	return strlen(n);
}
static void add_device_methods(void);
/* Metal reads the device's name and limits as it registers it, before any framework asks for families: the class
 * XnuCpuMetal made for it exists by then, so its methods are completed here */
EXPORT uint64_t xm2v_device_max_buffer_length(const Dev *d) { (void)d; add_device_methods();
	/* the kernel's cap is 64 MiB of arena and segments (wasm_gpu_max_mb; WindowServer, whose arena is 64, has more) */
	return g_info_version < 3 ? g_arena_size / 2 : g_arena_size < 64ull << 20 ? (64ull << 20) - g_arena_size : 64ull << 20; }
EXPORT bool xm2v_device_max_threads_per_threadgroup(const Dev *d, uint64_t out[3]) { (void)d; add_device_methods(); out[0] = 256; out[1] = 256; out[2] = 64; return true; }
EXPORT bool xm2v_device_supports_family(const Dev *d, int64_t f) {
	add_device_methods();
	/* a Mac GPU without Apple-family features (as an Intel Mac's): Mac1-2, Common1-3. Apple families make
	 * frameworks choose what WebGPU can only emulate slowly or not at all: Apple1+ framebuffer fetch (QuartzCore's
	 * blending: a WebGPU pass per primitive), Apple4+ imageblocks (QuartzCore's tile blur kernels) */
	(void)d;
	return f == 2001 || f == 2002 || (f >= 3001 && f <= 3003);
}

/* ---- buffers ---- */
/* user: a no-copy buffer over ordinary memory. The host may touch only what stays where it is (the arena, IOSurfaces: a user page
 * moves and is paged out), so ptr is then a copy in the arena, filled from user when a command buffer that uses it is committed and
 * copied back when that is done: by this process's own loads and stores, so through its own mapping, whatever is behind it */
typedef struct Buf { uint32_t id; uint8_t *ptr; uint64_t len, h; bool own; DeallocFn dealloc; void *ctx; uint8_t *user; bool linear; uint32_t refs; uint64_t last;
	struct Buf *nextShadow; } Buf;
static Buf *buf_make(uint8_t *ptr, uint64_t len, uint64_t h, bool own) {
	Buf *b = calloc(1, sizeof *b); b->id = new_id(); b->ptr = ptr; b->len = len; b->h = h; b->own = own; b->refs = 1;
	PRE(M2W_BUFFER_NEW, b->id, len, h);
	return b;
}
EXPORT Buf *xm2v_buffer_new(Dev *d, uint64_t len, uint64_t opts, const void *bytes) {
	(void)d; (void)opts;
	uint8_t *p = arena_alloc(len ? len : 1, 256);
	if (!p) return NULL;
	if (bytes) memcpy(p, bytes, len); else memset(p, 0, len);
	return buf_make(p, len, h_of(p), true);
}
EXPORT Buf *xm2v_buffer_new_page_aligned(Dev *d, uint64_t len, uint64_t opts, const void *bytes) {
	(void)d; (void)opts;
	uint8_t *p = arena_alloc(len ? len : 1, 16384);
	if (!p) return NULL;
	if (bytes) memcpy(p, bytes, len); else memset(p, 0, len);
	return buf_make(p, len, h_of(p), true);
}
/* the host address of memory the host may use in place: the arena, or (kM2WTranslate of an info version 2 kernel) an IOSurface; else 0.
 * An older kernel answers for any memory that is contiguous at the moment: not asked */
static uint64_t translate(const void *p, uint64_t len) {
	Seg *own = seg_of(p);
	if (own) return (uint64_t)((const uint8_t *)p - own->base) + len <= own->size ? h_of(p) : 0;
	if (g_info_version < 2) return 0;
	uint64_t in[2] = { (uint64_t)(uintptr_t)p, len }, out[1] = {0}; uint32_t outn = 1;
	if (IOConnectCallScalarMethod(g_conn, kM2WTranslate, in, 2, out, &outn) != KERN_SUCCESS) return 0;
	if (out[0] || !len) return out[0];
	/* a page this process has not touched yet has no translation: a surface is mapped as it is used. Touched,
	 * if it is all readable, and asked once more */
	mach_vm_address_t a = (mach_vm_address_t)(uintptr_t)p, end = a + len;
	for (mach_vm_address_t at = a; at < end;) {
		mach_vm_size_t n = 0; vm_region_basic_info_data_64_t info; mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64; mach_port_t name = MACH_PORT_NULL; mach_vm_address_t r = at;
		if (mach_vm_region(mach_task_self(), &r, &n, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&info, &count, &name) != KERN_SUCCESS || r > at || !(info.protection & VM_PROT_READ)) return 0;
		at = r + n;
	}
	for (mach_vm_address_t at = a & ~0xfffull; at < end; at += 4096) (void)*(volatile const uint8_t *)(uintptr_t)(at < a ? a : at);
	outn = 1; out[0] = 0;
	if (IOConnectCallScalarMethod(g_conn, kM2WTranslate, in, 2, out, &outn) != KERN_SUCCESS) return 0;
	return out[0];
}
static Buf *g_shadows;   /* every buffer with a user, under g_shadow_lock */
static pthread_mutex_t g_shadow_lock = PTHREAD_MUTEX_INITIALIZER, g_fill_lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER;
static void buf_put(Buf *b) {
	if (__atomic_sub_fetch(&b->refs, 1, __ATOMIC_ACQ_REL)) return;
	if (b->user) {
		pthread_mutex_lock(&g_shadow_lock);
		for (Buf **pp = &g_shadows; *pp; pp = &(*pp)->nextShadow) if (*pp == b) { *pp = b->nextShadow; break; }
		pthread_mutex_unlock(&g_shadow_lock);
	}
	if (b->own) arena_free(b->ptr, b->len ? b->len : 1);
	if (b->dealloc) b->dealloc(b->user ? b->user : b->ptr, b->len, b->ctx);
	free(b);
}
/* what the GPU changed goes to the user's memory, nothing else does */
static void shadows_out(Shadows *s) {
	for (; s; s = s->next) {
		Buf *b = s->b;
		for (uint64_t i = 0; s->was && i < b->len;) {
			uint64_t a = i, n = b->len - i < 64 ? b->len - i : 64;
			if (!memcmp(b->ptr + i, s->was + i, n)) { i += n; continue; }
			for (; i < a + n; i++) if (b->ptr[i] != s->was[i]) b->user[i] = b->ptr[i];
		}
	}
}
static void shadows_done(Shadows *s) { while (s) { Shadows *n = s->next; buf_put(s->b); free(s->was); free(s); s = n; } }
static void shadows_at(Shadows *s, uint64_t seq) { for (; s; s = s->next) __atomic_store_n(&s->b->last, seq, __ATOMIC_RELEASE); }
/* a command buffer's shadows, filled (after the batches that still write them are done); the list goes with its batch */
static bool shadows_in(Shadows *s) {
	for (; s; s = s->next) {
		Buf *b = s->b;
		uint64_t last = __atomic_load_n(&b->last, __ATOMIC_ACQUIRE);
		if (last && !wait_seq(last, 60000)) return false;
		if (!(s->was = malloc(b->len ? b->len : 1))) return false;
		memcpy(b->ptr, b->user, b->len); memcpy(s->was, b->ptr, b->len);
	}
	return true;
}
static void shadow_use(Shadows **list, Buf *b) {
	if (!b || !b->user) return;
	for (Shadows *s = *list; s; s = s->next) if (s->b == b) return;
	uint32_t n = __atomic_load_n(&b->refs, __ATOMIC_ACQUIRE);   /* not one that is going */
	do { if (!n) return; } while (!__atomic_compare_exchange_n(&b->refs, &n, n + 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
	Shadows *s = calloc(1, sizeof *s); s->b = b; s->next = *list; *list = s;
}
EXPORT Buf *xm2v_buffer_new_no_copy_dealloc(Dev *d, void *ptr, uint64_t len, uint64_t opts, DeallocFn fn, void *ctx) {
	(void)d; (void)opts;
	uint64_t h = translate(ptr, len), page = (uint64_t)getpagesize();
	if (h) { Buf *b = buf_make(ptr, len, h, false); b->dealloc = fn; b->ctx = ctx; return b; }
	/* whole pages whose owner waits for the deallocator: XnuCpuMetal maps arena pages there instead (its fallback) */
	if (fn && !((uintptr_t)ptr % page) && !(len % page)) return NULL;
	uint8_t *p = arena_alloc(len ? len : 1, 256);
	if (!p) return NULL;
	memcpy(p, ptr, len);
	Buf *b = buf_make(p, len, h_of(p), true); b->user = ptr; b->dealloc = fn; b->ctx = ctx;
	pthread_mutex_lock(&g_shadow_lock); b->nextShadow = g_shadows; g_shadows = b; pthread_mutex_unlock(&g_shadow_lock);
	return b;
}
EXPORT Buf *xm2v_buffer_new_no_copy(Dev *d, void *ptr, uint64_t len, uint64_t opts) { return xm2v_buffer_new_no_copy_dealloc(d, ptr, len, opts, NULL, NULL); }
/* buffers freed after the batch that carries their free command completes (the host may still read them) */
typedef struct Zombie { Buf *b; uint64_t after; struct Zombie *next; } Zombie;
static Zombie *g_zombies;
static void bury(uint64_t done) {
	pthread_mutex_lock(&g_pend_lock);
	Zombie **pp = &g_zombies, *dead = NULL;
	while (*pp) { Zombie *z = *pp; if (z->after <= done) { *pp = z->next; z->next = dead; dead = z; } else pp = &z->next; }
	pthread_mutex_unlock(&g_pend_lock);
	while (dead) {
		Zombie *z = dead; dead = z->next; Buf *b = z->b;
		buf_put(b); free(z);
	}
}
EXPORT void xm2v_buffer_release(Buf *b) {
	if (!b) return;
	pthread_mutex_lock(&g_pre_lock);
	CMD(&g_pre, M2W_OBJECT_FREE, b->id);
	Zombie *z = calloc(1, sizeof *z); z->b = b;
	pthread_mutex_lock(&g_pend_lock); z->after = g_seq + 1; z->next = g_zombies; g_zombies = z; pthread_mutex_unlock(&g_pend_lock);
	pthread_mutex_unlock(&g_pre_lock);
}
EXPORT void *xm2v_buffer_contents(const Buf *b) { return b ? b->user ? b->user : b->ptr : NULL; }
EXPORT uint64_t xm2v_buffer_length(const Buf *b) { return b ? b->len : 0; }
/* a buffer whose address is known may be used by any command buffer without being named */
EXPORT uint64_t xm2v_buffer_gpu_address(const Buf *b) { if (b && b->user) ((Buf *)b)->linear = true; return b ? b->h : 0; }
EXPORT void xm2v_buffer_did_modify_range(const Buf *b, uint64_t loc, uint64_t len) { (void)b; (void)loc; (void)len; }

/* ---- textures ---- */
typedef struct Tex { uint32_t id; TexDesc d; } Tex;
static Tex *tex_make(const TexDesc *d, uint64_t backing, uint64_t bpr) {
	Tex *t = calloc(1, sizeof *t); t->id = new_id(); t->d = *d;
	PRE(M2W_TEXTURE_NEW, t->id, d->texture_type, d->pixel_format, d->width, d->height ? d->height : 1, d->depth ? d->depth : 1,
	    d->mipmap_level_count ? d->mipmap_level_count : 1, d->sample_count ? d->sample_count : 1,
	    d->array_length ? d->array_length : 1, d->usage, backing, bpr);
	return t;
}
EXPORT Tex *xm2v_texture_new(Dev *dv, const TexDesc *d) { (void)dv; return tex_make(d, 0, 0); }
EXPORT Tex *xm2v_buffer_new_texture(Buf *b, const TexDesc *d, uint64_t off, uint64_t bpr) { if (!b) return NULL; b->linear = true; return tex_make(d, b->h + off, bpr); }
EXPORT Tex *xm2v_buffer_new_linear_texture(Buf *b, const TexDesc *d, uint64_t off, uint64_t bpr, uint64_t bpi) { (void)bpi; return xm2v_buffer_new_texture(b, d, off, bpr); }
EXPORT bool xm2v_pixel_format_is_ycbcr(uint64_t f) { return f >= 500 && f < 600; }
EXPORT Tex *xm2v_buffer_new_texture_with_iosurface_ycbcr(Buf *b, const TexDesc *d, uint64_t lo, uint64_t lbpr, bool planar,
    uint32_t spf, uint64_t plane, uint64_t sw, uint64_t sh, uint64_t co, uint64_t cbpr, const char *m) {
	(void)b; (void)d; (void)lo; (void)lbpr; (void)planar; (void)spf; (void)plane; (void)sw; (void)sh; (void)co; (void)cbpr; (void)m;
	err("YCbCr IOSurface textures: not yet"); return NULL;
}
EXPORT Tex *xm2v_texture_new_view(Tex *t, uint64_t fmt, uint64_t type, uint64_t l0, uint64_t nl, uint64_t s0, uint64_t ns) {
	if (!t) return NULL;
	Tex *v = calloc(1, sizeof *v); v->id = new_id(); v->d = t->d; v->d.pixel_format = fmt; v->d.texture_type = type;
	v->d.mipmap_level_count = nl;
	PRE(M2W_TEXTURE_VIEW, v->id, t->id, fmt, type, l0, nl, s0, ns);
	return v;
}
EXPORT void xm2v_texture_release(Tex *t) { if (t) { PRE(M2W_OBJECT_FREE, t->id); free(t); } }
EXPORT uint64_t xm2v_texture_gpu_resource_id(const Tex *t) { return t ? t->id : 0; }
/* every pixel format with a size: MTLPixelFormat, bytes per block, block width and height (host/formats.mjs; the two are
 * kept equal by tests/gpu/formats.test.mjs) */
static const struct texel { uint16_t format; uint8_t bytes, bw, bh; } kTexels[] = {
	{1,1,1,1}, {10,1,1,1}, {11,1,1,1}, {12,1,1,1}, {13,1,1,1}, {14,1,1,1}, {20,2,1,1}, {22,2,1,1}, {23,2,1,1}, {24,2,1,1}, 
	{25,2,1,1}, {30,2,1,1}, {31,2,1,1}, {32,2,1,1}, {33,2,1,1}, {34,2,1,1}, {40,2,1,1}, {41,2,1,1}, {42,2,1,1}, 
	{43,2,1,1}, {53,4,1,1}, {54,4,1,1}, {55,4,1,1}, {60,4,1,1}, {62,4,1,1}, {63,4,1,1}, {64,4,1,1}, {65,4,1,1}, 
	{70,4,1,1}, {71,4,1,1}, {72,4,1,1}, {73,4,1,1}, {74,4,1,1}, {80,4,1,1}, {81,4,1,1}, {90,4,1,1}, {91,4,1,1}, 
	{92,4,1,1}, {93,4,1,1}, {94,4,1,1}, {103,8,1,1}, {104,8,1,1}, {105,8,1,1}, {110,8,1,1}, {112,8,1,1}, {113,8,1,1}, 
	{114,8,1,1}, {115,8,1,1}, {123,16,1,1}, {124,16,1,1}, {125,16,1,1}, {130,8,4,4}, {131,8,4,4}, {132,16,4,4}, 
	{133,16,4,4}, {134,16,4,4}, {135,16,4,4}, {140,8,4,4}, {141,8,4,4}, {142,16,4,4}, {143,16,4,4}, {150,16,4,4}, 
	{151,16,4,4}, {152,16,4,4}, {153,16,4,4}, {160,8,1,1}, {161,8,1,1}, {162,8,1,1}, {163,8,1,1}, {164,8,1,1}, 
	{165,8,1,1}, {166,8,1,1}, {167,8,1,1}, {170,8,4,4}, {172,8,4,4}, {174,16,4,4}, {176,16,4,4}, {178,16,4,4}, 
	{179,16,4,4}, {180,8,4,4}, {181,8,4,4}, {182,8,4,4}, {183,8,4,4}, {186,16,4,4}, {187,16,5,4}, {188,16,5,5}, 
	{189,16,6,5}, {190,16,6,6}, {192,16,8,5}, {193,16,8,6}, {194,16,8,8}, {195,16,10,5}, {196,16,10,6}, {197,16,10,8}, 
	{198,16,10,10}, {199,16,12,10}, {200,16,12,12}, {204,16,4,4}, {205,16,5,4}, {206,16,5,5}, {207,16,6,5}, {208,16,6,6}, 
	{210,16,8,5}, {211,16,8,6}, {212,16,8,8}, {213,16,10,5}, {214,16,10,6}, {215,16,10,8}, {216,16,10,10}, {217,16,12,10}, 
	{218,16,12,12}, {222,16,4,4}, {223,16,5,4}, {224,16,5,5}, {225,16,6,5}, {226,16,6,6}, {228,16,8,5}, {229,16,8,6}, 
	{230,16,8,8}, {231,16,10,5}, {232,16,10,6}, {233,16,10,8}, {234,16,10,10}, {235,16,12,10}, {236,16,12,12}, 
	{240,4,1,1}, {241,4,1,1}, {250,2,1,1}, {252,4,1,1}, {253,1,1,1}, {255,4,1,1}, {260,8,1,1}, {261,8,1,1}, {262,4,1,1}, 
	{552,8,1,1}, {553,8,1,1}, {554,4,1,1}, {555,4,1,1},
};
static struct texel texel_of(uint64_t f) {
	for (size_t i = 0; i < sizeof kTexels / sizeof kTexels[0]; i++) if (kTexels[i].format == f) return kTexels[i];
	return (struct texel){ 0, 0, 1, 1 };   /* not known: whole strides */
}
/* copy a region row by row: Metal touches w texels of each of h rows (of d images), not whole strides */
static void copy_region(uint8_t *dst, const uint8_t *src, uint64_t bpr, uint64_t bpi, uint64_t w, uint64_t h, uint64_t d, struct texel x) {
	uint64_t rows = (h + x.bh - 1) / x.bh, row = x.bytes ? (w + x.bw - 1) / x.bw * x.bytes : bpr, img = bpi ? bpi : bpr * rows;
	if (bpr && row > bpr) row = bpr;
	for (uint64_t k = 0; k < d; k++)
		for (uint64_t r = 0; r < rows; r++) memcpy(dst + k * img + r * bpr, src + k * img + r * bpr, row);
}
/* what the region's copy touches: not the last row's padding, which may lie past a surface's end */
static uint64_t region_span(struct texel x, uint64_t bpr, uint64_t bpi, uint64_t w, uint64_t h, uint64_t d) {
	uint64_t rows = (h + x.bh - 1) / x.bh, row = x.bytes ? (w + x.bw - 1) / x.bw * x.bytes : bpr, img = bpi ? bpi : bpr * rows;
	return img * ((d ? d : 1) - 1) + bpr * (rows ? rows - 1 : 0) + row;
}
/* through the arena, by as many rows as it has room for (a plane of a 4K image is larger than most processes' arenas) */
static bool staged(const Tex *t, uint32_t op, uint8_t *mem, uint64_t bpr, uint64_t bpi, uint64_t x, uint64_t y, uint64_t z, uint64_t w, uint64_t h, uint64_t d, uint64_t lvl, uint64_t slice, struct texel x_) {
	uint64_t rows = (h + x_.bh - 1) / x_.bh, img = bpi ? bpi : bpr * rows; bool ok = true;
	if (!rows) return true;
	for (uint64_t k = 0; ok && k < (d ? d : 1); k++) {
		uint64_t band = rows; uint8_t *st = NULL;
		const uint64_t most = g_arena_size / 4;
		if (band * bpr > most) band = most / bpr ? most / bpr : 1;
		while (!(st = arena_alloc(band * bpr, 256)) && band > 1) band = (band + 1) / 2;
		if (!st) return false;
		const uint64_t size = band * bpr;
		for (uint64_t r = 0; ok && r < rows; r += band) {
			uint64_t n = rows - r < band ? rows - r : band, hh = (r + n) * x_.bh > h ? h - r * x_.bh : n * x_.bh;
			uint8_t *at = mem + k * img + r * bpr;
			if (op == M2W_TEXTURE_WRITE) copy_region(st, at, bpr, 0, w, hh, 1, x_);
			Vec v = {0}; CMD(&v, op, t->id, x, y + r * x_.bh, z + k, w, hh, 1, lvl, slice, bpr, 0, h_of(st));
			ok = roundtrip(&v); free(v.p);
			if (ok && op == M2W_TEXTURE_READ) copy_region(at, st, bpr, 0, w, hh, 1, x_);
		}
		arena_free(st, size);
	}
	return ok;
}
EXPORT bool xm2v_texture_replace_region(const Tex *t, uint64_t x, uint64_t y, uint64_t z, uint64_t w, uint64_t h, uint64_t d,
    uint64_t lvl, uint64_t slice, const void *bytes, uint64_t bpr, uint64_t bpi) {
	if (!t) return false;
	struct texel x_ = texel_of(t->d.pixel_format);
	uint64_t n = region_span(x_, bpr, bpi, w, h, d);
	/* memory the host can read in place (an IOSurface: wired, contiguous): no staging copy */
	uint64_t direct = n >= 65536 ? translate(bytes, n) : 0;
	if (!direct) return staged(t, M2W_TEXTURE_WRITE, (uint8_t *)(uintptr_t)bytes, bpr, bpi, x, y, z, w, h, d, lvl, slice, x_);
	Vec v = {0}; CMD(&v, M2W_TEXTURE_WRITE, t->id, x, y, z, w, h, d, lvl, slice, bpr, bpi, direct);
	bool ok = roundtrip(&v); free(v.p);
	return ok;
}
EXPORT bool xm2v_texture_get_bytes(const Tex *t, void *out, uint64_t bpr, uint64_t bpi, uint64_t x, uint64_t y, uint64_t z,
    uint64_t w, uint64_t h, uint64_t d, uint64_t lvl, uint64_t slice) {
	if (!t) return false;
	struct texel x_ = texel_of(t->d.pixel_format);
	uint64_t n = region_span(x_, bpr, bpi, w, h, d);
	/* straight into memory the host can write in place (an IOSurface XnuCpuMetal syncs after each command
	 * buffer): no staging copy, and the host knows the texture's mirror (the display presents it from the GPU) */
	uint64_t direct = n >= 65536 ? translate(out, n) : 0;
	if (!direct) return staged(t, M2W_TEXTURE_READ, out, bpr, bpi, x, y, z, w, h, d, lvl, slice, x_);
	Vec v = {0}; CMD(&v, M2W_TEXTURE_READ, t->id, x, y, z, w, h, d, lvl, slice, bpr, bpi, direct);
	bool ok = roundtrip(&v); free(v.p);
	return ok;
}

/* ---- libraries, functions ---- */
typedef struct Lib { uint32_t id; uint32_t n; char **names; uint32_t *types; } Lib;
typedef struct Fn { uint32_t id; uint32_t type; } Fn;
EXPORT Lib *xm2v_library_new_with_data(Dev *dv, const void *bytes, size_t len) {
	(void)dv;
	Lib *l = calloc(1, sizeof *l); l->id = new_id();
	uint8_t *data = NULL;
	uint64_t dataH = 0;
	if (len <= (8u << 20)) {
		data = arena_alloc(len, 256); if (!data) { free(l); return NULL; }
		memcpy(data, bytes, len); dataH = h_of(data);
	} else {
		/* bigger than a share of the arena: in 8 MiB pieces the host puts together (dataH 0 = those) */
		size_t piece = 8u << 20;
		uint8_t *st = arena_alloc(piece, 256); if (!st) { free(l); return NULL; }
		for (size_t off = 0; off < len; off += piece) {
			size_t n = len - off < piece ? len - off : piece;
			memcpy(st, (const uint8_t *)bytes + off, n);
			Vec v = {0}; CMD(&v, M2W_LIBRARY_DATA, l->id, off, len, h_of(st), n);
			bool ok = roundtrip(&v); free(v.p);
			if (!ok) { arena_free(st, piece); free(l); err("metallib upload failed"); return NULL; }
		}
		arena_free(st, piece);
	}
	uint64_t cap = 65536; uint8_t *reply = arena_alloc(cap, 256); if (!reply) { if (data) arena_free(data, len); free(l); return NULL; }
	memset(reply, 0, 8);
	Vec v = {0}; CMD(&v, M2W_LIBRARY_NEW, l->id, dataH, len, h_of(reply), cap);
	bool ok = roundtrip(&v); free(v.p);
	/* reply: u32 status (0 ok), u32 count, then count x {u32 type, u32 name length, name, padded to 4}, or a message */
	uint32_t status, count;
	memcpy(&status, reply, 4); memcpy(&count, reply + 4, 4);
	if (!ok || status) {
		err("host could not read the metallib: %s", ok ? (char *)reply + 8 : "no reply");
		arena_free(reply, cap); if (data) arena_free(data, len); free(l); return NULL;
	}
	l->n = count; l->names = calloc(count, sizeof(char *)); l->types = calloc(count, 4);
	uint8_t *p = reply + 8;
	for (uint32_t i = 0; i < count; i++) {
		uint32_t ty, nl; memcpy(&ty, p, 4); memcpy(&nl, p + 4, 4);
		l->types[i] = ty; l->names[i] = strndup((char *)p + 8, nl);
		p += 8 + ((nl + 3) & ~3u);
	}
	arena_free(reply, cap); if (data) arena_free(data, len);
	return l;
}
EXPORT void xm2v_library_release(Lib *l) {
	if (!l) return;
	PRE(M2W_OBJECT_FREE, l->id);
	for (uint32_t i = 0; i < l->n; i++) free(l->names[i]);
	free(l->names); free(l->types); free(l);
}
EXPORT size_t xm2v_library_function_count(const Lib *l) { return l ? l->n : 0; }
EXPORT size_t xm2v_library_function_name_at(const Lib *l, size_t i, char *out, size_t size) {
	if (!l || i >= l->n) return 0;
	if (out && size) snprintf(out, size, "%s", l->names[i]);
	return strlen(l->names[i]);
}
EXPORT size_t xm2v_library_extern_function_count(const Lib *l) { (void)l; return 0; }
EXPORT size_t xm2v_library_extern_function_name_at(const Lib *l, size_t i, char *o, size_t s) { (void)l; (void)i; (void)o; (void)s; return 0; }
static Fn *fn_make_named(Lib *l, const char *name, const char *link, const Constant *c, uint32_t nc);
static Fn *fn_make_c(Lib *l, const char *name, const Constant *c, uint32_t nc) { return fn_make_named(l, name, NULL, c, nc); }
static Fn *fn_make(Lib *l, const char *name) { return fn_make_c(l, name, NULL, 0); }
/* link: the name other functions call it by when it is linked into a pipeline (specializedName), else its own */
static Fn *fn_make_named(Lib *l, const char *name, const char *link, const Constant *c, uint32_t nc) {
	if (!l || !name) return NULL;
	uint32_t ty = 0; bool found = false;
	for (uint32_t i = 0; i < l->n; i++) if (!strcmp(l->names[i], name)) { ty = l->types[i]; found = true; break; }
	if (!found) { err("no function %s in the library", name); return NULL; }
	Fn *f = calloc(1, sizeof *f); f->id = new_id(); f->type = ty;
	pthread_mutex_lock(&g_pre_lock);
	size_t at = cmd_begin(&g_pre, M2W_FUNCTION_NEW); put(&g_pre, f->id); put(&g_pre, l->id); putbytes(&g_pre, name, strlen(name));
	/* function constants (MTLFunctionConstantValues): count, then {index, MTLDataType, name, value bytes} each */
	put(&g_pre, nc);
	for (uint32_t i = 0; i < nc; i++) {
		put(&g_pre, c[i].index); put(&g_pre, c[i].data_type);
		putbytes(&g_pre, c[i].name ? c[i].name : "", c[i].name ? strlen(c[i].name) : 0);
		putbytes(&g_pre, c[i].bytes, c[i].bytes ? c[i].length : 0);
	}
	putbytes(&g_pre, link ? link : "", link ? strlen(link) : 0);
	cmd_end(&g_pre, at);
	pthread_mutex_unlock(&g_pre_lock);
	return f;
}
EXPORT Fn *xm2v_library_new_function(Lib *l, const char *name) { return fn_make(l, name); }
EXPORT Fn *xm2v_library_new_extern_function(Lib *l, const char *name) { return fn_make(l, name); }
EXPORT Fn *xm2v_library_new_function_specialized(Lib *l, const char *name, const Constant *c, uint32_t n) {
	return fn_make_c(l, name, c, n);
}
EXPORT Fn *xm2v_library_new_function_specialized_zero_rest(Lib *l, const char *name, const Constant *c, uint32_t n) { return xm2v_library_new_function_specialized(l, name, c, n); }
EXPORT Fn *xm2v_library_new_function_with_descriptor(Lib *l, const char *name, const char *sn, const Constant *c, uint32_t n, uint64_t o) {
	(void)o; return fn_make_named(l, name, sn, c, n);
}
EXPORT void xm2v_function_release(Fn *f) { if (f) { PRE(M2W_OBJECT_FREE, f->id); free(f); } }
EXPORT uint32_t xm2v_function_type(const Fn *f) { return f ? f->type : 0; }

typedef struct Obj { uint32_t id, nlinked; struct linked { uint32_t stage, fn; } *linked; } Obj;   /* linked: a pipeline's functions, in the order the host has them */
/* ---- argument encoders: the layout is the host's (it reads the shader), what is encoded is the guest's memory. A handle is 8 bytes:
 * a buffer's gpuAddress, a texture's or sampler's gpuResourceID; the host follows them when a draw or dispatch uses the buffer ---- */
typedef struct ArgEnc { struct m2w_args *a; uint32_t table; uint8_t *p, *end; } ArgEnc;
static ArgEnc *argenc_make(struct m2w_args *a, uint32_t table) { ArgEnc *e = calloc(1, sizeof *e); e->a = a; e->table = table; return e; }
EXPORT void xm2v_argument_encoder_release(ArgEnc *e) {
	if (!e) return;
	if (!__atomic_sub_fetch(&e->a->refs, 1, __ATOMIC_ACQ_REL)) free(e->a);
	free(e);
}
EXPORT ArgEnc *xm2v_function_new_argument_encoder(Fn *f, uint32_t index) {
	if (!f) return NULL;
	uint64_t cap = 65536; uint8_t *reply = arena_alloc(cap, 256);
	if (!reply) return NULL;
	memset(reply, 0, 8);
	Vec v = {0}; CMD(&v, M2W_FUNCTION_ARGUMENTS, f->id, h_of(reply), cap);
	struct m2w_args *a = roundtrip(&v) ? m2w_args_parse((const uint32_t *)(const void *)reply, cap / 4) : NULL;
	free(v.p); arena_free(reply, cap);
	for (uint32_t t = 0; a && t < a->ntables; t++) if (a->t[t].index == index) return argenc_make(a, t);
	free(a); err("no argument buffer at index %u", index); return NULL;
}
EXPORT uint64_t xm2v_argument_encoder_encoded_length(const ArgEnc *e) { return e ? e->a->t[e->table].size : 0; }
EXPORT uint64_t xm2v_argument_encoder_alignment(const ArgEnc *e) { return e ? e->a->t[e->table].align : 1; }
EXPORT bool xm2v_argument_encoder_set_argument_buffer(ArgEnc *e, Buf *b, uint64_t o) {
	if (!e) return false;
	e->p = e->end = NULL;
	if (!b) return true;
	if (o > b->len) return err("an argument buffer at %llu of %llu bytes", (unsigned long long)o, (unsigned long long)b->len), false;
	uint8_t *c = b->user ? b->user : b->ptr;
	e->p = c + o; e->end = c + b->len; return true;
}
EXPORT bool xm2v_argument_encoder_set_argument_buffer_array_element(ArgEnc *e, Buf *b, uint64_t o, uint64_t i) {
	return e && xm2v_argument_encoder_set_argument_buffer(e, b, o + i * e->a->t[e->table].size);
}
static uint8_t *argenc_at(const ArgEnc *e, uint32_t index, uint32_t kind, uint32_t bytes) {
	uint64_t o; const struct m2w_arg *m = e && e->p ? m2w_args_find(e->a, e->table, index, &o) : NULL;
	if (!m || (kind && m->kind != kind) || o + bytes > (uint64_t)(e->end - e->p)) return NULL;
	return e->p + o;
}
static bool argenc_handle(const ArgEnc *e, uint32_t index, uint32_t kind, uint64_t handle) {
	uint8_t *p = argenc_at(e, index, kind, 8);
	if (!p) return err("argument %u of an argument buffer: not such a one", index), false;
	memcpy(p, &handle, 8); return true;
}
EXPORT bool xm2v_argument_encoder_set_buffer(const ArgEnc *e, Buf *b, uint64_t o, uint32_t i) {
	return argenc_handle(e, i, M2W_ARG_BUFFER, b ? xm2v_buffer_gpu_address(b) + o : 0);
}
EXPORT bool xm2v_argument_encoder_set_texture(const ArgEnc *e, Tex *t, uint32_t i) { return argenc_handle(e, i, M2W_ARG_TEXTURE, t ? t->id : 0); }
EXPORT uint64_t xm2v_sampler_gpu_resource_id(const Obj *o);
EXPORT bool xm2v_argument_encoder_set_sampler(const ArgEnc *e, Obj *s, uint32_t i) { return argenc_handle(e, i, M2W_ARG_SAMPLER, xm2v_sampler_gpu_resource_id(s)); }
EXPORT bool xm2v_argument_encoder_set_compute_pipeline(const ArgEnc *e, void *p, uint32_t i) { (void)e; (void)p; (void)i; return err("pipelines in argument buffers: not translated"), false; }
EXPORT bool xm2v_argument_encoder_set_render_pipeline(const ArgEnc *e, void *p, uint32_t i) { (void)e; (void)p; (void)i; return err("pipelines in argument buffers: not translated"), false; }
EXPORT void *xm2v_argument_encoder_constant_data(const ArgEnc *e, uint32_t i) { return argenc_at(e, i, 0, 1); }
EXPORT ArgEnc *xm2v_argument_encoder_new_nested(const ArgEnc *e, uint32_t i) {
	uint64_t o; const struct m2w_arg *m = e ? m2w_args_find(e->a, e->table, i, &o) : NULL;
	if (!m || !m->table) { err("argument %u points to no argument buffer", i); return NULL; }
	__atomic_add_fetch(&e->a->refs, 1, __ATOMIC_ACQ_REL);
	return argenc_make(e->a, m->table);
}

/* ---- pipelines, states ---- */
/* MTLLinkedFunctions: the functions a stage (an MTLFunctionType) may call by name */
static void put_linked(Vec *v, Obj *o, uint64_t stage, Fn *const *l, uint32_t n) {
	if (!n) return;
	o->linked = realloc(o->linked, (o->nlinked + n) * sizeof *o->linked);
	for (uint32_t i = 0; i < n; i++) { uint32_t id = l[i] ? l[i]->id : 0; put(v, stage); put(v, id); o->linked[o->nlinked++] = (struct linked){ (uint32_t)stage, id }; }
}
static void pipeline_free(Obj *o) { if (o) { PRE(M2W_OBJECT_FREE, o->id); free(o->linked); free(o); } }
EXPORT Obj *xm2v_compute_pipeline_new_with_linked(Dev *d, Fn *f, Fn *const *l, uint32_t ln, Fn *const *p, uint32_t pn);
EXPORT Obj *xm2v_compute_pipeline_new(Dev *d, Fn *f) {
	return xm2v_compute_pipeline_new_with_linked(d, f, NULL, 0, NULL, 0);
}
EXPORT Obj *xm2v_compute_pipeline_new_with_linked(Dev *d, Fn *f, Fn *const *l, uint32_t ln, Fn *const *p, uint32_t pn) {
	(void)d; if (!f) return NULL;
	Obj *o = calloc(1, sizeof *o); o->id = new_id();
	pthread_mutex_lock(&g_pre_lock);
	Vec *v = &g_pre; size_t at = cmd_begin(v, M2W_COMPUTE_PIPELINE_NEW);
	put(v, o->id); put(v, f->id); put(v, ln + pn); put_linked(v, o, 3, l, ln); put_linked(v, o, 3, p, pn);
	cmd_end(v, at); pthread_mutex_unlock(&g_pre_lock);
	return o;
}
EXPORT void xm2v_compute_pipeline_release(Obj *o) { pipeline_free(o); }
EXPORT uint64_t xm2v_compute_pipeline_max_threads(const Obj *o) { (void)o; return 256; }
EXPORT uint64_t xm2v_compute_pipeline_thread_width(const Obj *o) { (void)o; return 32; }
EXPORT uint64_t xm2v_compute_pipeline_static_tg_mem(const Obj *o) { (void)o; return 0; }
EXPORT Obj *xm2v_render_pipeline_new(Dev *dv, const RPDesc *d) {
	(void)dv;
	if (!d || !d->vertex_function) { err("render pipeline without a vertex function"); return NULL; }
	Obj *o = calloc(1, sizeof *o); o->id = new_id();
	pthread_mutex_lock(&g_pre_lock);
	Vec *v = &g_pre; size_t at = cmd_begin(v, M2W_RENDER_PIPELINE_NEW);
	put(v, o->id); put(v, d->vertex_function->id); put(v, d->fragment_function ? d->fragment_function->id : 0);
	put(v, d->color_attachment_count);
	for (int i = 0; i < 8; i++) {
		const ColorDesc *c = &d->color_attachments[i];
		put(v, c->pixel_format); put(v, c->blending_enabled); put(v, c->rgb_blend_op); put(v, c->alpha_blend_op);
		put(v, c->src_rgb_blend); put(v, c->dst_rgb_blend); put(v, c->src_alpha_blend); put(v, c->dst_alpha_blend);
		put(v, c->write_mask);
	}
	put(v, d->depth_attachment_pixel_format); put(v, d->stencil_attachment_pixel_format); put(v, d->sample_count ? d->sample_count : 1);
	put(v, d->vertex_attribute_count);
	for (uint32_t i = 0; i < d->vertex_attribute_count; i++) {
		const VAttr *a = &d->vertex_attributes[i]; put(v, a->index); put(v, a->format); put(v, a->offset); put(v, a->buffer_index);
	}
	put(v, d->vertex_layout_count);
	for (uint32_t i = 0; i < d->vertex_layout_count; i++) {
		const VLayout *l = &d->vertex_layouts[i]; put(v, l->index); put(v, l->stride); put(v, l->step_function); put(v, l->step_rate);
	}
	put(v, d->vertex_linked_function_count + d->vertex_private_linked_function_count + d->fragment_linked_function_count + d->fragment_private_linked_function_count);
	put_linked(v, o, 1, d->vertex_linked_functions, d->vertex_linked_function_count);
	put_linked(v, o, 1, d->vertex_private_linked_functions, d->vertex_private_linked_function_count);
	put_linked(v, o, 2, d->fragment_linked_functions, d->fragment_linked_function_count);
	put_linked(v, o, 2, d->fragment_private_linked_functions, d->fragment_private_linked_function_count);
	cmd_end(v, at);
	pthread_mutex_unlock(&g_pre_lock);
	return o;
}
EXPORT void xm2v_render_pipeline_release(Obj *o) { pipeline_free(o); }
EXPORT Obj *xm2v_sampler_new(Dev *dv, const SampDesc *d) {
	(void)dv; Obj *o = calloc(1, sizeof *o); o->id = new_id();
	pthread_mutex_lock(&g_pre_lock);
	size_t at = cmd_begin(&g_pre, M2W_SAMPLER_NEW);
	put(&g_pre, o->id); put(&g_pre, d->min_filter); put(&g_pre, d->mag_filter); put(&g_pre, d->mip_filter);
	put(&g_pre, d->s); put(&g_pre, d->t); put(&g_pre, d->r); put(&g_pre, d->max_anisotropy); put(&g_pre, d->compare);
	putf(&g_pre, d->lod_min); putf(&g_pre, d->lod_max); put(&g_pre, d->normalized);
	cmd_end(&g_pre, at);
	pthread_mutex_unlock(&g_pre_lock);
	return o;
}
EXPORT void xm2v_sampler_release(Obj *o) { if (o) { PRE(M2W_OBJECT_FREE, o->id); free(o); } }
EXPORT uint64_t xm2v_sampler_gpu_resource_id(const Obj *o) { return o ? o->id : 0; }
EXPORT Obj *xm2v_depth_stencil_new(Dev *dv, const DSDesc *d) {
	(void)dv; Obj *o = calloc(1, sizeof *o); o->id = new_id();
#define FACE(f) d->f.enabled, d->f.cmp, d->f.fail, d->f.dfail, d->f.pass, d->f.rmask, d->f.wmask
	PRE(M2W_DEPTH_STENCIL_NEW, o->id, d->depth_compare_function, d->depth_write_enabled, FACE(front), FACE(back)); return o;
#undef FACE
}
EXPORT void xm2v_depth_stencil_release(Obj *o) { if (o) { PRE(M2W_OBJECT_FREE, o->id); free(o); } }

/* ---- queues, command buffers ---- */
typedef struct CB { Vec v; uint64_t seq; uint32_t status; Sig *sigs; Shadows *shadows; } CB;
EXPORT Obj *xm2v_queue_new(Dev *d) { (void)d; add_device_methods(); /* the device class exists by now */ return calloc(1, sizeof(Obj)); }
EXPORT void xm2v_queue_release(Obj *q) { free(q); }
EXPORT CB *xm2v_command_buffer_new(Obj *q) { (void)q; CB *c = calloc(1, sizeof *c); c->status = 0; return c; }
EXPORT void xm2v_command_buffer_release(CB *c) { if (c) { shadows_done(c->shadows); free(c->v.p); free(c); } }
EXPORT bool xm2v_command_buffer_commit(CB *c) {
	if (!c) return false;
	/* a linear texture of a shadow is drawn into without the buffer being named */
	pthread_mutex_lock(&g_shadow_lock);
	for (Buf *b = g_shadows; b; b = b->nextShadow) if (b->linear) shadow_use(&c->shadows, b);
	pthread_mutex_unlock(&g_shadow_lock);
	/* filling and sending are one step: the next command buffer with the same shadow waits for this one */
	Shadows *sh = c->shadows; c->shadows = NULL;
	if (sh) pthread_mutex_lock(&g_fill_lock);
	if (!shadows_in(sh)) { pthread_mutex_unlock(&g_fill_lock); shadows_done(sh); c->status = 5; return false; }
	c->seq = submit_with(&c->v, c->sigs, sh); c->sigs = NULL;
	if (sh) pthread_mutex_unlock(&g_fill_lock);
	c->status = c->seq ? 2 /* committed */ : 5 /* error */;
	return c->seq != 0;
}
EXPORT bool xm2v_command_buffer_wait_until_completed(CB *c, uint64_t timeout_ms) {
	if (!c || !c->seq) return false;
	bool ok = wait_seq(c->seq, timeout_ms);
	if (ok) c->status = 4;   /* MTLCommandBufferStatusCompleted */
	return ok;
}
EXPORT uint32_t xm2v_command_buffer_status(const CB *c) {
	if (!c) return 0;
	if (c->status == 2 && g_hdr && g_hdr->done_seq >= c->seq) { reap(); return 4; }   /* (its results are in place) */
	return c->status;
}
EXPORT size_t xm2v_command_buffer_error(const CB *c, char *out, size_t size) {
	(void)c; const char *m = g_hdr && g_hdr->errors ? g_hdr->last_error : "";
	if (out && size) snprintf(out, size, "%s", m);
	return strlen(m);
}
typedef struct Ev { uint64_t value; } Ev;
EXPORT Ev *xm2v_event_new(Dev *d) { (void)d; return calloc(1, sizeof(Ev)); }
EXPORT void xm2v_event_release(Ev *e) { free(e); }
/* one queue, replayed in order on the host: events between command buffers are already satisfied */
EXPORT bool xm2v_command_buffer_encode_signal_event(CB *c, Ev *e, uint64_t v) { (void)c; if (e) e->value = v; return true; }
EXPORT bool xm2v_command_buffer_encode_signal_event_scheduled(CB *c, Ev *e, uint64_t v) { return xm2v_command_buffer_encode_signal_event(c, e, v); }
EXPORT bool xm2v_command_buffer_encode_wait_event(CB *c, Ev *e, uint64_t v) { (void)c; (void)e; (void)v; return true; }
EXPORT bool xm2v_command_buffer_encode_signal_shared_event(CB *c, struct SharedEv *e, uint64_t v) {
	if (!c || !e) return false;
	Sig *s = calloc(1, sizeof *s); s->ev = e; s->value = v; s->next = c->sigs; c->sigs = s; return true;
}
EXPORT bool xm2v_command_buffer_encode_signal_shared_event_scheduled(CB *c, struct SharedEv *e, uint64_t v) { return xm2v_command_buffer_encode_signal_shared_event(c, e, v); }
EXPORT bool xm2v_command_buffer_encode_wait_shared_event(CB *c, struct SharedEv *e, uint64_t v) { (void)c; (void)e; (void)v; return true; }

/* ---- shared events (CPU side; signaled when their command buffer completes) ---- */
EXPORT struct SharedEv *xm2v_shared_event_new(Dev *d) {
	(void)d; struct SharedEv *e = calloc(1, sizeof *e);
	pthread_mutex_init(&e->m, NULL); pthread_cond_init(&e->cv, NULL); return e;
}
EXPORT struct SharedEv *xm2v_shared_event_new_with_handle(Dev *d, const void *h) { (void)h; return xm2v_shared_event_new(d); }
EXPORT void xm2v_shared_event_release(struct SharedEv *e) { (void)e; /* signals in flight may still name it */ }
EXPORT uint64_t xm2v_shared_event_signaled_value(const struct SharedEv *e) {
	if (e && e->kev) return ((uint64_t (*)(id, SEL))objc_msgSend)(e->kev, sel_registerName("signaledValue"));
	return e ? e->value : 0;
}
EXPORT void xm2v_shared_event_set_signaled_value(const struct SharedEv *e, uint64_t v) {
	if (!e) return;
	struct SharedEv *m = (struct SharedEv *)e;
	pthread_mutex_lock(&m->m); m->value = v; pthread_cond_broadcast(&m->cv); pthread_mutex_unlock(&m->m);
	kev_set(m, v);
}
EXPORT bool xm2v_shared_event_wait_until(const struct SharedEv *e, uint64_t v, uint64_t timeout_ms) {
	if (!e) return false;
	if (e->kev) {   /* other processes may signal it: the kernel's wait */
		reap();
		return ((BOOL (*)(id, SEL, uint64_t, uint64_t))objc_msgSend)(e->kev, sel_registerName("waitUntilSignaledValue:timeoutMS:"), v,
		    timeout_ms ? timeout_ms : ~0ull >> 1) ? true : false;
	}
	for (uint64_t ms = 0; e->value < v; ms++) { if (timeout_ms && ms > timeout_ms) return false; reap(); usleep(1000); }
	return true;
}

/*
 * -[MTLDevice newSharedEventWithMachPort:] (CompositorMetal::SubmitSharedEvent: WindowServer signals the IOSurface
 * shared event of a display swap from its command buffer). XnuCpuMetal's device class lacks it: added here, an
 * XnuCpuMetal shared event (its own class, so its encodeSignalEvent: takes it) over a SharedEv tied to the kernel's.
 */
static id m2w_new_shared_event_with_port(id self, SEL cmd, uint32_t port) {
	(void)self; (void)cmd;
	Class kc = objc_getClass("IOSurfaceSharedEvent"), xc = objc_getClass("XcmSharedEvent");
	if (!kc || !xc || !port) return nil;
	id kev = ((id (*)(id, SEL))objc_msgSend)((id)kc, sel_registerName("alloc"));
	kev = ((id (*)(id, SEL, uint32_t))objc_msgSend)(kev, sel_registerName("initWithMachPort:"), port);
	if (!kev) return nil;
	struct SharedEv *e = xm2v_shared_event_new(NULL);
	e->kev = kev;
	e->value = ((uint64_t (*)(id, SEL))objc_msgSend)(kev, sel_registerName("signaledValue"));
	id x = ((id (*)(id, SEL))objc_msgSend)((id)xc, sel_registerName("alloc"));
	return ((id (*)(id, SEL, void *))objc_msgSend)(x, sel_registerName("initWithHandle:"), e);
}
/* -[XcmSharedEvent eventPort]: CoreAnimation takes a device's shared events for IOSurfaceSharedEvents (on Apple's
 * GPUs they are both); one gets a kernel event at its first use as such, which its value follows from then on */
static uint32_t m2w_shared_event_port(id self, SEL cmd) {
	(void)cmd;
	Ivar iv = class_getInstanceVariable(object_getClass(self), "_handle");
	struct SharedEv *e = iv ? *(struct SharedEv **)((char *)self + ivar_getOffset(iv)) : NULL;
	if (!e) return 0;
	pthread_mutex_lock(&e->m);
	if (!e->kev) {
		Class kc = objc_getClass("IOSurfaceSharedEvent");
		id kev = kc ? ((id (*)(id, SEL))objc_msgSend)((id)kc, sel_registerName("alloc")) : nil;
		kev = kev ? ((id (*)(id, SEL, uint64_t))objc_msgSend)(kev, sel_registerName("initWithOptions:"), 0) : nil;
		if (kev) { e->kev = kev; ((void (*)(id, SEL, uint64_t))objc_msgSend)(kev, sel_registerName("setSignaledValue:"), e->value); }
	}
	id kev = e->kev;
	pthread_mutex_unlock(&e->m);
	return kev ? ((uint32_t (*)(id, SEL))objc_msgSend)(kev, sel_registerName("eventPort")) : 0;
}
/* -[MTLDevice newArgumentEncoderWithArguments:], an NSArray of MTLArgumentDescriptor */
static id m2w_new_argument_encoder(id self, SEL cmd, id list) {
	(void)cmd;
	uint64_t n = list ? ((uint64_t (*)(id, SEL))objc_msgSend)(list, sel_registerName("count")) : 0;
	Class c = objc_getClass("XcmArgumentEncoder");
	if (!n || n > 65536 || !c) return nil;
	struct m2w_arg_desc *d = calloc(n, sizeof *d);
	for (uint64_t i = 0; i < n; i++) {
		id x = ((id (*)(id, SEL, uint64_t))objc_msgSend)(list, sel_registerName("objectAtIndex:"), i);
#define GET(name) ((uint64_t (*)(id, SEL))objc_msgSend)(x, sel_registerName(name))
		d[i] = (struct m2w_arg_desc){ GET("dataType"), GET("index"), GET("arrayLength"), GET("constantBlockAlignment") };
#undef GET
	}
	struct m2w_args *a = m2w_args_describe(d, (uint32_t)n);
	free(d);
	if (!a) return nil;
	id e = ((id (*)(id, SEL))objc_msgSend)((id)c, sel_registerName("alloc"));
	return ((id (*)(id, SEL, void *, id))objc_msgSend)(e, sel_registerName("initWithHandle:device:"), argenc_make(a, 0), self);
}
/* -[MTLDevice supportsFamily:]: ours (xm2v_device_supports_family); XnuCpuMetal's own answers YES for Apple1-2
 * whatever its backend says (for lavapipe's framebuffer fetch) */
static BOOL m2w_supports_family(id self, SEL cmd, int64_t f) { (void)self; (void)cmd; return xm2v_device_supports_family(NULL, f); }
/* -[MTLDevice newComputePipelineStateWithDescriptor:error:] (CA's get_compute_pipeline): the plugin has only the
 * options:reflection: form; Metal's base class sends this one to [self compiler], nil here, so it returned nil
 * ("Metal failed to build compute pipeline", WindowServer's variable blur) */
static id m2w_compute_pso_desc(id self, SEL cmd, id desc, id *error) {
	(void)cmd;
	return ((id (*)(id, SEL, id, uint64_t, id *, id *))objc_msgSend)(self,
	    sel_registerName("newComputePipelineStateWithDescriptor:options:reflection:error:"), desc, 0, NULL, error);
}
/*
 * Metal methods XnuCpuMetal's classes lack (-[XcmComputeEncoder setImageblockWidth:height:] killed WindowServer;
 * Metal's own classes answer each): a logged no-op returning zero, through the forwarding machinery, instead of an
 * exception. Each selector is logged once ("m2w: unimplemented"), the list of what to implement next.
 */
static id m2w_sig_for(id self, SEL cmd, SEL sel) {
	Class sup = class_getSuperclass(object_getClass(self));
	while (sup && class_getMethodImplementation(sup, cmd) == (IMP)m2w_sig_for) sup = class_getSuperclass(sup);
	id sig = sup ? ((id (*)(id, SEL, SEL))class_getMethodImplementation(sup, cmd))(self, cmd, sel) : nil;
	if (sig) return sig;
	/* a void method of up to six object-sized arguments: extra register arguments are simply not read */
	return ((id (*)(id, SEL, const char *))objc_msgSend)((id)objc_getClass("NSMethodSignature"),
	    sel_registerName("signatureWithObjCTypes:"), "v@:@@@@@@");
}
static void m2w_forward(id self, SEL cmd, id inv) {
	(void)cmd;
	SEL sel = ((SEL (*)(id, SEL))objc_msgSend)(inv, sel_registerName("selector"));
	static char seen[64][96]; static int nseen;
	char key[96]; snprintf(key, sizeof key, "%s %s", class_getName(object_getClass(self)), sel_getName(sel));
	for (int i = 0; i < nseen; i++) if (!strcmp(seen[i], key)) return;
	if (nseen < 64) snprintf(seen[nseen++], sizeof seen[0], "%s", key);
	fprintf(stderr, "m2w: unimplemented -[%s] (a no-op returning 0)\n", key);
	char msg[128]; snprintf(msg, sizeof msg, "unimplemented -[%s]%s", key, strstr(key, "ompletionHandler:") ? " (its caller waits forever)" : "");
	note(1, msg);
}
/*
 * The asynchronous pipeline calls the plugin lacks (RenderBox uses the first): Metal's base class passes them to
 * [self compiler], nil here, and the handler was never called: its caller waited forever. The synchronous form, on a
 * global queue (a caller may hold locks its handler takes), with the descriptor as it is now.
 */
extern void *objc_autoreleasePoolPush(void);
extern void objc_autoreleasePoolPop(void *);
static void async_pso(id self, const char *form, id desc, uint64_t opts, id handler, int nargs) {
	if (!handler) return;
	SEL copy = sel_registerName("copy"), rel = sel_registerName("release");
	id d = desc ? ((id (*)(id, SEL))objc_msgSend)(desc, copy) : NULL, h = ((id (*)(id, SEL))objc_msgSend)(handler, copy);
	((id (*)(id, SEL))objc_msgSend)(self, sel_registerName("retain"));
	SEL f = sel_registerName(form);
	dispatch_async(dispatch_get_global_queue(0, 0), ^{
		void *pool = objc_autoreleasePoolPush();
		id e = NULL, r = NULL;
		id p = ((id (*)(id, SEL, id, uint64_t, id *, id *))objc_msgSend)(self, f, d, opts, &r, &e);
		if (!p) note(1, e ? "asynchronous pipeline creation failed" : "asynchronous pipeline creation failed without an error");
		if (nargs == 2) ((void (^)(id, id))h)(p, e); else ((void (^)(id, id, id))h)(p, r, e);
		if (p) ((void (*)(id, SEL))objc_msgSend)(p, rel);
		((void (*)(id, SEL))objc_msgSend)(h, rel); if (d) ((void (*)(id, SEL))objc_msgSend)(d, rel); ((void (*)(id, SEL))objc_msgSend)(self, rel);
		objc_autoreleasePoolPop(pool);
	});
}
#define RENDER_FORM "newRenderPipelineStateWithDescriptor:options:reflection:error:"
#define COMPUTE_FORM "newComputePipelineStateWithDescriptor:options:reflection:error:"
static void m2w_render_async(id self, SEL c, id d, id h) { (void)c; async_pso(self, RENDER_FORM, d, 0, h, 2); }
static void m2w_render_async_opts(id self, SEL c, id d, uint64_t o, id h) { (void)c; async_pso(self, RENDER_FORM, d, o, h, 3); }
static void m2w_compute_async_opts(id self, SEL c, id d, uint64_t o, id h) { (void)c; async_pso(self, COMPUTE_FORM, d, o, h, 3); }
static void add_catch_all(const char *name) {
	Class c = objc_getClass(name);
	if (!c) return;
	class_addMethod(c, sel_registerName("methodSignatureForSelector:"), (IMP)m2w_sig_for, "@24@0:8:16");
	class_addMethod(c, sel_registerName("forwardInvocation:"), (IMP)m2w_forward, "v24@0:8@16");
}
/* MTLFeatureSet: macOS GPUFamily1 v1-v4 and GPUFamily2 v1, as the families; not 10002 (read-write texture tier 2), no iOS or tvOS
 * set (XnuCpuMetal says YES to each number) */
static BOOL m2w_supports_feature_set(id self, SEL cmd, uint64_t f) { (void)self; (void)cmd; return f == 10000 || f == 10001 || (f >= 10003 && f <= 10005); }
static void answer(Class c, const char *sel, uint64_t v) {
	Method m = class_getInstanceMethod(c, sel_registerName(sel));
	class_replaceMethod(c, sel_registerName(sel), imp_implementationWithBlock((id)^uint64_t(id self) { (void)self; return v; }), m ? method_getTypeEncoding(m) : "B16@0:8");
}
/*
 * What no query offers (docs/shader-translation.md, "not expressible"): the objects of it are nil with an error, and a handler is
 * called with one. Left to Metal's base class and the catch-all, some came back as objects that do nothing, some raised, and
 * handlers were never called.
 */
static id m2w_error(const char *what) {
	Class sc = objc_getClass("NSString"), ec = objc_getClass("NSError"), dc = objc_getClass("NSDictionary");
	if (!sc || !ec || !dc) return nil;
	SEL str = sel_registerName("stringWithUTF8String:");
	id text = ((id (*)(id, SEL, const char *))objc_msgSend)((id)sc, str, what), key = ((id (*)(id, SEL, const char *))objc_msgSend)((id)sc, str, "NSLocalizedDescription"), dom = ((id (*)(id, SEL, const char *))objc_msgSend)((id)sc, str, "XNUWasmGPU");
	id info = ((id (*)(id, SEL, id, id))objc_msgSend)((id)dc, sel_registerName("dictionaryWithObject:forKey:"), text, key);
	return ((id (*)(id, SEL, id, long, id))objc_msgSend)((id)ec, sel_registerName("errorWithDomain:code:userInfo:"), dom, 1L, info);
}
#define REFUSED "this device does not have it (WebGPU cannot express it)"
static void m2w_unoffered(SEL cmd) { char m[128]; snprintf(m, sizeof m, "not offered: %s", sel_getName(cmd)); note(1, m); }
static id m2w_nil(id self, SEL cmd) { (void)self; m2w_unoffered(cmd); return nil; }
static id m2w_nil_e2(id self, SEL cmd, id a, id *e) { (void)self; (void)a; m2w_unoffered(cmd); if (e) *e = m2w_error(REFUSED); return nil; }
static id m2w_nil_e3(id self, SEL cmd, id a, uint64_t o, id *e) { (void)self; (void)a; (void)o; m2w_unoffered(cmd); if (e) *e = m2w_error(REFUSED); return nil; }
static id m2w_nil_e4(id self, SEL cmd, id a, uint64_t o, id *r, id *e) { (void)self; (void)a; (void)o; if (r) *r = nil; m2w_unoffered(cmd); if (e) *e = m2w_error(REFUSED); return nil; }
static void refuse_handler(id h, int nargs) {
	if (!h) return;
	id c = ((id (*)(id, SEL))objc_msgSend)(h, sel_registerName("copy"));
	dispatch_async(dispatch_get_global_queue(0, 0), ^{
		void *pool = objc_autoreleasePoolPush(); id e = m2w_error(REFUSED);
		if (nargs == 2) ((void (^)(id, id))c)(nil, e); else ((void (^)(id, id, id))c)(nil, nil, e);
		((void (*)(id, SEL))objc_msgSend)(c, sel_registerName("release")); objc_autoreleasePoolPop(pool);
	});
}
static void m2w_handler2(id self, SEL cmd, id d, id h) { (void)self; (void)d; m2w_unoffered(cmd); refuse_handler(h, 2); }
static void m2w_handler3(id self, SEL cmd, id d, uint64_t o, id h) { (void)self; (void)d; (void)o; m2w_unoffered(cmd); refuse_handler(h, 3); }
static struct m2w_three { uint64_t a, b, c; } m2w_sizes(id self, SEL cmd, id d) { (void)self; (void)cmd; (void)d; return (struct m2w_three){0, 0, 0}; }
static struct m2w_two { uint64_t a, b; } m2w_size_align(id self, SEL cmd, uint64_t d) { (void)self; (void)cmd; (void)d; return (struct m2w_two){0, 0}; }
static uint64_t m2w_zero(id self, SEL cmd, uint64_t a) { (void)self; (void)cmd; (void)a; return 0; }
static id (*g_heap)(id, SEL, id);
static id m2w_heap(id self, SEL cmd, id d) {   /* MTLHeapTypeSparse */
	if (d && ((uint64_t (*)(id, SEL))objc_msgSend)(d, sel_registerName("type")) == 2) { m2w_unoffered(cmd); return nil; }
	return g_heap ? g_heap(self, cmd, d) : nil;
}
/*
 * Visible function tables: memory the shader reads (a word of its size, then a word a function: 1 + its place among the linked functions of
 * its stage, 0 for none; AirWgsl's passes::tables), so binding one is binding a buffer. Classes of our own: the plugin has none.
 */
typedef struct FnTable { void *isa; Buf *b; uint64_t n; id device, label; } FnTable;
typedef struct FnHandle { void *isa; uint64_t place, type; id fn; } FnHandle;
extern id objc_retain(id); extern void objc_release(id);
static void *handle_of(id o) { Ivar iv = o ? class_getInstanceVariable(object_getClass(o), "_handle") : NULL; return iv ? *(void **)((char *)o + ivar_getOffset(iv)) : NULL; }
static id super_dealloc(id self, Class c) { struct objc_super s = { self, class_getSuperclass(c) }; ((void (*)(struct objc_super *, SEL))objc_msgSendSuper)(&s, sel_registerName("dealloc")); return nil; }
static Class g_table, g_fnhandle;
static void table_dealloc(id self, SEL cmd) { (void)cmd; FnTable *t = (FnTable *)self; xm2v_buffer_release(t->b); objc_release(t->device); objc_release(t->label); super_dealloc(self, g_table); }
static void table_set(id self, SEL cmd, id h, uint64_t i) {
	(void)cmd; FnTable *t = (FnTable *)self;
	if (!t->b || i >= t->n) return;
	((uint32_t *)(void *)t->b->ptr)[1 + i] = h && object_getClass(h) == g_fnhandle ? (uint32_t)((FnHandle *)h)->place : 0;
}
static void table_set_range(id self, SEL cmd, const id *h, uint64_t at, uint64_t n) { for (uint64_t i = 0; i < n; i++) table_set(self, cmd, h ? h[i] : nil, at + i); }
static uint64_t table_id(id self, SEL cmd) { (void)cmd; return xm2v_buffer_gpu_address(((FnTable *)self)->b); }
static uint64_t table_size(id self, SEL cmd) { (void)cmd; return xm2v_buffer_length(((FnTable *)self)->b); }
static id table_device(id self, SEL cmd) { (void)cmd; return ((FnTable *)self)->device; }
static id table_label(id self, SEL cmd) { (void)cmd; return ((FnTable *)self)->label; }
static void table_set_label(id self, SEL cmd, id l) { (void)cmd; FnTable *t = (FnTable *)self; id c = l ? ((id (*)(id, SEL))objc_msgSend)(l, sel_registerName("copy")) : nil; objc_release(t->label); t->label = c; }
static void fnhandle_dealloc(id self, SEL cmd) { (void)cmd; objc_release(((FnHandle *)self)->fn); super_dealloc(self, g_fnhandle); }
static id fnhandle_name(id self, SEL cmd) { return ((id (*)(id, SEL))objc_msgSend)(((FnHandle *)self)->fn, cmd); }
static uint64_t fnhandle_type(id self, SEL cmd) { (void)cmd; return ((FnHandle *)self)->type; }
static id pso_handle(id self, uint64_t stage, id fn) {
	Obj *o = handle_of(self); Fn *f = handle_of(fn); uint32_t place = 0;
	if (!o || !f) return nil;
	for (uint32_t i = 0; i < o->nlinked; i++) if (o->linked[i].stage == stage) { place++; if (o->linked[i].fn == f->id) { FnHandle *h = (FnHandle *)class_createInstance(g_fnhandle, 0); h->place = place; h->type = 5; h->fn = objc_retain(fn); return ((id (*)(id, SEL))objc_msgSend)((id)h, sel_registerName("autorelease")); } }
	return nil;
}
static id pso_table(id self, id desc) {
	uint64_t n = desc ? ((uint64_t (*)(id, SEL))objc_msgSend)(desc, sel_registerName("functionCount")) : 0;
	if (!n || n > 65536) return nil;
	Buf *b = xm2v_buffer_new(NULL, 4 * (n + 1), 0, NULL);
	if (!b) return nil;
	*(uint32_t *)(void *)b->ptr = (uint32_t)n;
	FnTable *t = (FnTable *)class_createInstance(g_table, 0); t->b = b; t->n = n;
	t->device = objc_retain(((id (*)(id, SEL))objc_msgSend)(self, sel_registerName("device")));
	return (id)t;
}
static id c_handle(id self, SEL cmd, id f) { (void)cmd; return pso_handle(self, 3, f); }
static id c_table(id self, SEL cmd, id d) { (void)cmd; return pso_table(self, d); }
/* MTLRenderStages vertex 1, fragment 2: MTLFunctionType's numbers */
static id r_handle(id self, SEL cmd, id f, uint64_t stage) { (void)cmd; return pso_handle(self, stage, f); }
static id r_table(id self, SEL cmd, id d, uint64_t stage) { (void)cmd; (void)stage; return pso_table(self, d); }
static Buf *table_buf(id self, id t) {   /* (kept until the command buffer is done, as the plugin keeps resources) */
	if (!t || object_getClass(t) != g_table) return NULL;
	Ivar iv = class_getInstanceVariable(object_getClass(self), "_cmdBuf"); id cb = iv ? object_getIvar(self, iv) : nil;
	if (cb) ((void (*)(id, SEL, id))objc_msgSend)(cb, sel_registerName("retainResource:"), t);
	return ((FnTable *)t)->b;
}
struct Enc;
EXPORT bool xm2v_compute_encoder_set_buffer(struct Enc *e, Buf *b, uint64_t o, uint32_t i);
EXPORT bool xm2v_render_encoder_set_vertex_buffer(struct Enc *e, Buf *b, uint64_t o, uint32_t i);
EXPORT bool xm2v_render_encoder_set_fragment_buffer(struct Enc *e, Buf *b, uint64_t o, uint32_t i);
static void ce_table(id self, SEL cmd, id t, uint64_t i) { (void)cmd; xm2v_compute_encoder_set_buffer(handle_of(self), table_buf(self, t), 0, (uint32_t)i); }
static void ce_tables(id self, SEL cmd, const id *t, uint64_t at, uint64_t n) { for (uint64_t i = 0; i < n; i++) ce_table(self, cmd, t[i], at + i); }
static void re_vtable(id self, SEL cmd, id t, uint64_t i) { (void)cmd; xm2v_render_encoder_set_vertex_buffer(handle_of(self), table_buf(self, t), 0, (uint32_t)i); }
static void re_vtables(id self, SEL cmd, const id *t, uint64_t at, uint64_t n) { for (uint64_t i = 0; i < n; i++) re_vtable(self, cmd, t[i], at + i); }
static void re_ftable(id self, SEL cmd, id t, uint64_t i) { (void)cmd; xm2v_render_encoder_set_fragment_buffer(handle_of(self), table_buf(self, t), 0, (uint32_t)i); }
static void re_ftables(id self, SEL cmd, const id *t, uint64_t at, uint64_t n) { for (uint64_t i = 0; i < n; i++) re_ftable(self, cmd, t[i], at + i); }
static void ae_table(id self, SEL cmd, id t, uint64_t i) { (void)cmd; xm2v_argument_encoder_set_buffer(handle_of(self), t && object_getClass(t) == g_table ? ((FnTable *)t)->b : NULL, 0, (uint32_t)i); }
static void ae_tables(id self, SEL cmd, const id *t, uint64_t at, uint64_t n) { for (uint64_t i = 0; i < n; i++) ae_table(self, cmd, t[i], at + i); }
static void add_catch_all(const char *name);
static Class plain_class(const char *name, const char *proto, size_t size) {
	Class c = objc_allocateClassPair(objc_getClass("NSObject"), name, 0);
	if (!c) return objc_getClass(name);
	for (size_t at = sizeof(void *), k = 0; at < size; at += 8, k++) { char iv[8]; snprintf(iv, sizeof iv, "w%zu", k); class_addIvar(c, iv, 8, 3, "Q"); }
	Protocol *p = objc_getProtocol(proto); if (p) class_addProtocol(c, p);
	return c;
}
static void add_function_tables(void) {
	if (!g_table) {
		g_table = plain_class("M2WFunctionTable", "MTLVisibleFunctionTable", sizeof(FnTable)); g_fnhandle = plain_class("M2WFunctionHandle", "MTLFunctionHandle", sizeof(FnHandle));
		static const struct { bool handle; const char *sel; IMP imp; const char *types; } m[] = {
			{ 0, "dealloc", (IMP)table_dealloc, "v16@0:8" }, { 0, "setFunction:atIndex:", (IMP)table_set, "v32@0:8@16Q24" }, { 0, "setFunctions:withRange:", (IMP)table_set_range, "v40@0:8^@16{_NSRange=QQ}24" },
			{ 0, "gpuResourceID", (IMP)table_id, "{MTLResourceID=Q}16@0:8" }, { 0, "allocatedSize", (IMP)table_size, "Q16@0:8" }, { 0, "device", (IMP)table_device, "@16@0:8" },
			{ 0, "label", (IMP)table_label, "@16@0:8" }, { 0, "setLabel:", (IMP)table_set_label, "v24@0:8@16" },
			{ 1, "dealloc", (IMP)fnhandle_dealloc, "v16@0:8" }, { 1, "name", (IMP)fnhandle_name, "@16@0:8" }, { 1, "device", (IMP)fnhandle_name, "@16@0:8" }, { 1, "functionType", (IMP)fnhandle_type, "Q16@0:8" },
		};
		for (size_t i = 0; i < sizeof m / sizeof m[0]; i++) class_addMethod(m[i].handle ? g_fnhandle : g_table, sel_registerName(m[i].sel), m[i].imp, m[i].types);
		if (g_table) objc_registerClassPair(g_table);
		if (g_fnhandle) objc_registerClassPair(g_fnhandle);
		add_catch_all("M2WFunctionTable"); add_catch_all("M2WFunctionHandle");
	}
	static const struct { const char *cls, *sel; IMP imp; const char *types; } m[] = {
		{ "XcmComputePipeline", "functionHandleWithFunction:", (IMP)c_handle, "@24@0:8@16" }, { "XcmComputePipeline", "newVisibleFunctionTableWithDescriptor:", (IMP)c_table, "@24@0:8@16" },
		{ "XcmRenderPipeline", "functionHandleWithFunction:stage:", (IMP)r_handle, "@32@0:8@16Q24" }, { "XcmRenderPipeline", "newVisibleFunctionTableWithDescriptor:stage:", (IMP)r_table, "@32@0:8@16Q24" },
		{ "XcmComputeEncoder", "setVisibleFunctionTable:atBufferIndex:", (IMP)ce_table, "v32@0:8@16Q24" }, { "XcmComputeEncoder", "setVisibleFunctionTables:withBufferRange:", (IMP)ce_tables, "v40@0:8^@16{_NSRange=QQ}24" },
		{ "XcmRenderEncoder", "setVertexVisibleFunctionTable:atBufferIndex:", (IMP)re_vtable, "v32@0:8@16Q24" }, { "XcmRenderEncoder", "setVertexVisibleFunctionTables:withBufferRange:", (IMP)re_vtables, "v40@0:8^@16{_NSRange=QQ}24" },
		{ "XcmRenderEncoder", "setFragmentVisibleFunctionTable:atBufferIndex:", (IMP)re_ftable, "v32@0:8@16Q24" }, { "XcmRenderEncoder", "setFragmentVisibleFunctionTables:withBufferRange:", (IMP)re_ftables, "v40@0:8^@16{_NSRange=QQ}24" },
		{ "XcmArgumentEncoder", "setVisibleFunctionTable:atIndex:", (IMP)ae_table, "v32@0:8@16Q24" }, { "XcmArgumentEncoder", "setVisibleFunctionTables:withRange:", (IMP)ae_tables, "v40@0:8^@16{_NSRange=QQ}24" },
	};
	for (size_t i = 0; i < sizeof m / sizeof m[0]; i++) { Class c = objc_getClass(m[i].cls); if (c) class_replaceMethod(c, sel_registerName(m[i].sel), m[i].imp, m[i].types); }
}
static void refuse_unoffered(Class dc) {
	static const struct { const char *sel; IMP imp; const char *types; } m[] = {
		{ "newAccelerationStructureWithSize:", (IMP)m2w_nil, "@24@0:8Q16" }, { "newAccelerationStructureWithDescriptor:", (IMP)m2w_nil, "@24@0:8@16" },
		{ "newAccelerationStructureWithSize:withDescriptor:", (IMP)m2w_nil, "@32@0:8Q16@24" }, { "newAccelerationStructureWithSize:resourceIndex:", (IMP)m2w_nil, "@32@0:8Q16Q24" },
		{ "newAccelerationStructureWithBuffer:offset:", (IMP)m2w_nil, "@32@0:8@16Q24" }, { "newAccelerationStructureWithBuffer:offset:resourceIndex:", (IMP)m2w_nil, "@40@0:8@16Q24Q32" },
		{ "accelerationStructureSizesWithDescriptor:", (IMP)m2w_sizes, "{?=QQQ}24@0:8@16" },
		{ "heapAccelerationStructureSizeAndAlignWithSize:", (IMP)m2w_size_align, "{?=QQ}24@0:8Q16" }, { "heapAccelerationStructureSizeAndAlignWithDescriptor:", (IMP)m2w_size_align, "{?=QQ}24@0:8@16" },
		{ "newRenderPipelineStateWithMeshDescriptor:error:", (IMP)m2w_nil_e2, "@32@0:8@16^@24" }, { "newRenderPipelineStateWithMeshDescriptor:options:reflection:error:", (IMP)m2w_nil_e4, "@48@0:8@16Q24^@32^@40" },
		{ "newRenderPipelineStateWithMeshDescriptor:completionHandler:", (IMP)m2w_handler2, "v32@0:8@16@?24" }, { "newRenderPipelineStateWithMeshDescriptor:options:completionHandler:", (IMP)m2w_handler3, "v40@0:8@16Q24@?32" },
		{ "newRenderPipelineStateWithTileDescriptor:error:", (IMP)m2w_nil_e2, "@32@0:8@16^@24" }, { "newRenderPipelineStateWithTileDescriptor:options:reflection:error:", (IMP)m2w_nil_e4, "@48@0:8@16Q24^@32^@40" },
		{ "newRenderPipelineStateWithTileDescriptor:completionHandler:", (IMP)m2w_handler2, "v32@0:8@16@?24" }, { "newRenderPipelineStateWithTileDescriptor:options:completionHandler:", (IMP)m2w_handler3, "v40@0:8@16Q24@?32" },
		{ "newCounterSampleBufferWithDescriptor:error:", (IMP)m2w_nil_e2, "@32@0:8@16^@24" }, { "newResidencySetWithDescriptor:error:", (IMP)m2w_nil_e2, "@32@0:8@16^@24" },
		{ "newIOCommandQueueWithDescriptor:error:", (IMP)m2w_nil_e2, "@32@0:8@16^@24" }, { "newIOHandleWithURL:error:", (IMP)m2w_nil_e2, "@32@0:8@16^@24" }, { "newIOFileHandleWithURL:error:", (IMP)m2w_nil_e2, "@32@0:8@16^@24" },
		{ "newIOHandleWithURL:compressionMethod:error:", (IMP)m2w_nil_e3, "@40@0:8@16q24^@32" }, { "newIOFileHandleWithURL:compressionMethod:error:", (IMP)m2w_nil_e3, "@40@0:8@16q24^@32" },
		{ "newRasterizationRateMapWithDescriptor:", (IMP)m2w_nil, "@24@0:8@16" },
		{ "supportsCounterSampling:", (IMP)m2w_zero, "B24@0:8Q16" }, { "supportsRasterizationRateMapWithLayerCount:", (IMP)m2w_zero, "B24@0:8Q16" },
		{ "sparseTileSizeInBytes", (IMP)m2w_zero, "Q16@0:8" }, { "sparseTileSizeInBytesForSparsePageSize:", (IMP)m2w_zero, "Q24@0:8q16" },
	};
	for (size_t i = 0; i < sizeof m / sizeof m[0]; i++) class_replaceMethod(dc, sel_registerName(m[i].sel), m[i].imp, m[i].types);
	SEL h = sel_registerName("newHeapWithDescriptor:"); Method old = class_getInstanceMethod(dc, h);
	if (old) { g_heap = (id (*)(id, SEL, id))method_getImplementation(old); class_replaceMethod(dc, h, (IMP)m2w_heap, "@24@0:8@16"); }
}
static void add_device_methods(void) {
	static bool done;
	if (done) return;
	dlopen("/System/Library/Frameworks/IOSurface.framework/IOSurface", RTLD_NOW);
	Class dc = objc_getClass("XcmBackendDevice");
	if (!dc) return;
	class_addMethod(dc, sel_registerName("newSharedEventWithMachPort:"), (IMP)m2w_new_shared_event_with_port, "@20@0:8I16");
	class_addMethod(dc, sel_registerName("newComputePipelineStateWithDescriptor:error:"), (IMP)m2w_compute_pso_desc, "@32@0:8@16^@24");
	class_addMethod(dc, sel_registerName("newRenderPipelineStateWithDescriptor:completionHandler:"), (IMP)m2w_render_async, "v32@0:8@16@?24");
	class_addMethod(dc, sel_registerName("newRenderPipelineStateWithDescriptor:options:completionHandler:"), (IMP)m2w_render_async_opts, "v40@0:8@16Q24@?32");
	class_addMethod(dc, sel_registerName("newComputePipelineStateWithDescriptor:options:completionHandler:"), (IMP)m2w_compute_async_opts, "v40@0:8@16Q24@?32");
	class_replaceMethod(dc, sel_registerName("newArgumentEncoderWithArguments:"), (IMP)m2w_new_argument_encoder, "@24@0:8@16");
	class_replaceMethod(dc, sel_registerName("supportsFamily:"), (IMP)m2w_supports_family, "B24@0:8q16");
	class_replaceMethod(dc, sel_registerName("supportsFeatureSet:"), (IMP)m2w_supports_feature_set, "B24@0:8Q16");
	refuse_unoffered(dc);
	add_function_tables();
#define C(sel, value, probes) answer(dc, #sel, value);
	M2W_CAPS(C)
#undef C
	Class sc = objc_getClass("XcmSharedEvent");
	if (sc) class_addMethod(sc, sel_registerName("eventPort"), (IMP)m2w_shared_event_port, "I16@0:8");
	static const char *classes[] = { "XcmBackendDevice", "XcmObject", "XcmCommandBuffer", "XcmComputeEncoder", "XcmRenderEncoder",
		"XcmBlitEncoder", "XcmTexture", "XcmBuffer", "XcmLibrary", "XcmFunction", "XcmQueue", "XcmSharedEvent", "XcmEvent",
		"XcmRenderPipeline", "XcmComputePipeline", "XcmSampler", "XcmDepthStencil", "XcmHeap", "XcmFence", "XcmArgumentEncoder" };
	for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++) add_catch_all(classes[i]);
	done = true;
}
EXPORT bool xm2v_shared_event_notify(const struct SharedEv *e, uint64_t v, NotifyFn fn, void *ctx) {
	if (!e) return false;
	struct SharedEv *m = (struct SharedEv *)e;
	pthread_mutex_lock(&m->m);
	if (m->value >= v) { pthread_mutex_unlock(&m->m); fn(ctx, m->value); return true; }
	m->fn = fn; m->ctx = ctx; m->notify_at = v;
	pthread_mutex_unlock(&m->m);
	return true;
}
EXPORT void *xm2v_shared_event_new_handle(const struct SharedEv *e) { (void)e; return calloc(1, 16); }
EXPORT void xm2v_shared_event_handle_release(void *h) { free(h); }
EXPORT void *xm2v_fence_new(Dev *d) { (void)d; return calloc(1, 8); }
EXPORT void xm2v_fence_release(void *f) { free(f); }

/* ---- encoders: commands appended to their command buffer ---- */
typedef struct Enc { CB *cb; } Enc;
static Enc *enc_new(CB *cb) { Enc *e = calloc(1, sizeof *e); e->cb = cb; return e; }
#define E(e, op, ...) do { if (!(e)) return false; CMD(&(e)->cb->v, op, __VA_ARGS__); return true; } while (0)
#define E0(e, op) do { if (!(e)) return false; size_t _at = cmd_begin(&(e)->cb->v, op); cmd_end(&(e)->cb->v, _at); return true; } while (0)
static bool enc_bytes(Enc *e, uint32_t op, uint64_t stage, uint32_t index, const void *bytes, size_t len) {
	if (!e) return false;
	Vec *v = &e->cb->v; size_t at = cmd_begin(v, op); put(v, stage); put(v, index); putbytes(v, bytes, len); cmd_end(v, at);
	return true;
}

/* compute */
EXPORT Enc *xm2v_compute_encoder_new(CB *cb) { if (!cb) return NULL; Enc *e = enc_new(cb); size_t at = cmd_begin(&cb->v, M2W_COMPUTE_BEGIN); cmd_end(&cb->v, at); return e; }
EXPORT bool xm2v_compute_encoder_set_pipeline(Enc *e, Obj *p) { E(e, M2W_SET_COMPUTE_PIPELINE, p ? p->id : 0); }
EXPORT bool xm2v_compute_encoder_set_buffer(Enc *e, Buf *b, uint64_t o, uint32_t i) { if (e) shadow_use(&e->cb->shadows, b); E(e, M2W_SET_BUFFER, M2W_STAGE_KERNEL, i, b ? b->id : 0, o); }
EXPORT bool xm2v_compute_encoder_set_bytes(Enc *e, const void *b, size_t n, uint32_t i) { return enc_bytes(e, M2W_SET_BYTES, M2W_STAGE_KERNEL, i, b, n); }
EXPORT bool xm2v_compute_encoder_set_texture(Enc *e, Tex *t, uint32_t i) { E(e, M2W_SET_TEXTURE, M2W_STAGE_KERNEL, i, t ? t->id : 0); }
EXPORT bool xm2v_compute_encoder_set_sampler(Enc *e, Obj *s, uint32_t i) { E(e, M2W_SET_SAMPLER, M2W_STAGE_KERNEL, i, s ? s->id : 0); }
EXPORT bool xm2v_compute_encoder_set_threadgroup_memory_length(Enc *e, uint32_t n, uint32_t i) { E(e, M2W_SET_THREADGROUP_MEMORY, i, n); }
EXPORT bool xm2v_compute_encoder_use_buffer(Enc *e, Buf *b, uint64_t u) { (void)u; if (e) shadow_use(&e->cb->shadows, b); return true; }
EXPORT bool xm2v_compute_encoder_use_texture(Enc *e, Tex *t, uint64_t u) { (void)e; (void)t; (void)u; return true; }
EXPORT bool xm2v_compute_encoder_dispatch_threadgroups(Enc *e, uint64_t gx, uint64_t gy, uint64_t gz, uint64_t tx, uint64_t ty, uint64_t tz) { E(e, M2W_DISPATCH_GROUPS, gx, gy, gz, tx, ty, tz); }
EXPORT bool xm2v_compute_encoder_dispatch_threads(Enc *e, uint64_t gx, uint64_t gy, uint64_t gz, uint64_t tx, uint64_t ty, uint64_t tz) { E(e, M2W_DISPATCH_THREADS, gx, gy, gz, tx, ty, tz); }
EXPORT bool xm2v_compute_encoder_update_fence(Enc *e, void *f) { (void)e; (void)f; return true; }
EXPORT bool xm2v_compute_encoder_wait_fence(Enc *e, void *f) { (void)e; (void)f; return true; }
EXPORT bool xm2v_compute_encoder_end(Enc *e) { if (!e) return false; size_t at = cmd_begin(&e->cb->v, M2W_COMPUTE_END); cmd_end(&e->cb->v, at); free(e); return true; }

/* render */
EXPORT Enc *xm2v_render_encoder_new(CB *cb, const PassDesc *d) {
	if (!cb || !d) return NULL;
	Enc *e = enc_new(cb);
	Vec *v = &cb->v; size_t at = cmd_begin(v, M2W_RENDER_BEGIN);
	put(v, d->color_attachment_count);
	for (uint32_t i = 0; i < d->color_attachment_count; i++) {
		const PassColor *c = &d->color_attachments[i];
		put(v, c->texture ? c->texture->id : 0); put(v, c->level); put(v, c->slice); put(v, c->load_action); put(v, c->store_action);
		putd(v, c->r); putd(v, c->g); putd(v, c->b); putd(v, c->a);
	}
	put(v, d->depth_texture ? d->depth_texture->id : 0); put(v, d->depth_load_action); put(v, d->depth_store_action); putd(v, d->clear_depth);
	put(v, d->stencil_texture ? d->stencil_texture->id : 0); put(v, d->stencil_load_action); put(v, d->stencil_store_action); put(v, d->clear_stencil);
	cmd_end(v, at);
	return e;
}
EXPORT bool xm2v_render_encoder_set_pipeline(Enc *e, Obj *p) { E(e, M2W_SET_RENDER_PIPELINE, p ? p->id : 0); }
EXPORT bool xm2v_render_encoder_set_depth_stencil(Enc *e, Obj *d) { E(e, M2W_SET_DEPTH_STENCIL, d ? d->id : 0); }
EXPORT bool xm2v_render_encoder_set_viewport(Enc *e, double x, double y, double w, double h, double zn, double zf) {
	if (!e) return false;
	Vec *v = &e->cb->v; size_t at = cmd_begin(v, M2W_SET_VIEWPORT); putd(v, x); putd(v, y); putd(v, w); putd(v, h); putd(v, zn); putd(v, zf); cmd_end(v, at);
	return true;
}
EXPORT bool xm2v_render_encoder_set_scissor(Enc *e, uint64_t x, uint64_t y, uint64_t w, uint64_t h) { E(e, M2W_SET_SCISSOR, x, y, w, h); }
EXPORT bool xm2v_render_encoder_set_cull_mode(Enc *e, uint64_t m) { E(e, M2W_SET_CULL, m); }
EXPORT bool xm2v_render_encoder_set_front_facing_winding(Enc *e, uint64_t w) { E(e, M2W_SET_WINDING, w); }
EXPORT bool xm2v_render_encoder_set_stencil_reference_values(Enc *e, uint32_t f, uint32_t b) { E(e, M2W_SET_STENCIL_REFERENCE, f, b); }
EXPORT bool xm2v_render_encoder_set_blend_color(Enc *e, float r, float g, float b, float a) {
	if (!e) return false;
	Vec *v = &e->cb->v; size_t at = cmd_begin(v, M2W_SET_BLEND_COLOR); putd(v, r); putd(v, g); putd(v, b); putd(v, a); cmd_end(v, at);
	return true;
}
EXPORT bool xm2v_render_encoder_set_vertex_buffer(Enc *e, Buf *b, uint64_t o, uint32_t i) { if (e) shadow_use(&e->cb->shadows, b); E(e, M2W_SET_BUFFER, M2W_STAGE_VERTEX, i, b ? b->id : 0, o); }
EXPORT bool xm2v_render_encoder_set_vertex_bytes(Enc *e, const void *b, size_t n, uint32_t i) { return enc_bytes(e, M2W_SET_BYTES, M2W_STAGE_VERTEX, i, b, n); }
EXPORT bool xm2v_render_encoder_set_vertex_texture(Enc *e, Tex *t, uint32_t i) { E(e, M2W_SET_TEXTURE, M2W_STAGE_VERTEX, i, t ? t->id : 0); }
EXPORT bool xm2v_render_encoder_set_vertex_sampler(Enc *e, Obj *s, uint32_t i) { E(e, M2W_SET_SAMPLER, M2W_STAGE_VERTEX, i, s ? s->id : 0); }
EXPORT bool xm2v_render_encoder_set_vertex_sampler_lod(Enc *e, Obj *s, float a, float b, uint32_t i) { (void)a; (void)b; return xm2v_render_encoder_set_vertex_sampler(e, s, i); }
EXPORT bool xm2v_render_encoder_set_fragment_buffer(Enc *e, Buf *b, uint64_t o, uint32_t i) { if (e) shadow_use(&e->cb->shadows, b); E(e, M2W_SET_BUFFER, M2W_STAGE_FRAGMENT, i, b ? b->id : 0, o); }
EXPORT bool xm2v_render_encoder_set_fragment_bytes(Enc *e, const void *b, size_t n, uint32_t i) { return enc_bytes(e, M2W_SET_BYTES, M2W_STAGE_FRAGMENT, i, b, n); }
EXPORT bool xm2v_render_encoder_set_fragment_texture(Enc *e, Tex *t, uint32_t i) { E(e, M2W_SET_TEXTURE, M2W_STAGE_FRAGMENT, i, t ? t->id : 0); }
EXPORT bool xm2v_render_encoder_set_fragment_sampler(Enc *e, Obj *s, uint32_t i) { E(e, M2W_SET_SAMPLER, M2W_STAGE_FRAGMENT, i, s ? s->id : 0); }
EXPORT bool xm2v_render_encoder_set_fragment_sampler_lod(Enc *e, Obj *s, float a, float b, uint32_t i) { (void)a; (void)b; return xm2v_render_encoder_set_fragment_sampler(e, s, i); }
EXPORT bool xm2v_render_encoder_use_buffer(Enc *e, Buf *b, uint64_t u, uint64_t s) { (void)u; (void)s; if (e) shadow_use(&e->cb->shadows, b); return true; }
EXPORT bool xm2v_render_encoder_use_texture(Enc *e, Tex *t, uint64_t u, uint64_t s) { (void)e; (void)t; (void)u; (void)s; return true; }
EXPORT bool xm2v_render_encoder_draw_primitives(Enc *e, uint64_t prim, uint64_t vs, uint64_t vc, uint64_t ic, uint64_t bi) { E(e, M2W_DRAW, prim, vs, vc, ic, bi); }
EXPORT bool xm2v_render_encoder_draw_indexed_primitives(Enc *e, uint64_t prim, uint64_t n, uint64_t it, Buf *ib, uint64_t io, uint64_t ic, int64_t bv, uint64_t bi) {
	if (e) shadow_use(&e->cb->shadows, ib);
	E(e, M2W_DRAW_INDEXED, prim, n, it, ib ? ib->id : 0, io, ic, (uint64_t)bv, bi);
}
EXPORT bool xm2v_render_encoder_update_fence(Enc *e, void *f, uint64_t s) { (void)e; (void)f; (void)s; return true; }
EXPORT bool xm2v_render_encoder_wait_fence(Enc *e, void *f, uint64_t s) { (void)e; (void)f; (void)s; return true; }
EXPORT bool xm2v_render_encoder_end(Enc *e) { if (!e) return false; size_t at = cmd_begin(&e->cb->v, M2W_RENDER_END); cmd_end(&e->cb->v, at); free(e); return true; }

/* blit */
EXPORT Enc *xm2v_blit_encoder_new(CB *cb) { return cb ? enc_new(cb) : NULL; }
EXPORT bool xm2v_blit_encoder_copy_buffer_to_buffer(Enc *e, Buf *s, uint64_t so, Buf *d, uint64_t dO, uint64_t n) { if (e) { shadow_use(&e->cb->shadows, s); shadow_use(&e->cb->shadows, d); } E(e, M2W_BLIT_B2B, s ? s->id : 0, so, d ? d->id : 0, dO, n); }
EXPORT bool xm2v_blit_encoder_copy_buffer_to_texture(Enc *e, Buf *s, uint64_t so, uint64_t bpr, uint64_t bpi, uint64_t w, uint64_t h, uint64_t d,
    Tex *t, uint64_t sl, uint64_t lv, uint64_t x, uint64_t y, uint64_t z) { if (e) shadow_use(&e->cb->shadows, s); E(e, M2W_BLIT_B2T, s ? s->id : 0, so, bpr, bpi, w, h, d, t ? t->id : 0, sl, lv, x, y, z); }
EXPORT bool xm2v_blit_encoder_copy_texture_to_buffer(Enc *e, Tex *t, uint64_t sl, uint64_t lv, uint64_t x, uint64_t y, uint64_t z,
    uint64_t w, uint64_t h, uint64_t d, Buf *b, uint64_t o, uint64_t bpr, uint64_t bpi) { if (e) shadow_use(&e->cb->shadows, b); E(e, M2W_BLIT_T2B, t ? t->id : 0, sl, lv, x, y, z, w, h, d, b ? b->id : 0, o, bpr, bpi); }
EXPORT bool xm2v_blit_encoder_copy_texture_to_texture(Enc *e, Tex *s, uint64_t ss, uint64_t sl, uint64_t sx, uint64_t sy, uint64_t sz,
    uint64_t w, uint64_t h, uint64_t d, Tex *t, uint64_t ds, uint64_t dl, uint64_t dx, uint64_t dy, uint64_t dz) {
	E(e, M2W_BLIT_T2T, s ? s->id : 0, ss, sl, sx, sy, sz, w, h, d, t ? t->id : 0, ds, dl, dx, dy, dz);
}
EXPORT bool xm2v_blit_encoder_fill_buffer(Enc *e, Buf *b, uint64_t o, uint64_t n, uint8_t v) { if (e) shadow_use(&e->cb->shadows, b); E(e, M2W_BLIT_FILL, b ? b->id : 0, o, n, v); }
EXPORT bool xm2v_blit_encoder_generate_mipmaps(Enc *e, Tex *t) { E(e, M2W_GENERATE_MIPMAPS, t ? t->id : 0); }
EXPORT bool xm2v_blit_encoder_synchronize_buffer(Enc *e, Buf *b) { (void)e; (void)b; return true; }
EXPORT bool xm2v_blit_encoder_synchronize_texture(Enc *e, Tex *t) { (void)e; (void)t; return true; }
EXPORT bool xm2v_blit_encoder_update_fence(Enc *e, void *f) { (void)e; (void)f; return true; }
EXPORT bool xm2v_blit_encoder_wait_fence(Enc *e, void *f) { (void)e; (void)f; return true; }
EXPORT bool xm2v_blit_encoder_end(Enc *e) { free(e); return true; }
