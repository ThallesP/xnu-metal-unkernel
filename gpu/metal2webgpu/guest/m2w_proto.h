/* SPDX-License-Identifier: MIT
 * metal2webgpu wire protocol v1 (guest <-> host/gpu.mjs).
 *
 * Transport: one arena per process (XNUWasmGPU user client, memory type 0),
 * host-visible at a linear address the kernel reports. Header at offset 0;
 * the rest is the guest's heap (buffers, staging, command batches).
 * A command buffer's commit puts its batch in the arena and rings the
 * doorbell (selector kM2WSubmit: haddr, len, seq); the host replays batches
 * in order and stores seq in done_seq when the batch's work, its readbacks
 * included, is complete.
 *
 * A batch is a sequence of commands: u32 op, u32 len (bytes, header included,
 * a multiple of 8), then u64 fields (f64/f32 as their bits, strings as a u64
 * length then bytes padded to 8). Object ids are the guest's (nonzero u32).
 * Addresses ("haddr") are host linear addresses.
 */
#ifndef M2W_PROTO_H
#define M2W_PROTO_H
#include <stdint.h>

#define M2W_MAGIC   0x4757324du   /* 'M2WG' */
#define M2W_VERSION 1u

struct m2w_header {
	uint32_t magic, version;
	volatile uint64_t submit_seq;   /* guest: last batch rung */
	volatile uint64_t done_seq;     /* host: last batch completed */
	volatile uint64_t errors;       /* host: errors so far */
	uint64_t arena_haddr;           /* kernel: the arena's host address */
	uint64_t arena_size;
	uint64_t reserved[2];
	char last_error[448];           /* host: the last error, NUL-terminated */
};
#define M2W_HEADER_SIZE 4096u

/* user client selectors (XNUWasmGPU.cpp) */
enum {
	kM2WInfo = 0,       /* out: arena haddr, arena size, info version */
	kM2WSubmit = 1,     /* in: haddr, len, seq */
	kM2WTranslate = 2,  /* in: user address, length; out: haddr if the range lies in a live IOSurface (info version 2), else 0 */
	kM2WGrow = 3,       /* (info version 3) in: bytes; out: memory type to map, haddr, size: a segment more of the arena, contiguous; may
	                       fail. The host is told (a submit with arena 0: kind 3 | arena haddr << 8) */
	kM2WRelease = 4,    /* (info version 3) in: memory type of a segment no batch that is not done uses */
};

enum m2w_op {
	M2W_BUFFER_NEW = 1,         /* id, size, haddr */
	M2W_OBJECT_FREE = 2,        /* id */
	M2W_TEXTURE_NEW = 3,        /* id, type, format, w, h, d, mips, samples, array, usage, backing haddr, bpr */
	M2W_TEXTURE_VIEW = 5,       /* id, parent, format, type, level0, levels, slice0, slices */
	M2W_TEXTURE_WRITE = 6,      /* id, x, y, z, w, h, d, level, slice, bpr, bpi, haddr */
	M2W_TEXTURE_READ = 7,       /* id, x, y, z, w, h, d, level, slice, bpr, bpi, haddr */
	M2W_SAMPLER_NEW = 8,        /* id, min, mag, mip, s, t, r, anisotropy, compare, lodmin f32, lodmax f32, normalized */
	M2W_LIBRARY_NEW = 9,        /* id, haddr, len, reply haddr, reply capacity */
	M2W_FUNCTION_NEW = 10,      /* id, library, name, nconst, nconst x {index, MTLDataType, name, value bytes},
	                                  the name it is linked as (MTLFunctionDescriptor specializedName) or empty */
	M2W_COMPUTE_PIPELINE_NEW = 11, /* id, function, nlinked, nlinked x {stage (MTLFunctionType), function} */
	M2W_RENDER_PIPELINE_NEW = 12,  /* id, vs, fs, ncolor, 8 x {format, blend, rgb op, alpha op, src rgb, dst rgb,
	                                  src alpha, dst alpha, mask}, depth format, stencil format, samples,
	                                  nattr, nattr x {index, format, offset, buffer}, nlayout, nlayout x
	                                  {index, stride, step, rate}, nlinked, nlinked x {stage (MTLFunctionType), function} */
	M2W_DEPTH_STENCIL_NEW = 13, /* id, compare, write, 2 (front, back) x {enabled, compare, fail, depth fail, pass, read mask, write mask} */
	M2W_NOTE = 15,              /* kind (0: this process, "pid name"; 1: a message for the host's log), text */
	M2W_LIBRARY_DATA = 14,      /* id, offset, total, haddr, len: a piece of a metallib too big for the arena
	                               (QuartzCore's is 160 MB); LIBRARY_NEW with haddr 0 then takes the pieces */
	M2W_FUNCTION_ARGUMENTS = 16, /* function, reply haddr, reply capacity: the layouts of its argument buffers (u32 words): number of
	                               tables, then each: buffer index (0xffffffff: one a pointer leads to), size, alignment, n, n x {id,
	                               count, kind (1 buffer, 2 texture, 3 sampler, 4 constant, 0 another), offset, stride, table of what
	                               it points to or 0}. A handle in an argument buffer is 8 bytes: a buffer's gpuAddress (its host
	                               address plus the offset), a texture's or sampler's object id (gpuResourceID); 0: none */

