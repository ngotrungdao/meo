#include "target.h"
#include "elf64_object.h"
#include "../native/archive/native_archive.h"
#include "../native/pe-x64/native_pe.h"

static int inspect_library(const unsigned char *data, size_t size, NativeSymbol *symbols,
                           Vo4NativeLibraryInfo *info) {
    info->dynamic = size >= 2 && data[0] == 'M' && data[1] == 'Z';
    info->soname = NULL;
    return info->dynamic ? native_inspect_dll(data, size, symbols) :
                           vo4_inspect_elf64_archive(data, size, symbols);
}

static int inspect_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                          Vo4TargetObjectPurpose purpose) {
    if (purpose == VO4_OBJECT_HEADER && size >= 2 && native_u16(data) == 0x8664)
        return native_inspect_coff_header(data, size, symbols);
    return vo4_inspect_elf64_object(data, size, symbols, purpose, 0);
}

static int inspect_clang_library(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                 Vo4NativeLibraryInfo *info) {
    info->dynamic = size >= 2 && data[0] == 'M' && data[1] == 'Z';
    info->soname = NULL;
    return info->dynamic ? native_inspect_dll(data, size, symbols) :
                           native_inspect_coff_archive(data, size, symbols, native_inspect_coff_archive_member);
}

static int inspect_clang_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                Vo4TargetObjectPurpose purpose) {
    if (purpose == VO4_OBJECT_HEADER)
        return native_inspect_coff_header(data, size, symbols);
    if (purpose == VO4_OBJECT_GENERATED)
        return native_inspect_coff_generated_object(data, size, symbols, NULL);
    return 0;
}

const Vo4Target *vo4_windows_clang_target(void) {
    static const Vo4Target target = {
        VO4_TARGET_WINDOWS, VO4_TARGET_X86_64, VO4_ABI_WINDOWS_X64, VO4_IMAGE_PE,
        "Windows x64 Clang", ".exe", inspect_clang_library, inspect_clang_object,
        NULL, native_inspect_executable_imports, NULL, NULL, NULL, NULL
    };
    return &target;
}

const Vo4Target *vo4_current_target(void) {
    static const Vo4Target target = {
        VO4_TARGET_WINDOWS, VO4_TARGET_X86_64, VO4_ABI_WINDOWS_X64, VO4_IMAGE_PE,
        "Windows x64 TCC", ".exe", inspect_library, inspect_object,
        vo4_inspect_elf64_archive, native_inspect_executable_imports, NULL, NULL, NULL, NULL
    };
    return &target;
}
