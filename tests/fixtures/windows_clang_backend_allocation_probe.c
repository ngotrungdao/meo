#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "../../compiler/src/driver/toolchain/clang_windows.h"
#include "../../compiler/src/driver/host/windows/native_libraries.h"

int vo4_prepare_clang_witness_snapshots(Vo4NativeSnapshots *snapshots, const char *prefix,
                                        const unsigned char marker[32]) {
    (void)snapshots;
    (void)prefix;
    (void)marker;
    return 0;
}

const wchar_t **vo4_clang_snapshot_arguments(Vo4NativeSnapshots *snapshots) {
    (void)snapshots;
    return NULL;
}

NativeSymbol *vo4_clang_snapshot_symbols(Vo4NativeSnapshots *snapshots, size_t *count) {
    (void)snapshots;
    *count = 0;
    return NULL;
}

size_t vo4_snapshot_count(Vo4NativeSnapshots *snapshots) {
    (void)snapshots;
    return 0;
}

int vo4_verify_clang_native_image(Vo4NativeSnapshots *snapshots, const unsigned char *data, size_t size) {
    (void)snapshots;
    (void)data;
    (void)size;
    return 0;
}

static void *allocations[128];
static unsigned calls, fail_at, live, invalid;

static void *track(void *pointer) {
    if (!pointer)
        return NULL;
    for (size_t i = 0; i < sizeof(allocations) / sizeof(*allocations); ++i) {
        if (!allocations[i]) {
            allocations[i] = pointer;
            ++live;
            return pointer;
        }
    }
    ++invalid;
    free(pointer);
    return NULL;
}

static void *probe_malloc(size_t size) {
    return ++calls == fail_at ? NULL : track(malloc(size));
}

static void *probe_calloc(size_t count, size_t size) {
    return ++calls == fail_at ? NULL : track(calloc(count, size));
}

static void *probe_realloc(void *pointer, size_t size) {
    if (++calls == fail_at)
        return NULL;
    if (!pointer)
        return track(realloc(NULL, size));
    for (size_t i = 0; i < sizeof(allocations) / sizeof(*allocations); ++i) {
        if (allocations[i] == pointer) {
            void *result = realloc(pointer, size);
            if (result)
                allocations[i] = result;
            return result;
        }
    }
    ++invalid;
    return NULL;
}

static void probe_free(void *pointer) {
    if (!pointer)
        return;
    for (size_t i = 0; i < sizeof(allocations) / sizeof(*allocations); ++i) {
        if (allocations[i] == pointer) {
            allocations[i] = NULL;
            --live;
            free(pointer);
            return;
        }
    }
    ++invalid;
}

static int probe_toolchain(Vo4WindowsClang *toolchain, wchar_t *clang, wchar_t *linker,
                           wchar_t *sysroot, size_t capacity) {
    const wchar_t *paths[] = {_wgetenv(L"VO4_TEST_CLANG"), _wgetenv(L"VO4_TEST_LINKER"),
                              _wgetenv(L"VO4_TEST_SYSROOT")};
    wchar_t *output[] = {clang, linker, sysroot};
    for (size_t i = 0; i < 3; ++i) {
        if (!paths[i] || wcslen(paths[i]) >= capacity)
            return 0;
        wcscpy(output[i], paths[i]);
    }
    *toolchain = (Vo4WindowsClang){clang, linker, sysroot};
    return 1;
}

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#define vo4_windows_clang_toolchain probe_toolchain
#include "../../compiler/src/driver/common/native_symbols.c"
#include "../../compiler/src/driver/native/pe-x64/native_pe.c"
#include "../../compiler/src/driver/host/windows/clang_staging.c"
#include "../../compiler/src/driver/host/windows/clang_backend.c"
_Thread_local NativeUnits vo4_link_units;
#undef vo4_windows_clang_toolchain
#undef malloc
#undef calloc
#undef realloc
#undef free

