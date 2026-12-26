#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>
#include <limits.h>
#include "../../common/package_build_internal.h"

#ifndef WC_ERR_INVALID_CHARS
#define WC_ERR_INVALID_CHARS 0x00000080
#endif
typedef DWORD (WINAPI *FinalPathFn)(HANDLE, LPWSTR, DWORD, DWORD);

wchar_t *package_join(const wchar_t *a, const wchar_t *b) {
    size_t n = wcslen(a), m = wcslen(b);
    if (n > (SIZE_MAX / sizeof(wchar_t)) - m - 2)
        return NULL;
    wchar_t *p = malloc((n + m + 2) * sizeof(*p));
    if (p) {
        wcscpy(p, a);
        if (n && p[n - 1] != L'\\')
            p[n++] = L'\\';
        wcscpy(p + n, b);
    }
    return p;
}

wchar_t *package_wide(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *p = n ? malloc((size_t)n * sizeof(*p)) : NULL;
    if (p && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, p, n)) {
        free(p);
        return NULL;
    }
    return p;
}

char *package_utf8(const wchar_t *s) {
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s, -1, NULL, 0, NULL, NULL);
    char *p = n ? malloc((size_t)n) : NULL;
    if (p && !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s, -1, p, n, NULL, NULL)) {
        free(p);
        return NULL;
    }
    return p;
}

PackagePath *package_path_from_utf8(const char *s) {
    return package_wide(s);
}

char *package_path_to_utf8(const PackagePath *s) {
    return package_utf8(s);
}

PackagePath *package_join_utf8(const PackagePath *a, const char *b) {
    PackagePath *component = package_path_from_utf8(b);
    PackagePath *result = component ? package_join(a, component) : NULL;
    free(component);
    return result;
}

int package_path_equal(const PackagePath *a, const PackagePath *b) {
    return !wcscmp(a, b);
}

static wchar_t *canonical_handle(HANDLE h, int directory) {
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    FinalPathFn final_path = kernel ? (FinalPathFn)GetProcAddress(kernel, "GetFinalPathNameByHandleW") : NULL;
    if (!final_path)
        return NULL;
    BY_HANDLE_FILE_INFORMATION info;
    wchar_t *result = NULL;
    if (GetFileInformationByHandle(h, &info) &&
        !!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == !!directory) {
        /* Most canonical paths fit in one query. A larger return value
           includes the terminator required for a second query. */
        wchar_t local[MAX_PATH];
        DWORD n = final_path(h, local, MAX_PATH, 0);
        if (n && n < 32768) {
            result = malloc(((size_t)n + 1) * sizeof(*result));
            if (result && n < MAX_PATH) {
                memcpy(result, local, ((size_t)n + 1) * sizeof(*result));
            } else if (result) {
                DWORD written = final_path(h, result, n + 1, 0);
                if (!written || written > n) {
                    free(result);
                    return NULL;
                }
            }
            if (!result) return NULL;
            if (!wcsncmp(result, L"\\\\?\\UNC\\", 8)) {
                memmove(result + 2, result + 8, (wcslen(result + 8) + 1) * sizeof(*result));
                result[0] = result[1] = L'\\';
            } else if (!wcsncmp(result, L"\\\\?\\", 4)) {
                memmove(result, result + 4, (wcslen(result + 4) + 1) * sizeof(*result));
            }
        }
    }
    return result;
}

wchar_t *package_canonical(const wchar_t *path, int directory) {
    HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, directory ? FILE_FLAG_BACKUP_SEMANTICS : 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return NULL;
    wchar_t *result = canonical_handle(h, directory);
    CloseHandle(h);
    return result;
}

int package_inside(const wchar_t *root, const wchar_t *path) {
    size_t n = wcslen(root);
    return wcsncmp(root, path, n) == 0 && path[n] == L'\\';
}

static char *read_package_file(const wchar_t *root, const wchar_t *path, int *length) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    char *text = NULL;
    LARGE_INTEGER size;
    if (root) {
        /* Validate and read the same open file, including through junctions. */
        wchar_t *actual = canonical_handle(file, 0);
        int inside = actual && package_inside(root, actual);
        free(actual);
        if (!inside) goto done;
    }
    if (GetFileSizeEx(file, &size) && size.QuadPart >= 0 && size.QuadPart <= INT_MAX - 10) {
        DWORD n = (DWORD)size.QuadPart, got;
        text = malloc((size_t)n + 1);
        if (text && (!ReadFile(file, text, n, &got, NULL) || got != n || memchr(text, 0, n))) {
            free(text);
            text = NULL;
        }
        if (text) {
            text[n] = 0;
            if (length) *length = (int)n;
        }
    }
done:
    if (!CloseHandle(file)) {
        free(text);
        text = NULL;
    }
    return text;
}

char *package_read_file(const wchar_t *path, int *length) {
    return read_package_file(NULL, path, length);
}

char *package_read_inside(const wchar_t *root, const wchar_t *path, int *length) {
    return read_package_file(root, path, length);
}

int package_relative_path(const wchar_t *p) {
    return *p && *p != L'\\' && *p != L'/' && !wcschr(p, L':');
}


int package_replace_source(const wchar_t *path, const char *before, const char *after) {
    size_t cap = wcslen(path)+48;
    wchar_t *tmp = malloc(cap * sizeof(*tmp));
    if (!tmp) return 0;
    swprintf(tmp, cap, L"%ls.fmt.%lu.tmp", path, (unsigned long)GetCurrentProcessId());
    HANDLE file = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) { free(tmp); return 0; }
    size_t length = strlen(after);
    DWORD written = 0;
    int ok = length <= MAXDWORD && WriteFile(file, after, (DWORD)length, &written, NULL) &&
             written == length && FlushFileBuffers(file);
    if (!CloseHandle(file)) ok = 0;
    char *current = ok ? package_read_file(path, NULL) : NULL;
    ok = current && !strcmp(current, before) &&
         MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) DeleteFileW(tmp);
    free(current);
    free(tmp);
    return ok;
}
