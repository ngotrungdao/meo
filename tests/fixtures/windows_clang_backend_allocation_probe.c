#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "../../compiler/src/driver/toolchain/clang_windows.h"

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
#define free probe_free
#define vo4_windows_clang_toolchain probe_toolchain
#include "../../compiler/src/driver/host/windows/clang_staging.c"
#include "../../compiler/src/driver/host/windows/clang_backend.c"
#undef vo4_windows_clang_toolchain
#undef malloc
#undef calloc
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

static int run_in_stage(FILE *source, unsigned failure, unsigned *count) {
    Vo4ClangStage *stage = NULL;
    wchar_t output[32768] = L"";
    DWORD before, after;
    calls = live = invalid = fail_at = 0;
    if (!GetProcessHandleCount(GetCurrentProcess(), &before) || !vo4_clang_stage_create(&stage))
        return 0;
    int ok = vo4_wide_format(output, 32768, L"%ls\\output.exe", vo4_clang_stage_path(stage)) >= 0;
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
    int built = ok && vo4_clang_build_executable_in_stage(source, stage);
    if (count)
        *count = calls;
    if (!!built != !failure || live != stage_live || invalid)
        ok = 0;
    if (failure && ok) {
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

int main(void) {
    wchar_t directory[32768], input[32768], output[32768];
    DWORD length = GetTempPathW(32768, directory);
    if (!length || length >= 32768 ||
        vo4_wide_format(input, 32768, L"%lsallocation-input.c", directory) < 0 ||
        vo4_wide_format(output, 32768, L"%lsallocation-output.exe", directory) < 0)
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
        ok = run_in_stage(source, 0, &allocations_count);
    for (unsigned failure = 1; ok && failure <= allocations_count; ++failure)
        ok = run_in_stage(source, failure, NULL);
    if (fclose(source))
        ok = 0;
    if (!DeleteFileW(input) || !DeleteFileW(output))
        ok = 0;
    if (ok)
        printf("PASS Clang executable backend (%u allocation failures)\n", allocations_count);
    return ok ? 0 : 1;
}
