#ifndef MEO_DRIVER_TARGET_H
#define MEO_DRIVER_TARGET_H

#include "../common/native_internal.h"

typedef struct {
    int dynamic;
    /* A SONAME, when present, points into the inspected input buffer. */
    const char *soname;
} MeoNativeLibraryInfo;

typedef enum {
    MEO_TARGET_WINDOWS,
    MEO_TARGET_LINUX,
    MEO_TARGET_ANDROID
} MeoTargetOS;

typedef enum {
    MEO_TARGET_X86_64,
    MEO_TARGET_ARM64
} MeoTargetArchitecture;

typedef enum {
    MEO_ABI_WINDOWS_X64,
    MEO_ABI_SYSV_X86_64,
    MEO_ABI_AAPCS64
} MeoTargetABI;

typedef enum {
    MEO_IMAGE_PE,
    MEO_IMAGE_ELF
} MeoTargetImageFormat;

typedef enum {
    MEO_OBJECT_HEADER,
    MEO_OBJECT_RUNTIME,
    MEO_OBJECT_GENERATED
} MeoTargetObjectPurpose;

typedef struct {
    MeoTargetOS os;
    MeoTargetArchitecture architecture;
    MeoTargetABI abi;
    MeoTargetImageFormat image_format;
    const char *description;
    const char *executable_suffix;
    int (*inspect_library)(const unsigned char *, size_t, NativeSymbol *, MeoNativeLibraryInfo *);
    int (*inspect_object)(const unsigned char *, size_t, NativeSymbol *, MeoTargetObjectPurpose);
    int (*inspect_runtime_archive)(const unsigned char *, size_t, NativeSymbol *);
    int (*inspect_executable_imports)(const unsigned char *, size_t, NativeSymbol *,
                                      NativeImportProviderMatcher);
    int (*mark_static_providers)(const unsigned char *, size_t, NativeSymbol *, const char *,
                                 unsigned char **, size_t *);
    int (*verify_static_providers)(const unsigned char *, size_t, const unsigned char *, size_t);
    int (*verify_dynamic_dependencies)(const unsigned char *, size_t, const char *const *, size_t);
    int (*write_provider_assembly)(FILE *, NativeSymbol *, const char *, const unsigned char *, int);
} MeoTarget;

const MeoTarget *meo_current_target(void);
static inline const char *meo_adapter_target(void) {
    const MeoTarget *target = meo_current_target();
    if (target->os == MEO_TARGET_WINDOWS)
        return "windows-x86_64";
    if (target->os == MEO_TARGET_ANDROID)
        return target->architecture == MEO_TARGET_ARM64 ? "android-arm64" : "android-x86_64";
    return target->architecture == MEO_TARGET_ARM64 ? "linux-arm64" : "linux-x86_64";
}
const MeoTarget *meo_windows_clang_target(void);
int meo_select_linux_target(const char *name);
int meo_write_linux_target_preamble(FILE *output);

#endif
