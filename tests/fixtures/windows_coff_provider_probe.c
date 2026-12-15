#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../compiler/src/driver/host/windows/native_libraries.h"
#include "../../compiler/src/driver/native/pe-x64/native_pe.h"
#include "../../compiler/src/driver/target/target.h"

static int inspect_library(const unsigned char *data, size_t size, NativeSymbol *symbols,
                           Vo4NativeLibraryInfo *info) {
    info->dynamic = 0;
    info->soname = NULL;
    return native_inspect_coff_archive(data, size, symbols, native_inspect_coff_archive_member);
}

const Vo4Target *vo4_current_target(void) {
    static const Vo4Target target = {
        VO4_TARGET_WINDOWS, VO4_TARGET_X86_64, VO4_ABI_WINDOWS_X64, VO4_IMAGE_PE,
        "Windows x64 COFF test", ".exe", inspect_library, NULL, NULL, NULL,
        NULL, NULL, NULL, NULL
    };
    return &target;
}

int main(void) {
    const wchar_t *first = _wgetenv(L"VO4_TEST_COFF_FIRST");
    const wchar_t *second = _wgetenv(L"VO4_TEST_COFF_SECOND");
    const wchar_t *metadata = _wgetenv(L"VO4_TEST_COFF_SYMBOLS");
    if (!first || !metadata)
        return 2;
    FILE *symbols = _wfopen(metadata, L"rb");
    if (!symbols)
        return 2;
    const wchar_t *libraries[] = {first, second};
    int ok = vo4_validate_native_libraries(symbols, libraries, second ? 2 : 1, 1, NULL);
    if (fclose(symbols))
        return 2;
    return ok ? 0 : 1;
}
