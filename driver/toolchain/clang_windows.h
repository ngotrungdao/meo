#ifndef VO4_CLANG_WINDOWS_H
#define VO4_CLANG_WINDOWS_H

#include "../common/package_plan.h"
#include <stddef.h>
#include <wchar.h>

typedef struct {
    const wchar_t *executable, *linker, *sysroot;
} Vo4WindowsClang;

int vo4_windows_compiler_directory(wchar_t *root, size_t capacity);
int vo4_windows_clang_toolchain(Vo4WindowsClang *toolchain, wchar_t *executable,
                                wchar_t *linker, wchar_t *sysroot, size_t capacity);
/* Free the returned block after CreateProcessW with CREATE_UNICODE_ENVIRONMENT. */
wchar_t *vo4_windows_clang_environment(void);
int vo4_windows_clang_witness_marker(unsigned char marker[32], char *prefix, size_t capacity);
int vo4_windows_clang_run(const wchar_t *executable, wchar_t *command,
                          const wchar_t *directory, unsigned long *status);
int vo4_windows_clang_header_command(const Vo4WindowsClang *toolchain, wchar_t *command,
                                      size_t capacity, const wchar_t *source,
                                      const wchar_t *object, int strict);
int vo4_windows_clang_header_arity_command(const Vo4WindowsClang *toolchain, wchar_t *command,
                                            size_t capacity, const wchar_t *source,
                                            const wchar_t *object);
int vo4_windows_clang_dependencies_command(const Vo4WindowsClang *toolchain, wchar_t *command,
                                           size_t capacity, const wchar_t *source,
                                           const wchar_t *dependencies);
int vo4_windows_clang_generated_command(const Vo4WindowsClang *toolchain, wchar_t *command,
                                         size_t capacity, const wchar_t *source,
                                         const wchar_t *object, int library);
int vo4_windows_clang_generated_command_profile(const Vo4WindowsClang *toolchain, wchar_t *command,
                                                size_t capacity, const wchar_t *source,
                                                const wchar_t *object, int library,
                                                Vo4BuildProfile profile);
int vo4_windows_clang_executable_command(const Vo4WindowsClang *toolchain, wchar_t *command,
                                          size_t capacity, const wchar_t *source,
                                          const wchar_t *output);
int vo4_windows_clang_executable_command_profile(const Vo4WindowsClang *toolchain, wchar_t *command,
                                                 size_t capacity, const wchar_t *source,
                                                 const wchar_t *output, Vo4BuildProfile profile);
int vo4_windows_clang_native_command(const Vo4WindowsClang *toolchain, wchar_t *command,
                                     size_t capacity, const wchar_t *object, const wchar_t *witness,
                                     const wchar_t *const *libraries, size_t count,
                                     const wchar_t *output, int library, int winsock);

#endif
