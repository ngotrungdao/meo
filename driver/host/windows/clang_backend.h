#ifndef MEO_WINDOWS_CLANG_BACKEND_H
#define MEO_WINDOWS_CLANG_BACKEND_H

#include <stdio.h>
#include <wchar.h>
#include "../../common/package_plan.h"
#include "clang_staging.h"
#include "native_libraries.h"

int meo_clang_build_executable(FILE *source, const wchar_t *destination);
int meo_clang_build_executable_profile(FILE *source, const wchar_t *destination,
                                      MeoBuildProfile profile);
int meo_clang_build_native_executable(FILE *source, const wchar_t *destination,
                                      MeoNativeSnapshots *snapshots);
int meo_clang_build_native_executable_profile(FILE *source, const wchar_t *destination,
                                             MeoNativeSnapshots *snapshots,
                                             MeoBuildProfile profile);
int meo_clang_build_executable_in_stage(FILE *source, MeoClangStage *destination_stage);
int meo_clang_build_executable_in_stage_profile(FILE *source, MeoClangStage *destination_stage,
                                               MeoBuildProfile profile);
/* The DLL is written under its final name so linked consumers load that name. */
int meo_clang_build_library_in_stage(FILE *source, FILE *header, MeoClangStage *destination_stage,
                                     const wchar_t *library_name, MeoNativeSnapshots *snapshots);

#endif
