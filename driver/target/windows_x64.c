#include "target.h"
#include "elf64_object.h"
#include "../native/archive/native_archive.h"
#include "../native/pe-x64/native_pe.h"

static int inspect_library(const unsigned char *data, size_t size, NativeSymbol *symbols,
                           MeoNativeLibraryInfo *info) {
    info->dynamic = size >= 2 && data[0] == 'M' && data[1] == 'Z';
    info->soname = NULL;
    return info->dynamic ? native_inspect_dll(data, size, symbols) :
                           meo_inspect_elf64_archive(data, size, symbols);
}

static int inspect_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                          MeoTargetObjectPurpose purpose) {
    if (purpose == MEO_OBJECT_HEADER && size >= 2 && native_u16(data) == 0x8664)
        return native_inspect_coff_header(data, size, symbols);
    return meo_inspect_elf64_object(data, size, symbols, purpose, 0);
}

static int inspect_clang_library(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                 MeoNativeLibraryInfo *info) {
    info->dynamic = size >= 2 && data[0] == 'M' && data[1] == 'Z';
    info->soname = NULL;
    return info->dynamic ? native_inspect_dll(data, size, symbols) :
                           native_inspect_coff_archive(data, size, symbols, native_inspect_coff_archive_member);
}

static int inspect_clang_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                MeoTargetObjectPurpose purpose) {
    if (purpose == MEO_OBJECT_HEADER)
        return native_inspect_coff_header(data, size, symbols);
    if (purpose == MEO_OBJECT_GENERATED)
        return native_inspect_coff_generated_object(data, size, symbols, NULL);
    return 0;
}

const MeoTarget *meo_windows_clang_target(void) {
    static const MeoTarget target = {
        MEO_TARGET_WINDOWS, MEO_TARGET_X86_64, MEO_ABI_WINDOWS_X64, MEO_IMAGE_PE,
        "Windows x64 Clang", ".exe", inspect_clang_library, inspect_clang_object,
        NULL, native_inspect_executable_imports, NULL, NULL, NULL, NULL
    };
    return &target;
}

const MeoTarget *meo_current_target(void) {
    static const MeoTarget target = {
        MEO_TARGET_WINDOWS, MEO_TARGET_X86_64, MEO_ABI_WINDOWS_X64, MEO_IMAGE_PE,
        "Windows x64", ".exe", inspect_library, inspect_object,
        meo_inspect_elf64_archive, native_inspect_executable_imports, NULL, NULL, NULL, NULL
    };
    return &target;
}
