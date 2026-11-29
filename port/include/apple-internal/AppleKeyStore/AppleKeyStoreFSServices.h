/*
 * xnu-wasm stand-in for AppleKeyStore's file-system key services header
 * (closed). HFS uses it only for content protection (per-file keys), which
 * macOS HFS volumes do not use (CONFIG_PROTECT is off for the macOS HFS
 * kext). Types only, shaped like XNU's sys/cprotect.h equivalents; no key
 * services are ever published, so HFS's key_services() finds none (ENXIO).
 */
#ifndef XNU_WASM_APPLEKEYSTOREFSSERVICES_H
#define XNU_WASM_APPLEKEYSTOREFSSERVICES_H
#include <stdint.h>
#include <sys/cprotect.h>

typedef struct aks_cred_s { uint64_t pid; uint32_t uid; uint64_t key_revision; } *aks_cred_t;
typedef struct aks_wrapped_key_s { uint8_t *key; int key_len; uint32_t dp_class; } *aks_wrapped_key_t;
typedef struct aks_raw_key_s { uint8_t *key; int key_len; uint8_t *iv_key; int iv_key_len; } *aks_raw_key_t;

typedef struct aks_file_system_key_services {
	int (*unwrap_key)(aks_cred_t, const aks_wrapped_key_t, aks_raw_key_t);
	int (*rewrap_key)(aks_cred_t, cp_key_class_t, const aks_wrapped_key_t, aks_wrapped_key_t);
	int (*new_key)(aks_cred_t, cp_key_class_t, aks_raw_key_t, aks_wrapped_key_t);
	int (*backup_key)(aks_cred_t, const aks_wrapped_key_t, aks_wrapped_key_t);
} aks_file_system_key_services_t;

#define kAKSFileSystemKeyServices "AKSFileSystemKeyServices"
#endif
