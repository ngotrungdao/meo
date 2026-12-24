#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "clang_temp.h"
#include "wide_format.h"

int driver_windows_open_clang_source_files(WindowsClangSourceFiles *files) {
    static const wchar_t *names[] = {L"generated.c", L"declarations.c", L"symbols.txt"};
    if (!files || !vo4_clang_stage_create(&files->stage))
        return 0;
    const wchar_t *root = vo4_clang_stage_path(files->stage);
    size_t root_length = wcslen(root);
    for (size_t i = 0; i < 3; ++i) {
        size_t length = root_length + wcslen(names[i]) + 2;
        if (length < root_length || length > SIZE_MAX / sizeof(wchar_t) ||
            !(files->paths[i] = malloc(length * sizeof(wchar_t))) ||
            vo4_wide_format(files->paths[i], length, L"%ls\\%ls", root, names[i]) < 0)
            goto fail;
        HANDLE file = CreateFileW(files->paths[i], GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ,
                                  NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE)
            goto fail;
        files->created[i] = 1;
        int descriptor = _open_osfhandle((intptr_t)file, _O_BINARY | _O_RDWR);
        if (descriptor == -1) {
            if (!CloseHandle(file))
                fputs("cannot close secure source file handle\n", stderr);
            goto fail;
        }
        files->streams[i] = _fdopen(descriptor, "r+b");
        if (!files->streams[i]) {
            if (_close(descriptor))
                fputs("cannot close secure source file descriptor\n", stderr);
            goto fail;
        }
    }
    return 1;
fail:
    fputs("cannot prepare secure compiler source files\n", stderr);
    return 0;
}

int driver_windows_close_clang_source_files(WindowsClangSourceFiles *files) {
    if (!files)
        return 1;
    int ok = 1;
    for (size_t i = 0; i < 3; ++i) {
        if (files->streams[i] && fclose(files->streams[i])) {
            fputs("cannot close secure compiler source file\n", stderr);
            ok = 0;
        }
        files->streams[i] = NULL;
        if (files->created[i] && !DeleteFileW(files->paths[i])) {
            fprintf(stderr, "cannot remove secure compiler source file (Windows error %lu)\n", GetLastError());
            ok = 0;
        }
        files->created[i] = 0;
        free(files->paths[i]);
        files->paths[i] = NULL;
    }
    if (!vo4_clang_stage_release(files->stage))
        ok = 0;
    files->stage = NULL;
    return ok;
}
