#ifndef VO4_CLANG_WINDOWS_H
#define VO4_CLANG_WINDOWS_H

#include <stddef.h>
#include <wchar.h>

typedef struct {
    const wchar_t *executable, *linker, *sysroot;
} Vo4WindowsClang;

int vo4_windows_clang_toolchain(Vo4WindowsClang *toolchain, wchar_t *executable,
                                wchar_t *linker, wchar_t *sysroot, size_t capacity);
/* Free the returned block after CreateProcessW with CREATE_UNICODE_ENVIRONMENT. */
wchar_t *vo4_windows_clang_environment(void);
int vo4_windows_clang_header_command(const Vo4WindowsClang *toolchain, wchar_t *command,
                                      size_t capacity, const wchar_t *source,
                                      const wchar_t *object, int strict);
int vo4_windows_clang_executable_command(const Vo4WindowsClang *toolchain, wchar_t *command,
                                          size_t capacity, const wchar_t *source,
                                          const wchar_t *output);

#endif
