#ifndef VO4_DRIVER_TARGET_H
#define VO4_DRIVER_TARGET_H

#include "../common/native_internal.h"

typedef struct {
    int dynamic;
    /* A SONAME, when present, points into the inspected input buffer. */
    const char *soname;
} Vo4NativeLibraryInfo;

typedef enum {
    VO4_TARGET_WINDOWS,
    VO4_TARGET_LINUX,
    VO4_TARGET_ANDROID
} Vo4TargetOS;

typedef enum {
    VO4_TARGET_X86_64,
    VO4_TARGET_ARM64
} Vo4TargetArchitecture;

typedef enum {
    VO4_ABI_WINDOWS_X64,
    VO4_ABI_SYSV_X86_64,
    VO4_ABI_AAPCS64
} Vo4TargetABI;

typedef enum {
    VO4_IMAGE_PE,
    VO4_IMAGE_ELF
} Vo4TargetImageFormat;

typedef enum {
    VO4_OBJECT_HEADER,
    VO4_OBJECT_RUNTIME,
    VO4_OBJECT_GENERATED
} Vo4TargetObjectPurpose;

typedef struct {
    Vo4TargetOS os;
    Vo4TargetArchitecture architecture;
    Vo4TargetABI abi;
    Vo4TargetImageFormat image_format;
    const char *description;
    const char *executable_suffix;
    int (*inspect_library)(const unsigned char *, size_t, NativeSymbol *, Vo4NativeLibraryInfo *);
    int (*inspect_object)(const unsigned char *, size_t, NativeSymbol *, Vo4TargetObjectPurpose);
    int (*inspect_runtime_archive)(const unsigned char *, size_t, NativeSymbol *);
    int (*inspect_executable_imports)(const unsigned char *, size_t, NativeSymbol *,
                                      NativeImportProviderMatcher);
    int (*mark_static_providers)(const unsigned char *, size_t, NativeSymbol *, const char *,
                                 unsigned char **, size_t *);
    int (*verify_static_providers)(const unsigned char *, size_t, const unsigned char *, size_t);
    int (*verify_dynamic_dependencies)(const unsigned char *, size_t, const char *const *, size_t);
    int (*write_provider_assembly)(FILE *, NativeSymbol *, const char *, const unsigned char *, int);
} Vo4Target;

const Vo4Target *vo4_current_target(void);
static inline const char *vo4_adapter_target(void) {
    const Vo4Target *target = vo4_current_target();
    if (target->os == VO4_TARGET_WINDOWS)
        return "windows-x86_64";
    if (target->os == VO4_TARGET_ANDROID)
        return target->architecture == VO4_TARGET_ARM64 ? "android-arm64" : "android-x86_64";
    return target->architecture == VO4_TARGET_ARM64 ? "linux-arm64" : "linux-x86_64";
}
const Vo4Target *vo4_windows_clang_target(void);
int vo4_select_linux_target(const char *name);
int vo4_write_linux_target_preamble(FILE *output);

#endif
