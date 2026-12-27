#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ntsecapi.h>
#include <sddl.h>
#include <fcntl.h>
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

/* Create the wrapper with a private ACL even if TEMP is a shared directory.
   The handle passes to the descriptor, then to the returned binary stream. */
FILE *package_open_unit(PackagePath **path) {
    *path = NULL;
    wchar_t temp[32768];
    DWORD length = GetTempPathW(32768, temp);
    unsigned char random[16];
    if (!length || length >= 32768 || !RtlGenRandom(random, sizeof(random)))
        return NULL;
    static const wchar_t digits[] = L"0123456789abcdef";
    wchar_t name[sizeof "meo-unit-.c" + sizeof(random) * 2] = L"meo-unit-";
    wchar_t *end = name + wcslen(name);
    for (size_t i = 0; i < sizeof(random); ++i) {
        *end++ = digits[random[i] >> 4];
        *end++ = digits[random[i] & 15];
    }
    wcscpy(end, L".c");
    wchar_t *unit = package_join(temp, name);
    PSECURITY_DESCRIPTOR security = NULL;
    if (!unit || !ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:P(A;;FA;;;OW)(A;;FA;;;SY)", SDDL_REVISION_1, &security, NULL)) {
        free(unit);
        return NULL;
    }
    SECURITY_ATTRIBUTES attributes = {sizeof(attributes), security, FALSE};
    HANDLE handle = CreateFileW(unit, GENERIC_WRITE | FILE_READ_ATTRIBUTES, 0,
                                &attributes, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, NULL);
    LocalFree(security);
    FILE *file = NULL;
    if (handle != INVALID_HANDLE_VALUE) {
        wchar_t *canonical = canonical_handle(handle, 0);
        int fd = canonical ? _open_osfhandle((intptr_t)handle, _O_BINARY | _O_WRONLY) : -1;
        if (fd >= 0) file = _fdopen(fd, "wb");
        if (file) {
            *path = canonical;
        } else {
            if (fd >= 0 ? _close(fd) : !CloseHandle(handle))
                fputs("cannot close staged C unit\n", stderr);
            if (!DeleteFileW(unit)) fputs("cannot remove staged C unit\n", stderr);
            free(canonical);
        }
    }
    free(unit);
    return file;
}

int package_remove_unit(PackagePath *path) {
    return DeleteFileW(path) != 0;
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
