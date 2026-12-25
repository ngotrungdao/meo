#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include "driver_internal.h"
#include "native_headers.h"
#include "clang_backend.h"
#include "wide_format.h"
#include "../../native/pe-x64/native_pe.h"

int driver_save_c(FILE *generated, const wchar_t *path) {
    char bytes[8192];
    size_t count;
    int ok = 1;
    FILE *file = _wfopen(path, L"wb");
    if (!file)
        return 0;
    rewind(generated);
    while ((count = fread(bytes, 1, sizeof(bytes), generated)) != 0) {
        if (fwrite(bytes, 1, count, file) != count) {
            ok = 0;
            break;
        }
    }
    if (ferror(generated))
        ok = 0;
    if (fclose(file))
        ok = 0;
    return ok;
}

int driver_save_source_output(void *context, FILE *generated) {
    WindowsSourceOutput *output = context;
    if (driver_save_c(generated, output->destination))
        return 1;
    fputs("could not save the generated C file\n", stderr);
    return 0;
}

int driver_link_source_output(void *context) {
    WindowsSourceOutput *output = context;
    int built = output->native->snapshots ?
        vo4_clang_build_native_executable(output->generated, output->executable, output->native->snapshots) :
        vo4_clang_build_executable(output->generated, output->executable);
    if (built)
        return 1;
    fputs("C backend failed to build the executable. The generated C file was retained.\n", stderr);
    return 0;
}

int driver_validate_native_output(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    NativeValidation *native = context;
    int has_native;
    enum { CAPACITY = 32768 };
    wchar_t *paths = calloc((size_t)CAPACITY * 3, sizeof(*paths));
    Vo4WindowsClang toolchain;
    if (!paths) {
        fputs("could not allocate Clang toolchain paths\n", stderr);
        return 0;
    }
    int headers_ok = vo4_windows_clang_toolchain(&toolchain, paths, paths + CAPACITY,
                                                 paths + CAPACITY * 2, CAPACITY) &&
                     vo4_validate_clang_native_headers(declarations, symbols, generated, native->generated,
                                                        native->headers, native->header_count, &has_native,
                                                        &toolchain, &native->header_guard);
    if (!headers_ok)
        fputs("Clang native header validation failed\n", stderr);
    free(paths);
    if (!headers_ok)
        return 0;
    native->clang_native = 1;
    const wchar_t **libraries = native->libraries;
    size_t library_count = native->library_count;
    if (library_count) {
        if (!vo4_snapshot_clang_native_libraries(libraries, library_count, &native->snapshots))
            return 0;
        libraries = vo4_snapshot_paths(native->snapshots);
        library_count = vo4_snapshot_count(native->snapshots);
        int clang_supported = vo4_clang_native_snapshots_supported(native->snapshots);
        if (clang_supported < 0)
            return 0;
        if (!clang_supported) {
            if (native->emit_only)
                return vo4_validate_native_libraries(symbols, libraries, library_count,
                                                     has_native && native->library_count,
                                                     native->snapshots);
            fputs("Clang cannot link legacy ELF archives on Windows; rebuild providers as COFF archives\n",
                  stderr);
            return 0;
        }
    }
    if (!vo4_validate_clang_native_libraries(symbols, libraries, library_count,
                                             has_native && (!native->emit_only || native->library_count),
                                             native->snapshots))
        return 0;
    return 1;
}

int driver_build_native_package(const wchar_t *c_path, const wchar_t *exe_path,
                                FILE *generated, FILE *declarations, FILE *symbols,
                                const wchar_t **headers, size_t header_count,
                                const wchar_t **libraries, size_t library_count,
                                Vo4BuildProfile profile) {
    NativeValidation native = {c_path, headers, header_count, libraries, library_count, 0, NULL, NULL, 0, 0};
    int ok = driver_validate_native_output(&native, generated, declarations, symbols);
    int built = ok && (native.snapshots ?
        vo4_clang_build_native_executable_profile(generated, exe_path, native.snapshots, profile) :
        vo4_clang_build_executable_profile(generated, exe_path, profile));
    if (ok && !built) {
        fputs("backend failed to build package\n", stderr);
        ok = 0;
    }
    if (!vo4_release_native_snapshots(native.snapshots))
        ok = 0;
    if (!vo4_release_native_header_guard(native.header_guard))
        ok = 0;
    return ok;
}
