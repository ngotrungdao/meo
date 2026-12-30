#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <sys/syscall.h>
#include <sys/wait.h>
#endif

extern int pipe2(int fds[2], int flags);

static int tracked[16];
static int pipes_created;
static int close_failed;
static int write_interrupted;

static int process_fault(const char *name) {
    const char *selected = getenv("MEO_PROCESS_FAULT");
    return selected && !strcmp(selected, name);
}

static int probe_process_pipe(int fds[2], int flags) {
    ++pipes_created;
    if ((pipes_created == 1 && process_fault("pipe1")) ||
        (pipes_created == 2 && process_fault("pipe2")) ||
        (pipes_created == 3 && process_fault("pipe3")) ||
        (pipes_created == 4 && process_fault("report-pipe"))) {
        errno = EMFILE;
        return -1;
    }
#ifdef __APPLE__
    (void)flags;
    if (pipe(fds))
#else
    if (pipe2(fds, flags))
#endif
        return -1;
    tracked[(pipes_created - 1) * 2] = fds[0] + 1;
    tracked[(pipes_created - 1) * 2 + 1] = fds[1] + 1;
    return 0;
}

static int probe_process_close(int fd) {
    int owned = 0;
    for (size_t i = 0; i < sizeof(tracked) / sizeof(tracked[0]); ++i)
        if (tracked[i] == fd + 1) {
            tracked[i] = 0;
            owned = 1;
        }
    int status = close(fd);
    if (owned && !status && !close_failed && process_fault("close")) {
        close_failed = 1;
        errno = EIO;
        return -1;
    }
    return status;
}

static ssize_t probe_process_write(int fd, const void *buffer, size_t count) {
    /* Only the parent end of the first pipe is child stdin. Console and
       reactor writes must remain available to report the injected error. */
    if (fd + 1 != tracked[1]) return write(fd, buffer, count);
    if (process_fault("write-zero"))
        return 0;
    if (process_fault("write-again")) {
        errno = EAGAIN;
        return -1;
    }
    if (process_fault("write-interrupted") && !write_interrupted++) {
        errno = EINTR;
        return -1;
    }
    return write(fd, buffer, count);
}

static int probe_process_spawn(pid_t *pid, const char *path, const posix_spawn_file_actions_t *actions,
                               const posix_spawnattr_t *attributes, char *const argv[], char *const env[]) {
    if (process_fault("spawn")) {
        *pid = getpid();
        return EACCES;
    }
#ifdef __APPLE__
    return posix_spawn(pid, path, actions, attributes, argv, env);
#else
    return posix_spawnp(pid, path, actions, attributes, argv, env);
#endif
}

static int probe_process_fcntl(int fd, int command, ...) {
    if (process_fault("fcntl") && (tracked[0] == fd + 1 || tracked[1] == fd + 1)) {
        errno = EIO;
        return -1;
    }
#ifdef __APPLE__
    if (command == F_GETNOSIGPIPE) return fcntl(fd, command);
#endif
    if (command == F_GETFL || command == F_GETFD)
        return fcntl(fd, command);
    va_list arguments;
    va_start(arguments, command);
    int value = va_arg(arguments, int);
    va_end(arguments);
    return fcntl(fd, command, value);
}

static int probe_actions_init(posix_spawn_file_actions_t *actions) {
    return process_fault("actions-init") ? ENOMEM : posix_spawn_file_actions_init(actions);
}

static int probe_actions_dup(posix_spawn_file_actions_t *actions, int from, int to) {
    return process_fault("actions-dup") ? EACCES : posix_spawn_file_actions_adddup2(actions, from, to);
}

static int probe_actions_destroy(posix_spawn_file_actions_t *actions) {
    int status = posix_spawn_file_actions_destroy(actions);
    return !status && process_fault("actions-destroy") ? EIO : status;
}

#ifdef __ANDROID__
static pid_t probe_android_fork(void) {
    if (process_fault("fork")) { errno = EAGAIN; return -1; }
    return fork();
}

static long probe_android_syscall(long number, ...) {
    if (process_fault("close-range")) { errno = ENOSYS; return -1; }
    va_list arguments;
    va_start(arguments, number);
    unsigned int first = va_arg(arguments, unsigned int);
    unsigned int last = va_arg(arguments, unsigned int);
    unsigned int flags = va_arg(arguments, unsigned int);
    va_end(arguments);
    return syscall(number, first, last, flags);
}

static int probe_android_dup2(int from, int to) {
    if (process_fault("dup2")) { errno = EIO; return -1; }
    return dup2(from, to);
}

static ssize_t probe_android_read(int fd, void *buffer, size_t count) {
    if (process_fault("report-read")) { errno = EIO; return -1; }
    return read(fd, buffer, count);
}
#endif

static void check_process_descriptors(void) {
    for (size_t i = 0; i < sizeof(tracked) / sizeof(tracked[0]); ++i)
        if (tracked[i]) {
            fputs("child pipe descriptor leaked\n", stderr);
            _exit(97);
        }
#ifdef __ANDROID__
    int status;
    if (waitpid(-1, &status, WNOHANG) >= 0 || errno != ECHILD) {
        fputs("child process was not reaped\n", stderr);
        _exit(97);
    }
#endif
}

#ifdef __APPLE__
#define pipe(fds) probe_process_pipe(fds, 0)
#define posix_spawn probe_process_spawn
#else
#define pipe2 probe_process_pipe
#endif
#define close probe_process_close
#define write probe_process_write
#define fcntl probe_process_fcntl
#define posix_spawnp probe_process_spawn
#define posix_spawn_file_actions_init probe_actions_init
#define posix_spawn_file_actions_adddup2 probe_actions_dup
#define posix_spawn_file_actions_destroy probe_actions_destroy
#ifdef __ANDROID__
#define fork probe_android_fork
#define syscall probe_android_syscall
#define dup2 probe_android_dup2
#define read probe_android_read
#endif
#define MEO_ALLOCATION_PROBE_ENTRY process_probe_main
#include "../../../memory/allocations/providers/allocation_probe.c"
#undef MEO_ALLOCATION_PROBE_ENTRY
#undef posix_spawnp
#undef posix_spawn_file_actions_init
#undef posix_spawn_file_actions_adddup2
#undef posix_spawn_file_actions_destroy
#ifdef __ANDROID__
#undef fork
#undef syscall
#undef dup2
#undef read
#endif
#undef fcntl
#undef close
#undef write
#undef pipe2
#undef pipe
#undef posix_spawn

int main(int argc, char **argv) {
    if (atexit(check_process_descriptors))
        return 99;
    return process_probe_main(argc, argv);
}
