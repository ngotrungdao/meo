#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../compiler/src/driver/host/windows/native_libraries.h"
#include "../../compiler/src/driver/host/windows/wide_format.h"
#include "../../compiler/src/driver/native/pe-x64/native_pe.h"

static int verify_output(Vo4NativeSnapshots *snapshots, const wchar_t *path) {
    FILE *file = _wfopen(path, L"rb");
    unsigned char *data = NULL;
    long length = -1;
    int ok = file && !fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
             !fseek(file, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
             fread(data, 1, (size_t)length, file) == (size_t)length;
    if (ok)
        ok = vo4_verify_clang_native_image(snapshots, data, (size_t)length);
    if (file && fclose(file))
        ok = 0;
    free(data);
    return ok;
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
    int ok = !stage || vo4_snapshot_clang_native_libraries(libraries, second ? 2 : 1, &snapshots);
    if (ok)
        ok = vo4_validate_clang_native_libraries(symbols, stage ? vo4_snapshot_paths(snapshots) : libraries,
                                                 stage ? vo4_snapshot_count(snapshots) : (second ? 2 : 1),
                                                 1, snapshots);
    if (fclose(symbols))
        ok = 0;
    if (ok && stage) {
        size_t count = 0;
        int mixed = _wgetenv(L"VO4_TEST_COFF_MIXED") != NULL;
        int uncalled = _wgetenv(L"VO4_TEST_COFF_UNCALLED") != NULL;
        unsigned char marker[32];
        for (unsigned i = 0; i < 32; ++i)
            marker[i] = (unsigned char)i;
        ok = vo4_prepare_clang_witness_snapshots(snapshots, "__vo4_probe_", marker);
        NativeSymbol *witnesses = ok ? vo4_clang_snapshot_symbols(snapshots, &count) : NULL;
        ok = witnesses && count == (size_t)(uncalled ? 0 : mixed ? 2 : 1) &&
             (uncalled || !!witnesses->provider_is_dll == !!_wgetenv(L"VO4_TEST_COFF_DLL")) &&
             (!mixed || (witnesses->next && !witnesses->next->provider_is_dll));
        if (ok) {
            printf("%ls\n", vo4_clang_snapshot_arguments(snapshots)[0]);
            if (mixed)
                printf("%ls\n", vo4_clang_snapshot_arguments(snapshots)[1]);
            fflush(stdout);
            if (getchar() == EOF)
                ok = 0;
            const wchar_t *output = _wgetenv(L"VO4_TEST_COFF_VERIFY");
            if (ok && output)
                ok = verify_output(snapshots, output);
            const wchar_t *rejected = _wgetenv(L"VO4_TEST_COFF_REJECT");
            if (ok && rejected)
                ok = !verify_output(snapshots, rejected);
        }
    }
    if (!vo4_release_native_snapshots(snapshots))
        ok = 0;
    return ok ? 0 : 1;
}
