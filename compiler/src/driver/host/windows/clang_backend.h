#ifndef VO4_WINDOWS_CLANG_BACKEND_H
#define VO4_WINDOWS_CLANG_BACKEND_H

#include <stdio.h>
#include <wchar.h>
#include "clang_staging.h"

int vo4_clang_build_executable(FILE *source, const wchar_t *destination);
int vo4_clang_build_executable_in_stage(FILE *source, Vo4ClangStage *destination_stage);

#endif
