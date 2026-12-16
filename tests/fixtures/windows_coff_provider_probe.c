#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../compiler/src/driver/host/windows/native_libraries.h"
#include "../../compiler/src/driver/host/windows/wide_format.h"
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
    Vo4NativeSnapshots *snapshots = NULL;
    int stage = _wgetenv(L"VO4_TEST_COFF_STAGE") != NULL;
    int ok = !stage || vo4_snapshot_native_libraries(libraries, second ? 2 : 1, &snapshots);
    if (ok)
        ok = vo4_validate_native_libraries(symbols, stage ? vo4_snapshot_paths(snapshots) : libraries,
                                          stage ? vo4_snapshot_count(snapshots) : (second ? 2 : 1),
                                          1, snapshots);
    if (fclose(symbols))
        ok = 0;
    if (ok && stage) {
        size_t count = 0;
        ok = vo4_prepare_clang_witness_snapshots(snapshots, "__vo4_probe_") &&
             vo4_clang_snapshot_symbols(snapshots, &count) && count == 1;
        if (ok) {
            wchar_t temporary[MAX_PATH], path[MAX_PATH];
            DWORD length = GetTempPathW(MAX_PATH, temporary);
            int written = length && length < MAX_PATH ?
                vo4_wide_format(path, MAX_PATH, L"%ls%ls", temporary,
                                vo4_clang_snapshot_arguments(snapshots)[0]) : -1;
            if (written < 0 || written >= MAX_PATH)
                ok = 0;
            else {
                printf("%ls\n", path);
                fflush(stdout);
                if (getchar() == EOF)
                    ok = 0;
            }
        }
    }
    if (!vo4_release_native_snapshots(snapshots))
        ok = 0;
    return ok ? 0 : 1;
}