	M2W_RENDER_BEGIN = 20,      /* ncolor, ncolor x {texture, level, slice, load, store, r, g, b, a (f64)},
	                               depth texture, depth load, depth store, clear depth (f64), stencil texture, load, store, clear */
	M2W_SET_RENDER_PIPELINE = 21, /* id */
	M2W_SET_BUFFER = 22,        /* stage, index, buffer, offset */
	M2W_SET_BYTES = 23,         /* stage, index, bytes (as a string) */
	M2W_SET_TEXTURE = 24,       /* stage, index, texture */
	M2W_SET_SAMPLER = 25,       /* stage, index, sampler */
	M2W_SET_VIEWPORT = 26,      /* x, y, w, h, znear, zfar (f64) */
	M2W_SET_SCISSOR = 27,       /* x, y, w, h */
	M2W_DRAW = 28,              /* primitive, vertex start, vertex count, instances, base instance */
	M2W_DRAW_INDEXED = 29,      /* primitive, count, index type, buffer, offset, instances, base vertex, base instance */
	M2W_RENDER_END = 30,
	M2W_SET_CULL = 31,          /* mode */
	M2W_SET_WINDING = 32,       /* winding */
	M2W_SET_DEPTH_STENCIL = 33, /* id */
	M2W_SET_BLEND_COLOR = 34,   /* r, g, b, a (f64) */
	M2W_SET_STENCIL_REFERENCE = 35, /* front, back */

	M2W_COMPUTE_BEGIN = 40,
	M2W_SET_COMPUTE_PIPELINE = 41, /* id */
	M2W_DISPATCH_THREADS = 42,  /* gx, gy, gz, tx, ty, tz */
	M2W_DISPATCH_GROUPS = 43,   /* gx, gy, gz, tx, ty, tz */
	M2W_COMPUTE_END = 44,
	M2W_SET_THREADGROUP_MEMORY = 45, /* index, length */

	M2W_BLIT_FILL = 50,         /* buffer, offset, length, value */
	M2W_BLIT_B2B = 51,          /* src, src offset, dst, dst offset, size */
	M2W_BLIT_B2T = 52,          /* src, offset, bpr, bpi, w, h, d, dst, slice, level, x, y, z */
	M2W_BLIT_T2B = 53,          /* src, slice, level, x, y, z, w, h, d, dst, offset, bpr, bpi */
	M2W_BLIT_T2T = 54,          /* src, slice, level, x, y, z, w, h, d, dst, slice, level, x, y, z */
	M2W_GENERATE_MIPMAPS = 55,  /* texture */
};

/* stages of SET_* (Metal's argument tables) */
enum { M2W_STAGE_VERTEX = 0, M2W_STAGE_FRAGMENT = 1, M2W_STAGE_KERNEL = 2 };

