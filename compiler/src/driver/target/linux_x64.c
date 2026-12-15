#include "target.h"
#include "elf_x64_object.h"
#include "../native/archive/native_archive.h"
#include "../native/elf-x64/native_linux_origin.h"
#include "../native/elf-x64/native_linux_shared.h"
#include <string.h>

static int inspect_library(const unsigned char *data, size_t size, NativeSymbol *symbols,
                           Vo4NativeLibraryInfo *info) {
    info->dynamic = size >= 18 && !memcmp(data, "\177ELF", 4) && native_u16(data + 16) == 3;
    info->soname = NULL;
    return info->dynamic ? native_inspect_linux_shared_soname(data, size, symbols, &info->soname) :
                           vo4_inspect_elf_x64_archive(data, size, symbols);
}

static int inspect_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                          Vo4TargetObjectPurpose purpose) {
    return vo4_inspect_elf_x64_object(data, size, symbols, purpose, 1);
}

const Vo4Target *vo4_current_target(void) {
    static const Vo4Target target = {
        VO4_TARGET_LINUX, VO4_TARGET_X86_64, VO4_ABI_SYSV_X86_64, VO4_IMAGE_ELF,
        "Linux x86-64", "", L"", inspect_library, inspect_object, vo4_inspect_elf_x64_archive, NULL,
        native_mark_linux_origins, native_verify_linux_origins, native_verify_linux_needed,
        native_write_linux_provider_assembly
    };
    return &target;
}
