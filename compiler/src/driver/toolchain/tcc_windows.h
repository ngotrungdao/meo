#ifndef VO4_TCC_WINDOWS_H
#define VO4_TCC_WINDOWS_H

#include <stddef.h>
#include <wchar.h>

typedef struct {
    const wchar_t *executable;
    const wchar_t *c_standard;
} Vo4WindowsCToolchain;

typedef enum {
    VO4_WINDOWS_RUNTIME_CRT1,
    VO4_WINDOWS_RUNTIME_MSVCRT,
    VO4_WINDOWS_RUNTIME_KERNEL32,
    VO4_WINDOWS_RUNTIME_LIBTCC1,
    VO4_WINDOWS_RUNTIME_DLLCRT1,
    VO4_WINDOWS_RUNTIME_COUNT
} Vo4WindowsRuntimeFile;

int vo4_windows_c_toolchain(Vo4WindowsCToolchain *toolchain, wchar_t *path, size_t capacity);
const wchar_t *vo4_windows_runtime_name(Vo4WindowsRuntimeFile file);
int vo4_windows_runtime_path(wchar_t *path, size_t capacity, Vo4WindowsRuntimeFile file);
int vo4_windows_header_command(const Vo4WindowsCToolchain *toolchain, wchar_t *command, size_t capacity,
                               const wchar_t *source, const wchar_t *object, int strict);
int vo4_windows_executable_command(const Vo4WindowsCToolchain *toolchain, wchar_t *command, size_t capacity,
                                   const wchar_t *source, const wchar_t *output,
                                   const wchar_t **libraries, size_t library_count,
                                   const wchar_t **runtime, int native);

#endif
