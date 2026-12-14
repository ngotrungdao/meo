#include "host/windows/driver_windows_temp.h"
#include <wchar.h>

static int fail_directory, fail_create, fail_open, fail_close, fail_delete;
static int creates, opens, closes, deletes;
static const wchar_t *const paths[] = {
    L"vo4-temp-probe-1.tmp", L"vo4-temp-probe-2.tmp", L"vo4-temp-probe-3.tmp"
};

static DWORD probe_temp_path(DWORD size, wchar_t *path) {
    if (fail_directory == 1)
        return 0;
    if (fail_directory == 2)
        return size;
    wcscpy(path, L".\\");
    return 2;
}

static UINT probe_temp_file(const wchar_t *directory, const wchar_t *prefix,
                            UINT unique, wchar_t *path) {
    FILE *stream;
    (void)directory;
    (void)prefix;
    (void)unique;
    if (++creates == fail_create)
        return 0;
    wcscpy(path, paths[creates - 1]);
    stream = _wfopen(path, L"w+b");
    if (!stream)
        return 0;
    return fclose(stream) ? 0 : (UINT)creates;
}

static FILE *probe_wfopen(const wchar_t *path, const wchar_t *mode) {
    if (++opens == fail_open)
        return NULL;
    return _wfopen(path, mode);
}

static int probe_fclose(FILE *stream) {
    int result = fclose(stream);
    return ++closes == fail_close ? EOF : result;
}

static BOOL probe_delete(const wchar_t *path) {
    if (++deletes == fail_delete) {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return DeleteFileW(path);
}

#define GetTempPathW probe_temp_path
#define GetTempFileNameW probe_temp_file
#define _wfopen probe_wfopen
#define fclose probe_fclose
#define DeleteFileW probe_delete
#include "../../compiler/src/driver/host/windows/driver_windows_temp.c"
#undef GetTempPathW
#undef GetTempFileNameW
#undef _wfopen
#undef fclose
#undef DeleteFileW

static int run_case(int directory, int create, int open, int close, int deletion) {
    WindowsSourceFiles files = {0};
    int opened, closed, expected_files;
    fail_directory = directory;
    fail_create = create;
    fail_open = open;
    fail_close = close;
    fail_delete = deletion;
    creates = opens = closes = deletes = 0;
    opened = driver_windows_open_source_files(&files);
    expected_files = directory ? 0 : (create ? create - 1 : 3);
    if (!!opened != !(directory || create || open)) {
        fprintf(stderr, "unexpected open result: directory=%d create=%d open=%d creates=%d opens=%d\n",
                directory, create, open, creates, opens);
        return 0;
    }
    closed = driver_windows_close_source_files(&files);
    if (!!closed != !(close || deletion) || deletes != expected_files ||
        closes != (expected_files == 3 ? 3 - !!open : 0) ||
        files.generated || files.declarations || files.symbols ||
        *files.generated_path || *files.declaration_path || *files.symbol_path) {
        fprintf(stderr, "unexpected cleanup: close=%d delete=%d closed=%d closes=%d deletes=%d expected=%d\n",
                close, deletion, closed, closes, deletes, expected_files);
        return 0;
    }
    for (int i = 1; i <= expected_files; ++i) {
        wchar_t path[MAX_PATH];
        DWORD attributes;
        wcscpy(path, paths[i - 1]);
        attributes = GetFileAttributesW(path);
        if (i == deletion) {
            if (attributes == INVALID_FILE_ATTRIBUTES || !DeleteFileW(path)) {
                fprintf(stderr, "injected deletion failure did not leave file %d\n", i);
                return 0;
            }
        } else if (attributes != INVALID_FILE_ATTRIBUTES) {
            fprintf(stderr, "temporary file %d remains\n", i);
            return 0;
        }
    }
    return driver_windows_close_source_files(&files);
}

int main(void) {
    if (!run_case(0, 0, 0, 0, 0) ||
        !run_case(1, 0, 0, 0, 0) || !run_case(2, 0, 0, 0, 0))
        return 1;
    for (int i = 1; i <= 3; ++i) {
        if (!run_case(0, i, 0, 0, 0) || !run_case(0, 0, i, 0, 0) ||
            !run_case(0, 0, 0, i, 0) || !run_case(0, 0, 0, 0, i)) {
            fprintf(stderr, "Windows temporary source files failure case %d failed\n", i);
            return 1;
        }
    }
    return 0;
}
