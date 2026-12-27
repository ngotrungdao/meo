#ifndef MEO_UNIT_IR_POSIX_H
#define MEO_UNIT_IR_POSIX_H
#include "../../common/unit_check.h"
#include "native_include_args.h"
#include <errno.h>
#include <unistd.h>
#include <sys/wait.h>

/* Both Unix drivers pass their active compilation options. Exclude
   link-only arguments and use the selected compiler (including wrappers). */
static inline int meo_posix_unit_ir(NativeUnits units, char **args, size_t count) {
    for (MeoUnitCheck *c = units.checks; c; c = c->next) {
        if (c->prepared) continue;
        char *cmd[32] = {args[0], "-std=c99", "-S", "-emit-llvm"};
        size_t n = 4;
        for (size_t i = 1; i < count; ++i) {
            const char *a = args[i];
            if (n > 23) return 0;
            if (!strcmp(a, "-target") || !strcmp(a, "-isysroot")) {
                if (i + 1 >= count) return 0;
                cmd[n++] = args[i];
                cmd[n++] = args[++i];
            } else if (!strcmp(a, "-g") || !strcmp(a, "-O0") || !strcmp(a, "-fPIC") ||
                       !strncmp(a, "-DMEO_", 6) || !strncmp(a, "--target=", 9) ||
                       !strncmp(a, "--sysroot=", 10)) cmd[n++] = args[i];
        }
        cmd[n++] = "-x";
        cmd[n++] = "c";
        cmd[n++] = (char *)units.files[c->index];
        cmd[n++] = "-o";
        cmd[n++] = c->ir;
        cmd[n] = NULL;
        char **expanded = native_include_args(cmd, units, c->dir_start, c->dir_count);
        if (!expanded) return 0;
        pid_t child = fork();
        if (child && expanded != cmd) free(expanded);
        if (child < 0) return 0;
        if (!child) {
            execvp(cmd[0], expanded);
            _exit(127);
        }
        int status;
        pid_t done;
        do { done = waitpid(child, &status, 0); } while (done < 0 && errno == EINTR);
        if (done != child || !WIFEXITED(status) || WEXITSTATUS(status) ||
            !meo_verify_unit(c)) return 0;
    }
    return 1;
}
#endif
