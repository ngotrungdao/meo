#define _POSIX_C_SOURCE 200809L
#include "../../test/test_process.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int cancelled_after(int timeout) {
    struct pollfd input = {STDIN_FILENO, POLLIN, 0};
    int ready;
    do {
        ready = poll(&input, 1, timeout);
    } while (ready < 0 && errno == EINTR);
    return ready != 0;
}

int meo_test_cancel_requested(void) {
    return cancelled_after(0);
}

int meo_test_run(const char *path, const char *index, int cancellable, int *cancelled) {
    pid_t child = fork();
    if (child < 0) {
        fprintf(stderr, "meo test: cannot start test executable: %s\n", strerror(errno));
        return -1;
    }
    if (!child) {
        if (index && dup2(STDERR_FILENO, STDOUT_FILENO) < 0)
            _exit(127);
        if (cancellable) {
            int input = open("/dev/null", O_RDONLY);
            if (setpgid(0, 0) || input < 0 || dup2(input, STDIN_FILENO) < 0)
                _exit(127);
            if (input != STDIN_FILENO)
                close(input);
        }
        char *arguments[] = {(char *)path, (char *)index, NULL};
        execv(path, arguments);
        fprintf(stderr, "meo test: cannot execute '%s': %s\n", path, strerror(errno));
        _exit(127);
    }
    int child_status = 0;
    for (;;) {
        pid_t result = waitpid(child, &child_status, cancellable ? WNOHANG : 0);
        if (result == child)
            break;
        if (!result) {
            if (cancelled_after(25)) {
                *cancelled = 1;
                /* Also cover cancellation before the child established its group. */
                if (kill(-child, SIGKILL))
                    kill(child, SIGKILL);
                cancellable = 0;
            }
            continue;
        }
        if (errno == EINTR)
            continue;
        fprintf(stderr, "meo test: cannot wait for test executable: %s\n", strerror(errno));
        return -1;
    }
    if (WIFEXITED(child_status))
        return WEXITSTATUS(child_status);
    if (WIFSIGNALED(child_status))
        return 128 + WTERMSIG(child_status);
    return -1;
}
