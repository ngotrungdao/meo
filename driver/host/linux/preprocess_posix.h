#ifndef MEO_PREPROCESS_POSIX_H
#define MEO_PREPROCESS_POSIX_H
#include "../../toolchain/clang_linux.h"
#include "native_include_args.h"
#include <errno.h>
#include <unistd.h>
#include <sys/wait.h>

int package_preprocess_native(const char *input, const char *output,
                              NativeUnits units, size_t first, size_t count, NativeMode mode) {
    char *cmd[13] = {(char *)meo_posix_clang_executable(), "-std=c99",
                     mode == MEO_INLINE_ADAPTER ? "-E" : "-S",
                     mode == MEO_INLINE_ADAPTER ? "-dI" : "-emit-llvm",
                     "-x", "c", (char *)input, "-o", (char *)output};
    if (mode == MEO_UNIT_LIBRARY_IR) {
#ifdef __APPLE__
        cmd[9] = "-DMEO_LIBRARY_RUNTIME";
        cmd[10] = "-fvisibility=hidden";
#else
        cmd[9] = "-fPIC";
#endif
    } else if (mode == MEO_UNIT_DEBUG_IR) {
        cmd[9] = "-g";
        cmd[10] = "-O0";
#ifdef __APPLE__
        cmd[11] = "-DMEO_RUNTIME_VALIDATE";
#endif
    }
    if (!cmd[0]) return 0;
    char **args = native_include_args(cmd, units, first, count);
    if (!args) return 0;
    pid_t child = fork();
    if (!child) {
        execvp(args[0], args);
        _exit(127);
    }
    if (args != cmd) free(args);
    if (child < 0) return 0;
    int status;
    while (waitpid(child, &status, 0) < 0)
        if (errno != EINTR) return 0;
    return WIFEXITED(status) && !WEXITSTATUS(status);
}
#endif
