#ifndef VO4_TCC_WINDOWS_H
#define VO4_TCC_WINDOWS_H

#include <stddef.h>
#include <wchar.h>

typedef struct {
    const wchar_t *executable;
    const wchar_t *c_standard;
} Vo4WindowsCToolchain;

int vo4_windows_c_toolchain(Vo4WindowsCToolchain *toolchain, wchar_t *path, size_t capacity);

#endif
