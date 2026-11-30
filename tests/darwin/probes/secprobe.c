/*
 * The code-signing checks SecurityAgent makes of its caller ("Unapproved
 * caller. SecurityAgent may only be invoked by Apple software."), step by step,
 * for a pid (default: itself) or a path: the kernel's csops answers, then
 * Security.framework's dynamic guest validity and its "anchor apple" checks.
 *   clang -arch arm64e -o secprobe secprobe.c -framework Security -framework CoreFoundation
 *   secprobe [pid|path]...
 */
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern int csops(pid_t, unsigned int, void *, size_t);

static void show(const char *what, OSStatus st) {
	CFStringRef s = SecCopyErrorMessageString(st, NULL);
	char buf[256] = "";
	if (s) { CFStringGetCString(s, buf, sizeof(buf), kCFStringEncodingUTF8); CFRelease(s); }
	printf("sec: %-34s %d %s\n", what, (int)st, buf);
}

static void checks(SecStaticCodeRef code, int dynamic) {
	SecRequirementRef apple = NULL, apple_generic = NULL, platform = NULL;
	SecRequirementCreateWithString(CFSTR("anchor apple"), kSecCSDefaultFlags, &apple);
	SecRequirementCreateWithString(CFSTR("anchor apple generic"), kSecCSDefaultFlags, &apple_generic);
	SecRequirementCreateWithString(CFSTR("platform 1"), kSecCSDefaultFlags, &platform);   /* not every OS knows it */
	if (dynamic) {
		SecCodeRef c = (SecCodeRef)code;
		show("dynamic validity", SecCodeCheckValidity(c, kSecCSDefaultFlags, NULL));
		show("dynamic anchor apple", SecCodeCheckValidity(c, kSecCSDefaultFlags, apple));
		show("dynamic anchor apple generic", SecCodeCheckValidity(c, kSecCSDefaultFlags, apple_generic));
		CFDictionaryRef info = NULL;
		OSStatus st = SecCodeCopySigningInformation(code, kSecCSDynamicInformation | kSecCSSigningInformation, &info);
		show("signing information", st);
		if (info) {
			CFNumberRef f = CFDictionaryGetValue(info, kSecCodeInfoStatus);
			uint32_t v = 0; if (f) CFNumberGetValue(f, kCFNumberSInt32Type, &v);
			CFStringRef id = CFDictionaryGetValue(info, kSecCodeInfoIdentifier);
			char ids[256] = "?"; if (id) CFStringGetCString(id, ids, sizeof(ids), kCFStringEncodingUTF8);
			CFNumberRef pl = CFDictionaryGetValue(info, CFSTR("platform-identifier"));
			int p = -1; if (pl) CFNumberGetValue(pl, kCFNumberIntType, &p);
			printf("sec: info status 0x%x identifier %s platform %d\n", v, ids, p);
			CFRelease(info);
		}
		SecStaticCodeRef st_code = NULL;
		st = SecCodeCopyStaticCode(c, kSecCSDefaultFlags, &st_code);
		show("copy static code", st);
		if (st_code) { checks(st_code, 0); CFRelease(st_code); }
	} else {
		show("static validity", SecStaticCodeCheckValidity(code, kSecCSDefaultFlags, NULL));
		show("static anchor apple", SecStaticCodeCheckValidity(code, kSecCSDefaultFlags, apple));
		show("static anchor apple generic", SecStaticCodeCheckValidity(code, kSecCSDefaultFlags, apple_generic));
		if (platform) show("static platform 1", SecStaticCodeCheckValidity(code, kSecCSDefaultFlags, platform));
	}
}

int main(int argc, char **argv) {
	for (int i = 1; i <= (argc > 1 ? argc - 1 : 1); i++) {
		const char *a = argc > 1 ? argv[i] : NULL;
		if (a && a[0] == '/') {
			printf("sec: == path %s\n", a);
			CFURLRef u = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)a, strlen(a), false);
			SecStaticCodeRef sc = NULL;
			show("create static code", SecStaticCodeCreateWithPath(u, kSecCSDefaultFlags, &sc));
			if (sc) { checks(sc, 0); CFRelease(sc); }
			CFRelease(u);
			continue;
		}
		pid_t pid = a ? atoi(a) : getpid();
		printf("sec: == pid %d\n", pid);
		uint32_t flags = 0;
		int r = csops(pid, 0 /* CS_OPS_STATUS */, &flags, sizeof(flags));
		printf("sec: csops status rc %d errno %d flags 0x%x\n", r, r ? errno : 0, flags);
		uint8_t cd[20] = {0};
		r = csops(pid, 5 /* CS_OPS_CDHASH */, cd, sizeof(cd));
		printf("sec: csops cdhash rc %d errno %d %02x%02x%02x%02x...\n", r, r ? errno : 0, cd[0], cd[1], cd[2], cd[3]);
		CFNumberRef n = CFNumberCreate(NULL, kCFNumberIntType, &pid);
		const void *k[] = { kSecGuestAttributePid }, *v[] = { n };
		CFDictionaryRef attrs = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
		SecCodeRef code = NULL;
		show("guest by pid", SecCodeCopyGuestWithAttributes(NULL, attrs, kSecCSDefaultFlags, &code));
		if (code) { checks((SecStaticCodeRef)code, 1); CFRelease(code); }
		CFRelease(attrs); CFRelease(n);
	}
	return 0;
}
