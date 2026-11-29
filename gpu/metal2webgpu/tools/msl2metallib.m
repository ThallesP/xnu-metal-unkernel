// MSL source -> metallib (AIR), without Xcode: the system's MTLCompiler
// service, as Metal's own newLibraryWithSource uses it (request type 13:
// u64 source bytes, u64 option bytes, the source NUL-padded to 4, the options).
//   clang -fobjc-arc -framework Foundation -o msl2metallib msl2metallib.m
//   msl2metallib in.metal out.metallib [-std=metal3.1]
#import <Foundation/Foundation.h>
#include <dlfcn.h>
typedef void (^Reply)(int32_t status, const void *reply, size_t length, const char *message);
int main(int argc, char **argv) {
	@autoreleasepool {
		if (argc < 3) { fprintf(stderr, "usage: msl2metallib in.metal out.metallib [std]\n"); return 2; }
		void *lib = dlopen("/System/Library/PrivateFrameworks/MTLCompiler.framework/MTLCompiler", RTLD_NOW);
		if (!lib) { fprintf(stderr, "MTLCompiler: %s\n", dlerror()); return 1; }
		void *(*create)(const char *) = dlsym(lib, "MTLCodeGenServiceCreate");
		void (*build)(void *, void *, uint32_t, const void *, size_t, Reply) = dlsym(lib, "MTLCodeGenServiceBuildRequest");
		void *svc = create("msl2metallib");
		NSData *src = [NSData dataWithContentsOfFile:@(argv[1])];
		NSString *args = [NSString stringWithFormat:@"--driver-mode=metal -x metal %s", argc > 3 ? argv[3] : "-std=metal3.1"];
		uint64_t sb = (src.length + 1 + 3) & ~3ull, ob = strlen(args.UTF8String) + 1;
		NSMutableData *req = [NSMutableData dataWithLength:16 + sb + ob];
		uint8_t *r = req.mutableBytes;
		memcpy(r, &sb, 8); memcpy(r + 8, &ob, 8); memcpy(r + 16, src.bytes, src.length); memcpy(r + 16 + sb, args.UTF8String, ob);
		__block int rc = 1;
		build(svc, NULL, 13, req.bytes, req.length, ^(int32_t st, const void *rep, size_t len, const char *why) {
			uint32_t hdr = 0, warn = 0;
			if (rep && len >= 16) { memcpy(&hdr, (const uint8_t *)rep + 8, 4); memcpy(&warn, (const uint8_t *)rep + 12, 4); }
			if (st || !rep || len < 16) { fprintf(stderr, "compile failed: %s\n", why ? why : "?"); return; }
			if (warn) fprintf(stderr, "%.*s\n", (int)warn, (const char *)rep + hdr);
			[[NSData dataWithBytes:(const uint8_t *)rep + hdr + warn length:len - hdr - warn] writeToFile:@(argv[2]) atomically:YES];
			rc = 0;
		});
		return rc;
	}
}
