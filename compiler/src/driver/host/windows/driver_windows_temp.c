#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "driver_windows_temp.h"

int driver_windows_open_source_files(WindowsSourceFiles *files) {
    wchar_t directory[MAX_PATH];
    DWORD length = GetTempPathW(MAX_PATH, directory);
    if (length && length < MAX_PATH &&
        GetTempFileNameW(directory, L"vo4", 0, files->generated_path) &&
        GetTempFileNameW(directory, L"vod", 0, files->declaration_path) &&
        GetTempFileNameW(directory, L"vos", 0, files->symbol_path)) {
        files->generated = _wfopen(files->generated_path, L"w+b");
        files->declarations = _wfopen(files->declaration_path, L"w+b");
        files->symbols = _wfopen(files->symbol_path, L"w+b");
    }
    return files->generated && files->declarations && files->symbols;
}

int driver_windows_close_source_files(WindowsSourceFiles *files) {
    int ok = 1;
    if (files->generated && fclose(files->generated)) {
        fputs("could not close generated C file\n", stderr);
        ok = 0;
    }
    files->generated = NULL;
    if (files->declarations && fclose(files->declarations)) {
        fputs("could not close temporary declaration file\n", stderr);
        ok = 0;
    }
    files->declarations = NULL;
    if (files->symbols && fclose(files->symbols)) {
        fputs("could not close temporary symbol file\n", stderr);
        ok = 0;
    }
    files->symbols = NULL;
    if (*files->generated_path && !DeleteFileW(files->generated_path)) {
        fprintf(stderr, "could not remove temporary C file (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
    files->generated_path[0] = 0;
    if (*files->declaration_path && !DeleteFileW(files->declaration_path)) {
        fprintf(stderr, "could not remove temporary declaration file (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
    files->declaration_path[0] = 0;
    if (*files->symbol_path && !DeleteFileW(files->symbol_path)) {
        fprintf(stderr, "could not remove temporary symbol file (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
    files->symbol_path[0] = 0;
    return ok;
}
