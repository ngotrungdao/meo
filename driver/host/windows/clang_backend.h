#ifndef VO4_WINDOWS_CLANG_BACKEND_H
#define VO4_WINDOWS_CLANG_BACKEND_H

#include <stdio.h>
#include <wchar.h>
#include "../../common/package_plan.h"
#include "clang_staging.h"
#include "native_libraries.h"

int vo4_clang_build_executable(FILE *source, const wchar_t *destination);
int vo4_clang_build_executable_profile(FILE *source, const wchar_t *destination,
                                      Vo4BuildProfile profile);
int vo4_clang_build_native_executable(FILE *source, const wchar_t *destination,
                                      Vo4NativeSnapshots *snapshots);
int vo4_clang_build_native_executable_profile(FILE *source, const wchar_t *destination,
                                             Vo4NativeSnapshots *snapshots,
                                             Vo4BuildProfile profile);
int vo4_clang_build_executable_in_stage(FILE *source, Vo4ClangStage *destination_stage);
int vo4_clang_build_executable_in_stage_profile(FILE *source, Vo4ClangStage *destination_stage,
                                               Vo4BuildProfile profile);
/* The DLL is written under its final name so linked consumers load that name. */
int vo4_clang_build_library_in_stage(FILE *source, FILE *header, Vo4ClangStage *destination_stage,
                                     const wchar_t *library_name, Vo4NativeSnapshots *snapshots);

#endif
