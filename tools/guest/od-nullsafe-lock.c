// opendirectoryd on an HFS+ root: NULL os_unfair_locks are no-ops.
//
// PlistFile.bundle keeps a SecureToken context per local node; it needs the
// node's volume to be APFS (libodaccesstoken's odaccesstoken_get_token_path
// checks statfs f_fstypename == "apfs"), so on our HFS+ root it is NULL
// ("Failed to create valid SecureToken context for path
// /var/db/dslocal/nodes/Default"). After every successful password check of a
// user, the post-authentication step ("add first user SEP credential") calls
// securetoken_helpers_list_unlockrecords(ctx), which takes os_unfair_lock_lock(ctx)
// before its own NULL check: opendirectoryd crashed (SIGSEGV at address 0), so
// `dscl . -authonly` with the right password got eServerError and loginwindow
// could not log anyone in. The helpers behind the lock handle a NULL context
// (no unlock records), so skipping the lock is all it takes.
//
// Loaded into opendirectoryd only (DYLD_INSERT_LIBRARIES in its launchd plist,
// scripts/make-disk.sh); every non-NULL lock is the real call.
//   xcrun clang -arch arm64e -dynamiclib -O2 -o od-nullsafe-lock.dylib od-nullsafe-lock.c
#include <os/lock.h>
#include <stddef.h>

static void nullsafe_lock(os_unfair_lock_t lock)
{
	if (lock != NULL) {
		os_unfair_lock_lock(lock);
	}
}

static void nullsafe_unlock(os_unfair_lock_t lock)
{
	if (lock != NULL) {
		os_unfair_lock_unlock(lock);
	}
}

static void nullsafe_assert_owner(const os_unfair_lock *lock)
{
	if (lock != NULL) {
		os_unfair_lock_assert_owner(lock);
	}
}

__attribute__((used, section("__DATA,__interpose"))) static const struct {
	const void *replacement, *replacee;
} od_nullsafe_interpose[] = {
	{ (const void *)nullsafe_lock, (const void *)os_unfair_lock_lock },
	{ (const void *)nullsafe_unlock, (const void *)os_unfair_lock_unlock },
	{ (const void *)nullsafe_assert_owner, (const void *)os_unfair_lock_assert_owner },
};
