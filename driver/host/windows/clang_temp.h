#ifndef MEO_WINDOWS_CLANG_TEMP_H
#define MEO_WINDOWS_CLANG_TEMP_H

#include <stdio.h>
#include <wchar.h>
#include "clang_staging.h"

typedef struct {
    MeoClangStage *stage;
    wchar_t *paths[3];
    FILE *streams[3];
    int created[3];
} WindowsClangSourceFiles;

int driver_windows_open_clang_source_files(WindowsClangSourceFiles *files);
int driver_windows_close_clang_source_files(WindowsClangSourceFiles *files);

#endif
