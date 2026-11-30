/*
 * The IOKit lock KPI as kexts link it. A kext's IOLockLock binds to
 * lck_mtx_lock through config/IOKit.exports ("_IOLockLock:_lck_mtx_lock");
 * inside XNU these are macros (IOLOCKS_INLINE), so no function of that name
 * exists. Kexts built into this kernel (tri3.py "kext"/"hid": IOHIDFamily
 * calls them) reach these forwarders instead; the aliases cannot be
 * compile-time macros there (tools/xnu-port/kext_aliases.py: they would
 * retype the kext-view IOLock *). One function per lock alias in
 * config/IOKit.exports (IOSpinUnlock/IOTrySpinLock name real OSSpinLock*
 * functions already).
 */
#include <kern/locks.h>
#include <kern/lock_rw.h>
#include <kern/simple_lock.h>

void IOLockLock(lck_mtx_t *l);
boolean_t IOLockTryLock(lck_mtx_t *l);
void IOLockUnlock(lck_mtx_t *l);
void IORWLockRead(lck_rw_t *l);
boolean_t IORWLockTryRead(lck_rw_t *l);
boolean_t IORWLockTryWrite(lck_rw_t *l);
void IORWLockUnlock(lck_rw_t *l);
void IORWLockWrite(lck_rw_t *l);
void IOSimpleLockLock(lck_spin_t *l);
boolean_t IOSimpleLockTryLock(lck_spin_t *l);
void IOSimpleLockUnlock(lck_spin_t *l);

void IOLockLock(lck_mtx_t *l) { lck_mtx_lock(l); }
boolean_t IOLockTryLock(lck_mtx_t *l) { return lck_mtx_try_lock(l); }
void IOLockUnlock(lck_mtx_t *l) { lck_mtx_unlock(l); }
void IORWLockRead(lck_rw_t *l) { lck_rw_lock_shared(l); }
boolean_t IORWLockTryRead(lck_rw_t *l) { return lck_rw_try_lock_shared(l); }
boolean_t IORWLockTryWrite(lck_rw_t *l) { return lck_rw_try_lock_exclusive(l); }
void IORWLockUnlock(lck_rw_t *l) { (void)lck_rw_done(l); }
void IORWLockWrite(lck_rw_t *l) { lck_rw_lock_exclusive(l); }
void IOSimpleLockLock(lck_spin_t *l) { lck_spin_lock(l); }
boolean_t IOSimpleLockTryLock(lck_spin_t *l) { return lck_spin_try_lock(l); }
void IOSimpleLockUnlock(lck_spin_t *l) { lck_spin_unlock(l); }