static int run(FILE *source, const wchar_t *output, unsigned failure, unsigned *count) {
    FILE *previous = _wfopen(output, L"wb");
    if (!previous)
        return 0;
    int saved = fputs("previous", previous) >= 0;
    if (fclose(previous) || !saved)
        return 0;
    DWORD before, after;
    calls = live = invalid = 0;
    fail_at = failure;
    if (!GetProcessHandleCount(GetCurrentProcess(), &before))
        return 0;
    int built = vo4_clang_build_executable(source, output);
    if (!GetProcessHandleCount(GetCurrentProcess(), &after))
        return 0;
    if (count)
        *count = calls;
    if (!!built != !failure || live || invalid || before != after) {
        fprintf(stderr, "Clang backend allocation failure %u: built=%d live=%u invalid=%u handles=%lu/%lu\n",
                failure, built, live, invalid, before, after);
        return 0;
    }
    if (failure) {
        char bytes[9] = {0};
        FILE *file = _wfopen(output, L"rb");
        if (!file)
            return 0;
        size_t read = fread(bytes, 1, sizeof(bytes), file);
        int closed = fclose(file);
        if (closed || read != 8 || memcmp(bytes, "previous", 8))
            return 0;
    }
    return 1;
}

static int run_in_stage(FILE *source, FILE *header, int reject, unsigned failure, unsigned *count) {
    Vo4ClangStage *stage = NULL;
    wchar_t output[32768] = L"";
    DWORD before, after;
    calls = live = invalid = fail_at = 0;
    if (!GetProcessHandleCount(GetCurrentProcess(), &before) || !vo4_clang_stage_create(&stage))
        return 0;
    int ok = vo4_wide_format(output, 32768, header ? L"%ls\\output.dll" : L"%ls\\output.exe",
                             vo4_clang_stage_path(stage)) >= 0;
    FILE *previous = ok ? _wfopen(output, L"wb") : NULL;
    if (!previous) {
        ok = 0;
    } else {
        int saved = fputs("previous", previous) >= 0;
        if (fclose(previous) || !saved)
            ok = 0;
    }
    unsigned stage_live = live;
    calls = 0;
    fail_at = failure;
    int built = ok && (header ? vo4_clang_build_library_in_stage(source, header, stage, L"output.dll", NULL) :
                       vo4_clang_build_executable_in_stage(source, stage));
    if (count)
        *count = calls;
    if (!!built != (!failure && !reject) || live != stage_live || invalid)
        ok = 0;
    if (header && built) {
        HMODULE library = LoadLibraryW(output);
        if (!library || !GetProcAddress(library, "vo4_p4_test_value"))
            ok = 0;
        if (library && !FreeLibrary(library))
            ok = 0;
    }
    if ((failure || reject) && ok) {
        char bytes[9] = {0};
        FILE *file = _wfopen(output, L"rb");
        if (!file) {
            ok = 0;
        } else {
            size_t read = fread(bytes, 1, sizeof(bytes), file);
            if (fclose(file) || read != 8 || memcmp(bytes, "previous", 8))
                ok = 0;
        }
    }
    fail_at = 0;
    if (*output && !DeleteFileW(output) && GetLastError() != ERROR_FILE_NOT_FOUND)
        ok = 0;
    if (!vo4_clang_stage_release(stage))
        ok = 0;
    if (!GetProcessHandleCount(GetCurrentProcess(), &after) || live || invalid || before != after)
        ok = 0;
    if (!ok)
        fprintf(stderr, "Clang provided-stage allocation failure %u\n", failure);
    return ok;
}

static int build_library_file(const wchar_t *source_path, const wchar_t *header_path, const wchar_t *output) {
    FILE *source = _wfopen(source_path, L"rb"), *header = _wfopen(header_path, L"rb");
    Vo4ClangStage *stage = NULL;
    wchar_t result[32768] = L"";
    const wchar_t *name = wcsrchr(output, L'\\');
    name = name ? name + 1 : output;
    int ok = source && header && vo4_clang_stage_create(&stage) &&
             vo4_wide_format(result, 32768, L"%ls\\%ls", vo4_clang_stage_path(stage), name) >= 0 &&
             vo4_clang_build_library_in_stage(source, header, stage, name, NULL) && CopyFileW(result, output, TRUE);
    if (source && fclose(source))
        ok = 0;
    if (header && fclose(header))
        ok = 0;
    if (*result && !DeleteFileW(result) && GetLastError() != ERROR_FILE_NOT_FOUND)
        ok = 0;
    if (!vo4_clang_stage_release(stage))
        ok = 0;
    return ok;
}

