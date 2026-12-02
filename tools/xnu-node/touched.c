/*
 * Node addon (macOS) for snapshots: which 16 KiB pages of an ArrayBuffer has anybody touched since it was made?
 * A WebAssembly memory is anonymous memory: a page nobody touched is zero, and looking at it would make it resident (8 GiB of them
 * for a desktop's kernel). The host kernel knows: mach_vm_page_range_query's disposition is 0 for a page that does not exist yet,
 * and not for one that is in memory, compressed or swapped. touched(arrayBuffer) -> Uint8Array, 1 for each page that may hold anything;
 * null when the answer cannot be had (the caller then reads everything). Built by tools/xnu-node/touched.mjs.
 */
#include <node_api.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static napi_value
touched(napi_env env, napi_callback_info info)
{
	napi_value arg, out, buf;
	size_t argc = 1, len = 0;
	void *data = NULL;
	uint8_t *map;
	napi_get_null(env, &out);
	if (napi_get_cb_info(env, info, &argc, &arg, NULL, NULL) != napi_ok || argc < 1 ||
	    napi_get_arraybuffer_info(env, arg, &data, &len) != napi_ok || data == NULL || vm_page_size != 16384 || ((uintptr_t)data & 16383)) {
		return out;
	}
	size_t pages = (len + 16383) >> 14;
	enum { BATCH = 16384 };
	int *disp = malloc(BATCH * sizeof(int));
	napi_value null = out;
	if (disp == NULL || napi_create_arraybuffer(env, pages, (void **)&map, &buf) != napi_ok) {
		free(disp);
		return null;
	}
	for (size_t at = 0; at < pages;) {
		mach_vm_size_t n = pages - at < BATCH ? pages - at : BATCH, want = n;
		kern_return_t kr = mach_vm_page_range_query(mach_task_self(), (mach_vm_address_t)data + (at << 14), n << 14, (mach_vm_address_t)disp, &n);
		if (kr != KERN_SUCCESS || n != want) {
			free(disp);
			return null;
		}
		for (size_t i = 0; i < n; i++) {
			map[at + i] = disp[i] != 0;
		}
		at += n;
	}
	free(disp);
	napi_create_typedarray(env, napi_uint8_array, pages, buf, 0, &out);
	return out;
}

NAPI_MODULE_INIT()
{
	napi_value fn;
	napi_create_function(env, "touched", NAPI_AUTO_LENGTH, touched, NULL, &fn);
	napi_set_named_property(env, exports, "touched", fn);
	return exports;
}
