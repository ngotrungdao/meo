#ifndef MEO_WINDOWS_ARCHIVE_CAPTURE_H
#define MEO_WINDOWS_ARCHIVE_CAPTURE_H
#include "../../native/archive/archive_plan.h"
#include "../../target/target.h"

typedef struct {
    LibraryIdentity *ids;
    size_t count, capacity;
    wchar_t *base;
    size_t length;
} ArWindows;

static int ar_windows_seen(const ArWindows *state, const BY_HANDLE_FILE_INFORMATION *info) {
    for (size_t i = 0; i < state->count; ++i)
        if (state->ids[i].volume == info->dwVolumeSerialNumber &&
            state->ids[i].high == info->nFileIndexHigh && state->ids[i].low == info->nFileIndexLow)
            return 1;
    return 0;
}

static int ar_windows_read(void *context, const char *path, size_t expected, size_t budget,
                           unsigned char **out, size_t *size) {
    ArWindows *state = context;
    wchar_t *name = state->base;
    wchar_t *resolved = name + 32768;
    HANDLE file = INVALID_HANDLE_VALUE;
    BY_HANDLE_FILE_INFORMATION info;
    int ok = 0;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, name + state->length,
                             (int)(32768 - state->length)))
        return 0;
    for (wchar_t *p = name + state->length; *p; ++p) {
        if (*p != L'/')
            continue;
        *p = 0;
        DWORD attrs = GetFileAttributesW(name);
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) ||
            !(attrs & FILE_ATTRIBUTE_DIRECTORY))
            return 0;
        *p = L'\\';
    }
    file = CreateFileW(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                       FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (file == INVALID_HANDLE_VALUE || GetFileType(file) != FILE_TYPE_DISK ||
        !GetFileInformationByHandle(file, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        info.nNumberOfLinks != 1 || (!info.nFileIndexHigh && !info.nFileIndexLow) ||
        info.nFileSizeHigh || !info.nFileSizeLow || info.nFileSizeLow > budget ||
        (expected && expected != info.nFileSizeLow) || ar_windows_seen(state, &info))
        goto done;
    DWORD actual = GetFinalPathNameByHandleW(file, resolved, 32768, FILE_NAME_NORMALIZED);
    if (!actual || actual >= 32768 || wcscmp(name, resolved))
        goto done;
    if (state->count == state->capacity) {
        size_t cap = state->capacity ? state->capacity * 2 : 8;
        if (cap <= state->capacity || cap > SIZE_MAX / sizeof(*state->ids))
            goto done;
        LibraryIdentity *grown = realloc(state->ids, cap * sizeof(*state->ids));
        if (!grown)
            goto done;
        state->ids = grown;
        state->capacity = cap;
    }
    *size = info.nFileSizeLow;
    *out = malloc(*size);
    if (!*out)
        goto done;
    for (size_t pos = 0; pos < *size;) {
        DWORD n = *size - pos > 65536 ? 65536 : (DWORD)(*size - pos), got;
        if (!ReadFile(file, *out + pos, n, &got, NULL) || got != n)
            goto done;
        pos += got;
    }
    state->ids[state->count++] = (LibraryIdentity){info.dwVolumeSerialNumber,
                                                   info.nFileIndexHigh, info.nFileIndexLow, NULL};
    ok = 1;
done:
    if (file != INVALID_HANDLE_VALUE && !CloseHandle(file))
        ok = 0;
    return ok;
}

static int ar_check_windows(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    MeoNativeLibraryInfo info;
    return meo_windows_clang_target()->inspect_library(data, size, symbols, &info) && !info.dynamic;
}

static int ar_windows_at(void *file, uint64_t offset, unsigned char *data, size_t size) {
    LARGE_INTEGER pos;
    DWORD got;
    pos.QuadPart = (LONGLONG)offset;
    return pos.QuadPart >= 0 && SetFilePointerEx(file, pos, NULL, FILE_BEGIN) &&
           ReadFile(file, data, (DWORD)size, &got, NULL) && got == size;
}

static int ar_windows_write(void *file, const unsigned char *bytes, size_t n) {
    DWORD written;
    return WriteFile(file, bytes, (DWORD)n, &written, NULL) && written == n;
}

static unsigned char *ar_windows_finish(void *file, size_t n) {
    LARGE_INTEGER size;
    if (!FlushFileBuffers(file) || !GetFileSizeEx(file, &size) || size.QuadPart != (LONGLONG)n)
        return NULL;
    HANDLE map = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!map)
        return NULL;
    unsigned char *view = MapViewOfFile(map, FILE_MAP_READ, 0, 0, n);
    if (!CloseHandle(map)) {
        if (view)
            UnmapViewOfFile(view);
        return NULL;
    }
    return view;
}

/* The caller holds an exclusive-against-write handle throughout capture.
   The mapping borrows that handle, the normalized image outlives both. */
static int ar_windows_prepare(ArWindows *state, HANDLE file, const wchar_t *path,
                              const BY_HANDLE_FILE_INFORMATION *info,
                              HANDLE output, int *staged) {
    size_t size = (size_t)info->nFileSizeHigh << 32 | info->nFileSizeLow;
    if (size < 8)
        return 1;
    if (size > AR_BYTES) {
        LARGE_INTEGER start = {0};
        if (!ar_large_ordinary(file, size, ar_windows_at) ||
            !SetFilePointerEx(file, start, NULL, FILE_BEGIN)) {
            fprintf(stderr, "invalid archive or expanded archive budget exceeded: '%ls'\n", path);
            return 0;
        }
        return 1;
    }
    HANDLE map = CreateFileMappingW(file, NULL, PAGE_READONLY, 0, 0, NULL);
    if (!map)
        return 0;
    const unsigned char *data = MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
    ArBytes bytes = {data, size};
    int ok = data != NULL;
    if (ok && ar_extended(bytes)) {
        DWORD attrs = GetFileAttributesW(path);
        if (!state->base)
            state->base = malloc(65536 * sizeof(*state->base));
        DWORD n = state->base ? GetFinalPathNameByHandleW(file, state->base, 32768, FILE_NAME_NORMALIZED) : 0;
        wchar_t *slash = n && n < 32768 ? wcsrchr(state->base, L'\\') : NULL;
        ok = slash && attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT) &&
             info->nNumberOfLinks == 1;
        if (ok) {
            state->length = (size_t)(slash - state->base) + 1;
            ArStage stage = {output, ar_windows_write, ar_windows_finish, NULL, 0};
            ok = ar_normalize(bytes, 0, state, ar_windows_read, ar_check_windows, &stage);
            if (stage.view && !UnmapViewOfFile(stage.view))
                ok = 0;
            *staged = ok;
        }
        if (!ok)
            fprintf(stderr, "invalid thin archive or unsupported archive '%ls'\n", path);
    }
    if (data && !UnmapViewOfFile(data))
        ok = 0;
    if (!CloseHandle(map))
        ok = 0;
    return ok;
}
#endif
