#ifndef MEO_NATIVE_HEADERS_H
#define MEO_NATIVE_HEADERS_H

#include <stdio.h>
#include <wchar.h>
#include "../../toolchain/clang_windows.h"

typedef struct MeoNativeHeaderGuard MeoNativeHeaderGuard;

int meo_validate_clang_native_headers(FILE *declarations, FILE *symbols, FILE *generated_file,
                                      const wchar_t *generated, const wchar_t **headers, size_t header_count,
                                      int *has_native, const MeoWindowsClang *toolchain,
                                      MeoNativeHeaderGuard **guard);
int meo_release_native_header_guard(MeoNativeHeaderGuard *guard);

#endif