/*
 * What the guest's MTLDevice answers to -[MTLDevice SELECTOR], and what is behind it: the one table. The guest library
 * installs these answers (add_device_methods); tests/gpu/caps.test.mjs translates the probes (functions of
 * tests/gpu/caps.metal) and requires: answered yes <=> every probe translates, and that the built plugin answers yes to
 * nothing that is not here. Frameworks choose shaders by these answers: a yes the translator refuses is a lost draw.
 * C(selector, answer, probes). No probe: not a matter of shaders. "~probe": translates, but is not offered.
 */
#define M2W_CAPS(C) \
	C(supportsFunctionPointers, 0, "~fnTable")                /* not seen in a boot; CoreImage chooses its 300 uber shaders by it */ \
	C(supportsFunctionPointersFromRender, 0, "~fnTableFragment") \
	C(supportsFunctionPointersFromMesh, 0, "") \
	C(supportsDynamicLibraries, 0, "") \
	C(supportsRenderDynamicLibraries, 0, "") \
	C(supportsRaytracing, 0, "rays") \
	C(supportsRaytracingFromRender, 0, "raysFragment") \
	C(supportsMeshShaders, 0, "") \
	C(supportsTileShaders, 0, "tile") \
	C(supportsImageBlocks, 0, "imageBlock") \
	C(supportsVertexAmplification, 0, "amplify") \
	C(supportsPlacementSparse, 0, "") \
	C(supportsSparseTextures, 0, "~sparse") \
	C(isPlacementHeapSupported, 0, "") \
	C(supportsPlacementHeaps, 0, "") \
	C(supportsShaderBarycentricCoordinates, 0, "bary") \
	C(areBarycentricCoordsSupported, 0, "bary") \
	C(supportsRasterOrderGroups, 0, "rog") \
	C(areRasterOrderGroupsSupported, 0, "rog") \
	C(supportsProgrammableBlending, 1, "fetch") \
	C(isFramebufferReadSupported, 1, "fetch") \
	C(readWriteTextureSupport, 0, "rwR32f rwR32u")        /* MTLReadWriteTextureTierNone */ \
	C(argumentBuffersSupport, 0, "~arg2")                  /* Tier1; what tier 2 adds translates with a limit (arrays of 128) */ \
	C(supportsTextureCubeArray, 0, "cubeArray") \
	C(supportsTexture2DMultisampleArray, 0, "msArray") \
	C(supportsTextureSwizzle, 0, "")                       /* the plugin drops the swizzle */ \
	C(supportsDepthClipMode, 0, "")                        /* the plugin drops the mode */ \
	C(maxViewportCount, 1, "")                             /* the plugin sets the first */ \
	C(supportsViewportAndScissorArray, 0, "viewport") \
	C(supportsLayeredRendering, 0, "layered") \
	C(supportsQueryTextureLOD, 0, "lodQuery") \
	C(supportsShaderMinLODClamp, 0, "minLod") \
	C(supportsNonUniformThreadgroupSize, 0, "nonUniform") \
	C(supportsAtomicFloat, 0, "atomicFloat") \
	C(supportsQuadGroup, 0, "~quadSum")                    /* where the host has subgroups of 32 */ \
	C(supportsQuadReduction, 0, "~quadSum") \
	C(supportsBfloat16Buffers, 0, "bfloats") \
	C(supportsInt64, 0, "~int64") \
	C(supportsBaseVertexInstanceDrawing, 1, "baseVertex") \
	C(supportsBCTextureCompression, 1, "")                 /* formats and filtering: tests/gpu/{formats,filter}.test.mjs */ \
	C(isBCTextureCompressionSupported, 1, "") \
	C(supports32BitFloatFiltering, 1, "") \
	C(isFloat32FilteringSupported, 1, "") \
	C(supports32BitMSAA, 0, "") \
	C(isMsaa32bSupported, 0, "") \
	C(isLargeMRTSupported, 1, "") \
	C(isFixedLinePointFillDepthGradientSupported, 1, "") \
	C(supportsSharedStorageTextures, 1, "") \
	C(supportsRenderToLinearTextures, 1, "") \
	C(supportsLinearTextureFromSharedBuffer, 1, "") \
	C(supportsNonPrivateDepthStencilTextures, 1, "") \
	C(supportsUnalignedVertexFetch, 1, "") \
	C(isBuiltIn, 1, "")

#endif