int wmain(int argc, wchar_t **argv) {
    if (argc == 3 && !wcscmp(argv[1], L"--check-library")) {
        HMODULE library = LoadLibraryW(argv[2]);
        if (!library)
            return 1;
        int ok = GetProcAddress(library, "vo4_p7_exports_abi_version") != NULL;
        return FreeLibrary(library) && ok ? 0 : 1;
    }
    if (argc == 4)
        return build_library_file(argv[1], argv[2], argv[3]) ? 0 : 1;
    if (argc != 1)
        return 2;
    wchar_t directory[32768], input[32768], output[32768], library_input[32768], header_path[32768];
    DWORD length = GetTempPathW(32768, directory);
    if (!length || length >= 32768 ||
        vo4_wide_format(input, 32768, L"%lsallocation-input.c", directory) < 0 ||
        vo4_wide_format(output, 32768, L"%lsallocation-output.exe", directory) < 0 ||
        vo4_wide_format(library_input, 32768, L"%lsallocation-library.c", directory) < 0 ||
        vo4_wide_format(header_path, 32768, L"%lsallocation-library.h", directory) < 0)
        return 1;
    FILE *source = _wfopen(input, L"w+b");
    if (!source)
        return 1;
    int ok = fputs("int main(void) { return 0; }\n", source) >= 0;
    unsigned allocations_count = 0;
    for (unsigned i = 0; ok && i < 6; ++i)
        ok = vo4_clang_build_executable(source, output) && !live && !invalid;
    if (ok)
        ok = run(source, output, 0, &allocations_count);
    for (unsigned failure = 1; ok && failure <= allocations_count; ++failure)
        ok = run(source, output, failure, NULL);
    if (ok)
        ok = run_in_stage(source, NULL, 0, 0, &allocations_count);
    for (unsigned failure = 1; ok && failure <= allocations_count; ++failure)
        ok = run_in_stage(source, NULL, 0, failure, NULL);
    FILE *library_source = _wfopen(library_input, L"w+b"), *library_header = _wfopen(header_path, L"w+b");
    if (!library_source || !library_header ||
        fputs("__declspec(dllexport) unsigned vo4_p4_test_value(void) { return 42; }\n",
              library_source) < 0 ||
        fputs("uint32_t vo4_p4_test_value(void);\n", library_header) < 0)
        ok = 0;
    if (ok)
        ok = run_in_stage(library_source, library_header, 0, 0, &allocations_count);
    for (unsigned failure = 1; ok && failure <= allocations_count; ++failure)
        ok = run_in_stage(library_source, library_header, 0, failure, NULL);
    if (ok && (!fseek(library_header, 0, SEEK_END) &&
               fputs("uint32_t vo4_p4_test_missing(void);\n", library_header) >= 0))
        ok = run_in_stage(library_source, library_header, 1, 0, NULL);
    else
        ok = 0;
    if (ok && (!fseek(library_source, 0, SEEK_END) &&
               fputs("__declspec(dllexport) int unlisted(void) { return 1; }\n", library_source) >= 0))
        ok = run_in_stage(library_source, library_header, 1, 0, NULL);
    else
        ok = 0;
    if (library_source && fclose(library_source))
        ok = 0;
    if (library_header && fclose(library_header))
        ok = 0;
    if (!DeleteFileW(library_input) || !DeleteFileW(header_path))
        ok = 0;
    if (fclose(source))
        ok = 0;
    if (!DeleteFileW(input) || !DeleteFileW(output))
        ok = 0;
    if (ok)
        printf("PASS Clang executable backend (%u allocation failures)\n", allocations_count);
    return ok ? 0 : 1;
}
