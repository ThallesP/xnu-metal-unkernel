/*
 * The SDK's TargetConditionals.h, for kernel code built outside XNU's tree
 * (libpthread's kext half): a macOS arm64 target.
 */
#ifndef __XNU_WASM_TARGETCONDITIONALS__
#define __XNU_WASM_TARGETCONDITIONALS__
#ifndef TARGET_OS_MAC
#define TARGET_OS_MAC           1
#endif
#ifndef TARGET_OS_OSX
#define TARGET_OS_OSX           1
#endif
#define TARGET_OS_IPHONE        0
#define TARGET_OS_IOS           0
#define TARGET_OS_MACCATALYST   0
#define TARGET_OS_WATCH         0
#define TARGET_OS_TV            0
#define TARGET_OS_VISION        0
#define TARGET_OS_BRIDGE        0
#define TARGET_OS_SIMULATOR     0
#define TARGET_OS_EMBEDDED      0
#define TARGET_OS_DRIVERKIT     0
#define TARGET_OS_EXCLAVECORE   0
#define TARGET_OS_EXCLAVEKIT    0
#define TARGET_OS_UNIX          0
#define TARGET_OS_LINUX         0
#define TARGET_OS_WINDOWS       0
#define TARGET_CPU_ARM64        1
#define TARGET_CPU_ARM          0
#define TARGET_CPU_X86          0
#define TARGET_CPU_X86_64       0
#define TARGET_RT_64_BIT        1
#define TARGET_RT_LITTLE_ENDIAN 1
#define TARGET_RT_BIG_ENDIAN    0
#define TARGET_RT_MAC_MACHO     1
#endif
