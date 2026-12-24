#include "target.h"
#include "../native/archive/native_archive.h"
#include "../native/elf64/native_elf_object.h"
#include "../native/elf64/native_elf_machine.h"
#include "../native/elf64/native_linux_origin.h"
#include "../native/elf64/native_linux_shared.h"
#include <string.h>

#define DEFINE_LINUX_TARGET(tag, machine, os_kind, arch, abi_kind, label) \
static int inspect_member_##tag(const unsigned char *data, size_t size, size_t offset, \
                                const NativeArchiveIndex *index, size_t count, NativeSymbol *symbols) { \
    return native_inspect_elf_object_for_machine(data, size, offset, index, count, symbols, 0, machine); \
} \
static int inspect_archive_##tag(const unsigned char *data, size_t size, NativeSymbol *symbols) { \
    return native_inspect_archive(data, size, symbols, inspect_member_##tag); \
} \
static int inspect_library_##tag(const unsigned char *data, size_t size, NativeSymbol *symbols, \
                                 Vo4NativeLibraryInfo *info) { \
    info->dynamic = size >= 18 && !memcmp(data, "\177ELF", 4) && native_u16(data + 16) == 3; \
    info->soname = NULL; \
    return info->dynamic ? native_inspect_linux_shared_soname_for_machine(data, size, symbols, \
                                                                           &info->soname, machine) : \
                           inspect_archive_##tag(data, size, symbols); \
} \
static int inspect_object_##tag(const unsigned char *data, size_t size, NativeSymbol *symbols, \
                                Vo4TargetObjectPurpose purpose) { \
    switch (purpose) { \
    case VO4_OBJECT_HEADER: \
        return native_inspect_header_object_for_machine(data, size, symbols, 1, machine); \
    case VO4_OBJECT_RUNTIME: \
    case VO4_OBJECT_GENERATED: \
        return native_inspect_elf_object_for_machine(data, size, 0, NULL, 0, symbols, \
                                                     purpose == VO4_OBJECT_RUNTIME ? 1 : 2, machine); \
    } \
    fputs("unsupported target object inspection\n", stderr); \
    return 0; \
} \
static int mark_##tag(const unsigned char *data, size_t size, NativeSymbol *symbols, const char *prefix, \
                      unsigned char **result, size_t *result_size) { \
    return native_mark_linux_origins_for_machine(data, size, symbols, prefix, result, result_size, machine); \
} \
static int verify_##tag(const unsigned char *data, size_t size, const unsigned char *marker, size_t count) { \
    return native_verify_linux_origins_for_machine(data, size, marker, count, machine); \
} \
static int needed_##tag(const unsigned char *data, size_t size, const char *const *required, size_t count) { \
    return native_verify_linux_needed_for_machine(data, size, required, count, machine); \
} \
static int assembly_##tag(FILE *output, NativeSymbol *symbols, const char *prefix, \
                          const unsigned char *marker, int witness) { \
    return native_write_linux_provider_assembly_for_machine(output, symbols, prefix, marker, witness, machine); \
} \
static const Vo4Target target_##tag = { \
    os_kind, arch, abi_kind, VO4_IMAGE_ELF, label, "", \
    inspect_library_##tag, inspect_object_##tag, inspect_archive_##tag, NULL, \
    mark_##tag, verify_##tag, needed_##tag, assembly_##tag \
}

DEFINE_LINUX_TARGET(x86_64, VO4_ELF_X86_64, VO4_TARGET_LINUX, VO4_TARGET_X86_64, VO4_ABI_SYSV_X86_64, "Linux x86-64");
DEFINE_LINUX_TARGET(arm64, VO4_ELF_AARCH64, VO4_TARGET_LINUX, VO4_TARGET_ARM64, VO4_ABI_AAPCS64, "Linux ARM64");
DEFINE_LINUX_TARGET(android_x86_64, VO4_ELF_X86_64, VO4_TARGET_ANDROID, VO4_TARGET_X86_64, VO4_ABI_SYSV_X86_64, "Android API 35 x86-64");
DEFINE_LINUX_TARGET(android_arm64, VO4_ELF_AARCH64, VO4_TARGET_ANDROID, VO4_TARGET_ARM64, VO4_ABI_AAPCS64, "Android API 35 ARM64");

static const Vo4Target *selected_target;

int vo4_write_linux_target_preamble(FILE *output) {
    if (vo4_current_target()->os != VO4_TARGET_ANDROID)
        return 1;
    return fputs("#if !defined(__ANDROID__) || !defined(__ANDROID_API__) || __ANDROID_API__ != 35\n"
                 "#error Android target requires an Android NDK API 35 backend\n"
                 "#endif\n", output) != EOF;
}

int vo4_select_linux_target(const char *name) {
    if (!strcmp(name, "linux-x86_64"))
        selected_target = &target_x86_64;
    else if (!strcmp(name, "linux-arm64"))
        selected_target = &target_arm64;
    else if (!strcmp(name, "android-x86_64"))
        selected_target = &target_android_x86_64;
    else if (!strcmp(name, "android-arm64"))
        selected_target = &target_android_arm64;
    else
        return 0;
    return 1;
}

const Vo4Target *vo4_current_target(void) {
    if (selected_target)
        return selected_target;
    return VO4_ELF_ARM64 ? &target_arm64 : &target_x86_64;
}
