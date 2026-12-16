#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../compiler/src/driver/host/windows/native_libraries.h"
#include "../../compiler/src/driver/host/windows/wide_format.h"
#include "../../compiler/src/driver/native/pe-x64/native_pe.h"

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
    int ok = !stage || vo4_snapshot_clang_native_libraries(libraries, second ? 2 : 1, &snapshots);
    if (ok)
        ok = vo4_validate_clang_native_libraries(symbols, stage ? vo4_snapshot_paths(snapshots) : libraries,
                                                 stage ? vo4_snapshot_count(snapshots) : (second ? 2 : 1),
                                                 1, snapshots);
    if (fclose(symbols))
        ok = 0;
    if (ok && stage) {
        size_t count = 0;
        ok = vo4_prepare_clang_witness_snapshots(snapshots, "__vo4_probe_") &&
             vo4_clang_snapshot_symbols(snapshots, &count) && count == 1;
        if (ok) {
            printf("%ls\n", vo4_clang_snapshot_arguments(snapshots)[0]);
            fflush(stdout);
            if (getchar() == EOF)
                ok = 0;
        }
    }
    if (!vo4_release_native_snapshots(snapshots))
        ok = 0;
    return ok ? 0 : 1;
}
