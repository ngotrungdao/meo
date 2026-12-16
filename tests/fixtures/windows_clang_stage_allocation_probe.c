#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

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

#define malloc probe_malloc
#define calloc probe_calloc
#define free probe_free
#include "../../compiler/src/driver/host/windows/clang_staging.c"
#include "../../compiler/src/driver/host/windows/clang_temp.c"
#undef malloc
#undef calloc
#undef free

static int run(unsigned failure, unsigned *count) {
    WindowsClangSourceFiles files = {0};
    DWORD before, after;
    calls = live = invalid = 0;
    fail_at = failure;
    if (!GetProcessHandleCount(GetCurrentProcess(), &before))
        return 0;
    int opened = driver_windows_open_clang_source_files(&files);
    int closed = driver_windows_close_clang_source_files(&files);
    if (!GetProcessHandleCount(GetCurrentProcess(), &after))
        return 0;
    if (count)
        *count = calls;
    if (!!opened != !failure || !closed || live || invalid || before != after) {
        fprintf(stderr, "private source allocation failure %u: open=%d close=%d live=%u invalid=%u handles=%lu/%lu\n",
                failure, opened, closed, live, invalid, before, after);
        return 0;
    }
    return 1;
}

static int run_publish(unsigned failure, unsigned *count) {
    Vo4ClangStage *stage = NULL;
    wchar_t file_path[32768], directory[32768];
    const wchar_t *names[] = {L"library.dll"};
    DWORD before, after;
    calls = live = invalid = fail_at = 0;
    if (!GetProcessHandleCount(GetCurrentProcess(), &before) || !vo4_clang_stage_create(&stage))
        return 0;
    int ok = swprintf(file_path, 32768, L"%ls\\library.dll", vo4_clang_stage_path(stage)) >= 0;
    HANDLE file = ok ? CreateFileW(file_path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL)
                     : INVALID_HANDLE_VALUE;
    if (file == INVALID_HANDLE_VALUE || !CloseHandle(file))
        ok = 0;
    calls = 0;
    fail_at = failure;
    int published = ok && vo4_clang_stage_publish(stage, L"allocation.vo4lib", names, 1);
    if (count)
        *count = calls;
    if (!!published != !failure)
        ok = 0;
    fail_at = 0;
    if (swprintf(directory, 32768, L"%ls", vo4_clang_stage_path(stage)) < 0 ||
        swprintf(file_path, 32768, L"%ls\\library.dll", directory) < 0 ||
        (!DeleteFileW(file_path) && GetLastError() != ERROR_FILE_NOT_FOUND))
        ok = 0;
    if (!vo4_clang_stage_release(stage))
        ok = 0;
    if (published && !RemoveDirectoryW(directory))
        ok = 0;
    if (!GetProcessHandleCount(GetCurrentProcess(), &after) || live || invalid || before != after)
        ok = 0;
    if (!ok)
        fprintf(stderr, "private publication allocation failure %u\n", failure);
    return ok;
}

int main(void) {
    unsigned allocations_count;
    for (unsigned i = 0; i < 6; ++i) {
        WindowsClangSourceFiles warm = {0};
        if (!driver_windows_open_clang_source_files(&warm) || !driver_windows_close_clang_source_files(&warm))
            return 1;
    }
    if (!run(0, &allocations_count) || !allocations_count)
        return 1;
    for (unsigned failure = 1; failure <= allocations_count; ++failure)
        if (!run(failure, NULL))
            return 1;
    if (!run_publish(0, &allocations_count) || !allocations_count)
        return 1;
    for (unsigned failure = 1; failure <= allocations_count; ++failure)
        if (!run_publish(failure, NULL))
            return 1;
    printf("PASS private source staging (%u allocation failures)\n", allocations_count);
    return 0;
}
