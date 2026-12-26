#ifndef MEO_DEBUG_FILES_H
#define MEO_DEBUG_FILES_H

#include <windows.h>
#include <stdlib.h>
#include <stdio.h>

static inline wchar_t *wide_from_utf8(const char *text) {
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    wchar_t *result = length > 0 ? malloc((size_t)length * sizeof(*result)) : NULL;
    if (result && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, result, length) <= 0) {
        free(result);
        result = NULL;
    }
    return result;
}

static inline FILE *meo_debug_open_utf8(const char *path) {
    wchar_t *wide = wide_from_utf8(path);
    FILE *file = wide ? _wfopen(wide, L"rb") : NULL;
    free(wide);
    return file;
}

#endif
