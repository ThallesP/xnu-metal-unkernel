/*
 * Transparent file compression (decmpfs) types 3 and 4, zlib: macOS stores
 * many system files this way (cp and ditto keep it), and the decompressors
 * live in AppleFSCompressionTypeZlib.kext (closed). Without them a read of
 * such a file fails ("tried to access a compressed file of unregistered type 3").
 *
 *   type 3: the compressed bytes follow the 16-byte header inside the
 *           com.apple.decmpfs xattr; a first byte with low nibble 0xF means
 *           the rest is stored uncompressed.
 *   type 4: the resource fork holds them: a resource-fork header (big-endian
 *           offset of the data section), then at data+4 a little-endian
 *           block table {count, {offset, size} x count} (offsets from data+4);
 *           each block inflates to 64 KiB (the last to the remainder); a
 *           block whose first byte is 0xFF is stored.
 * Read-only: nothing here compresses.
 */
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/vnode.h>
#include <sys/vnode_internal.h>
#include <sys/xattr.h>
#include <sys/uio.h>
#include <sys/decmpfs.h>
#include <kern/kalloc.h>
#include <libkern/zlib.h>
#include <kern/startup.h>

#define BLOCK 65536

/* libkern's zlib has no default allocator: a size header in front of each block */
static voidpf
z_alloc(__unused voidpf opaque, uInt items, uInt size)
{
	size_t n = (size_t)items * size + 16;
	uint8_t *p = kalloc_data(n, Z_WAITOK);
	if (p == NULL) {
		return NULL;
	}
	*(size_t *)p = n;
	return p + 16;
}

static void
z_free(__unused voidpf opaque, voidpf ptr)
{
	if (ptr) {
		uint8_t *p = (uint8_t *)ptr - 16;
		kfree_data(p, *(size_t *)p);
	}
}

/* inflate `in` (a zlib stream) into exactly `outlen` bytes of `out` */
static int
inflate_buf(const uint8_t *in, size_t inlen, uint8_t *out, size_t outlen)
{
	z_stream z;
	bzero(&z, sizeof(z));
	z.zalloc = z_alloc;
	z.zfree = z_free;
	if (inflateInit(&z) != Z_OK) {
		return EIO;
	}
	z.next_in = (Bytef *)(uintptr_t)in;
	z.avail_in = (uInt)inlen;
	z.next_out = out;
	z.avail_out = (uInt)outlen;
	int r = inflate(&z, Z_FINISH);
	size_t got = outlen - z.avail_out;
	inflateEnd(&z);
	if ((r != Z_STREAM_END && r != Z_OK && r != Z_BUF_ERROR) || got != outlen) {
		return EIO;
	}
	return 0;
}

/* a block: stored (0xFF / low nibble 0xF marker) or zlib */
static int
decode_block(const uint8_t *in, size_t inlen, uint8_t *out, size_t outlen, bool type3)
{
	if (inlen == 0) {
		return outlen == 0 ? 0 : EIO;
	}
	if (type3 ? ((in[0] & 0x0f) == 0x0f) : (in[0] == 0xff)) {
		if (inlen - 1 < outlen) {
			return EIO;
		}
		memcpy(out, in + 1, outlen);
		return 0;
	}
	return inflate_buf(in, inlen, out, outlen);
}

/* copy `len` bytes of `src` to the vector, starting `at` bytes into it */
static void
to_vec(int nvec, decmpfs_vector *vec, user_ssize_t at, const uint8_t *src, user_ssize_t len)
{
	for (int i = 0; i < nvec && len > 0; i++) {
		if (at >= vec[i].size) {
			at -= vec[i].size;
			continue;
		}
		user_ssize_t n = MIN(len, vec[i].size - at);
		memcpy((uint8_t *)vec[i].buf + at, src, n);
		src += n;
		len -= n;
		at = 0;
	}
}

/* clamp a fetch to the file's size */
static user_ssize_t
clamp(decmpfs_header *hdr, off_t offset, user_ssize_t size)
{
	uint64_t usize = hdr->uncompressed_size;
	if ((uint64_t)offset >= usize) {
		return 0;
	}
	return (user_ssize_t)MIN((uint64_t)size, usize - (uint64_t)offset);
}

#pragma mark type 3

static int
t3_validate(__unused vnode_t vp, __unused vfs_context_t ctx, decmpfs_header *hdr)
{
	return hdr->attr_size > sizeof(decmpfs_disk_header) ? 0 : EINVAL;
}

