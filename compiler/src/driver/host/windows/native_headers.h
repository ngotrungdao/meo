#ifndef VO4_NATIVE_HEADERS_H
#define VO4_NATIVE_HEADERS_H

#include <stdio.h>
#include <wchar.h>
#include "../../toolchain/clang_windows.h"

typedef struct Vo4NativeHeaderGuard Vo4NativeHeaderGuard;

int vo4_validate_native_headers(FILE *declarations, FILE *symbols, FILE *generated_file, const wchar_t *generated,
                                const wchar_t **headers, size_t header_count, int *has_native);
int vo4_validate_clang_native_headers(FILE *declarations, FILE *symbols, FILE *generated_file,
                                      const wchar_t *generated, const wchar_t **headers, size_t header_count,
                                      int *has_native, const Vo4WindowsClang *toolchain,
                                      Vo4NativeHeaderGuard **guard);
int vo4_release_native_header_guard(Vo4NativeHeaderGuard *guard);

#endif
