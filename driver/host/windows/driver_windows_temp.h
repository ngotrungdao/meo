#ifndef VO4_DRIVER_WINDOWS_TEMP_H
#define VO4_DRIVER_WINDOWS_TEMP_H

#include <windows.h>
#include <stdio.h>

typedef struct {
    wchar_t generated_path[MAX_PATH];
    wchar_t declaration_path[MAX_PATH];
    wchar_t symbol_path[MAX_PATH];
    FILE *generated;
    FILE *declarations;
    FILE *symbols;
} WindowsSourceFiles;

int driver_windows_open_source_files(WindowsSourceFiles *files);
int driver_windows_close_source_files(WindowsSourceFiles *files);

#endif