static int
t3_fetch(__unused vnode_t vp, __unused vfs_context_t ctx, decmpfs_header *hdr, off_t offset,
    user_ssize_t size, int nvec, decmpfs_vector *vec, uint64_t *bytes_read)
{
	size = clamp(hdr, offset, size);
	if (size == 0) {
		*bytes_read = 0;
		return 0;
	}
	size_t usize = (size_t)hdr->uncompressed_size;
	uint8_t *out = kalloc_data(usize ? usize : 1, Z_WAITOK);
	if (out == NULL) {
		return ENOMEM;
	}
	int err = decode_block(hdr->attr_bytes, hdr->attr_size - sizeof(decmpfs_disk_header), out, usize, true);
	if (err == 0) {
		to_vec(nvec, vec, 0, out + offset, size);
		*bytes_read = size;
	}
	kfree_data(out, usize ? usize : 1);
	return err;
}

#pragma mark type 4

static int
rsrc_read(vnode_t vp, vfs_context_t ctx, off_t off, void *buf, size_t len)
{
	uio_t uio = uio_create(1, off, UIO_SYSSPACE, UIO_READ);
	if (uio == NULL) {
		return ENOMEM;
	}
	uio_addiov(uio, CAST_USER_ADDR_T(buf), len);
	size_t got = len;
	int err = vn_getxattr(vp, XATTR_RESOURCEFORK_NAME, uio, &got, XATTR_NOSECURITY, ctx);
	if (err == 0 && uio_resid(uio) != 0) {
		err = EIO;
	}
	uio_free(uio);
	return err;
}

static int
t4_validate(__unused vnode_t vp, __unused vfs_context_t ctx, __unused decmpfs_header *hdr)
{
	return 0;
}

static int
t4_fetch(vnode_t vp, vfs_context_t ctx, decmpfs_header *hdr, off_t offset, user_ssize_t size,
    int nvec, decmpfs_vector *vec, uint64_t *bytes_read)
{
	int err;
	size = clamp(hdr, offset, size);
	*bytes_read = 0;
	if (size == 0) {
		return 0;
	}
	uint8_t be[4];
	if ((err = rsrc_read(vp, ctx, 0, be, 4))) {
		return err;
	}
	off_t table = (off_t)((uint32_t)be[0] << 24 | be[1] << 16 | be[2] << 8 | be[3]) + 4;
	uint32_t count;
	if ((err = rsrc_read(vp, ctx, table, &count, 4))) {
		return err;
	}
	uint64_t usize = hdr->uncompressed_size;
	if ((uint64_t)count != (usize + BLOCK - 1) / BLOCK) {
		return EIO;
	}
	uint8_t *out = kalloc_data(BLOCK, Z_WAITOK), *in = NULL;
	size_t incap = 0;
	if (out == NULL) {
		return ENOMEM;
	}
	user_ssize_t done = 0;
	for (uint64_t b = (uint64_t)offset / BLOCK; done < size; b++) {
		uint32_t ent[2];   /* offset (from the table), size */
		if ((err = rsrc_read(vp, ctx, table + 4 + (off_t)b * 8, ent, 8))) {
			break;
		}
		if (ent[1] > incap) {
			if (in) {
				kfree_data(in, incap);
			}
			incap = ent[1];
			in = kalloc_data(incap, Z_WAITOK);
			if (in == NULL) {
				incap = 0;
				err = ENOMEM;
				break;
			}
		}
		if ((err = rsrc_read(vp, ctx, table + ent[0], in, ent[1]))) {
			break;
		}
		size_t blen = (size_t)MIN((uint64_t)BLOCK, usize - b * BLOCK);
		if ((err = decode_block(in, ent[1], out, blen, false))) {
			break;
		}
		off_t from = (off_t)(offset + done) - (off_t)(b * BLOCK);
		user_ssize_t n = MIN(size - done, (user_ssize_t)blen - from);
		to_vec(nvec, vec, done, out + from, n);
		done += n;
	}
	if (in) {
		kfree_data(in, incap);
	}
	kfree_data(out, BLOCK);
	if (err == 0) {
		*bytes_read = done;
	}
	return err;
}

static const decmpfs_registration t3_reg = {
	.decmpfs_registration = DECMPFS_REGISTRATION_VERSION,
	.validate = t3_validate,
	.fetch = t3_fetch,
};
static const decmpfs_registration t4_reg = {
	.decmpfs_registration = DECMPFS_REGISTRATION_VERSION,
	.validate = t4_validate,
	.fetch = t4_fetch,
};

static void
wasm_decmpfs_register(void)
{
	int e3 = register_decmpfs_decompressor(3, &t3_reg);
	int e4 = register_decmpfs_decompressor(4, &t4_reg);
	printf("xnu-wasm: decmpfs zlib (types 3, 4) registered (%d, %d)\n", e3, e4);
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, wasm_decmpfs_register);
