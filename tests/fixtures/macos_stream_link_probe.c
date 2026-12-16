#define _DARWIN_C_SOURCE 1
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static unsigned pipe_attempt, fork_attempt, fcntl_attempt, write_attempt, close_attempt, read_attempt;
static unsigned fail_pipe, fail_fork, fail_fcntl, fail_write, fail_close, fail_read, fail_alloc;
static int fcntl_parent_only;
static pid_t original_pid;
static volatile sig_atomic_t caught_signal;

static void record_signal(int signal_number) {
    caught_signal = signal_number;
}

static int probe_pipe(int fds[2]) {
    if (++pipe_attempt == fail_pipe) {
        errno = EMFILE;
        return -1;
    }
    return pipe(fds);
}

static pid_t probe_fork(void) {
    if (++fork_attempt == fail_fork) {
        errno = EAGAIN;
        return -1;
    }
    return fork();
}

static int probe_fcntl(int fd, int command, int value) {
    if (++fcntl_attempt == fail_fcntl && (!fcntl_parent_only || getpid() == original_pid)) {
        errno = EIO;
        return -1;
    }
    return fcntl(fd, command, value);
}

static ssize_t probe_write(int fd, const void *data, size_t size) {
    if (++write_attempt == fail_write) {
        errno = EIO;
        return -1;
    }
    return write(fd, data, size);
}

static ssize_t probe_read(int fd, void *data, size_t size) {
    if (++read_attempt == fail_read) {
        errno = EIO;
        return -1;
    }
    return read(fd, data, size);
}

static int probe_close(int fd) {
    int result = close(fd);
    if (++close_attempt == fail_close) {
        errno = EIO;
        return -1;
    }
    return result;
}

static void *probe_calloc(size_t count, size_t size) {
    return fail_alloc ? NULL : calloc(count, size);
}

#define pipe probe_pipe
#define fork probe_fork
#define fcntl probe_fcntl
#define read probe_read
#define write probe_write
#define close probe_close
#define calloc probe_calloc
#include "host/macos/native_macos_stream.c"
#undef calloc
#undef close
#undef write
#undef read
#undef fcntl
#undef fork
#undef pipe

static unsigned char *read_input(const char *path, size_t *size) {
    FILE *file = fopen(path, "rb");
    long length = -1;
    unsigned char *data = NULL;
    if (!file || fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 ||
        fseek(file, 0, SEEK_SET) || !(data = malloc(length ? (size_t)length : 1)) ||
        fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data);
        data = NULL;
    }
    if (file && fclose(file)) {
        free(data);
        data = NULL;
    }
    if (data)
        *size = (size_t)length;
    return data;
}

static int compare_input(const char *stream, const char *path) {
    FILE *input = fopen(stream, "rb"), *expected = fopen(path, "rb");
    int ok = input && expected;
    unsigned char left[4096], right[4096];
    while (ok) {
        size_t a = fread(left, 1, sizeof(left), input);
        size_t b = fread(right, 1, sizeof(right), expected);
        if (a != b || memcmp(left, right, a) || ferror(input) || ferror(expected))
            ok = 0;
        if (a != sizeof(left))
            break;
    }
    if (input && fclose(input))
        ok = 0;
    if (expected && fclose(expected))
        ok = 0;
    return ok;
}

int main(int argc, char **argv) {
    if (argc == 10 && !strcmp(argv[2], "--backend-consume"))
        return compare_input(argv[4], argv[6]) && compare_input(argv[5], argv[7]) ? 0 : 1;
    if (argc == 10 && !strcmp(argv[2], "--backend-partial"))
        return 0;
    if (argc == 10 && !strcmp(argv[2], "--backend-sleep")) {
        char temporary[4096];
        int length = snprintf(temporary, sizeof(temporary), "%s.tmp", argv[3]);
        if (length < 0 || (size_t)length >= sizeof(temporary))
            return 2;
        FILE *ready = fopen(temporary, "wb");
        if (!ready || fprintf(ready, "%ld\n", (long)getpid()) < 0 || fclose(ready) ||
            rename(temporary, argv[3]))
            return 2;
        sleep(5);
        return 0;
    }
    if (argc != 8)
        return 2;
    original_pid = getpid();
    size_t sizes[2] = {0, 0};
    unsigned char *data[2] = {read_input(argv[4], &sizes[0]), read_input(argv[5], &sizes[1])};
    if (!data[0] || !data[1]) {
        free(data[0]);
        free(data[1]);
        return 2;
    }
    char *args[] = {argv[1], "-dynamiclib", argv[2], argv[3], "first", "second",
                    "-Wl,-u,_vo4_stream_0", "-Wl,-u,_vo4_stream_1", "-o", argv[6], NULL};
    const char *backend = argv[1];
    int interrupt = 0;
    if (!strncmp(argv[7], "pipe", 4))
        fail_pipe = (unsigned)strtoul(argv[7] + 4, NULL, 10);
    else if (!strncmp(argv[7], "fork", 4))
        fail_fork = (unsigned)strtoul(argv[7] + 4, NULL, 10);
    else if (!strncmp(argv[7], "fcntl", 5))
        fail_fcntl = (unsigned)strtoul(argv[7] + 5, NULL, 10);
    else if (!strncmp(argv[7], "pfcntl", 6)) {
        fail_fcntl = (unsigned)strtoul(argv[7] + 6, NULL, 10);
        fcntl_parent_only = 1;
    }
    else if (!strncmp(argv[7], "write", 5))
        fail_write = (unsigned)strtoul(argv[7] + 5, NULL, 10);
    else if (!strncmp(argv[7], "read", 4))
        fail_read = (unsigned)strtoul(argv[7] + 4, NULL, 10);
    else if (!strncmp(argv[7], "close", 5))
        fail_close = (unsigned)strtoul(argv[7] + 5, NULL, 10);
    else if (!strcmp(argv[7], "alloc"))
        fail_alloc = 1;
    else if (!strcmp(argv[7], "early"))
        backend = "/usr/bin/false";
    else if (!strcmp(argv[7], "missing"))
        backend = "/this-vo4-test-linker-does-not-exist";
    else if (!strcmp(argv[7], "interrupt") || !strcmp(argv[7], "interrupt-term")) {
        struct sigaction action = {0};
        action.sa_handler = record_signal;
        interrupt = !strcmp(argv[7], "interrupt") ? SIGINT : SIGTERM;
        if (sigemptyset(&action.sa_mask) || sigaction(interrupt, &action, NULL))
            return 2;
        backend = argv[0];
        args[0] = argv[0];
        args[2] = "--backend-sleep";
    }
    else if (!strcmp(argv[7], "consume") || !strcmp(argv[7], "partial")) {
        backend = argv[0];
        args[0] = argv[0];
        args[2] = !strcmp(argv[7], "consume") ? "--backend-consume" : "--backend-partial";
        args[6] = argv[4];
        args[7] = argv[5];
    }
    else if (!strcmp(argv[7], "local")) {
        args[6] = "-Wl,-u,_stream_value_0";
        args[7] = "-Wl,-u,_stream_value_1";
    }
    else if (strcmp(argv[7], "success") && strcmp(argv[7], "bad-slot") &&
             strcmp(argv[7], "argv-zero") && strcmp(argv[7], "duplicate-slot") &&
             strcmp(argv[7], "null-data"))
        return 2;
    if (fail_pipe || fail_fork || fail_fcntl || fail_write || fail_close || fail_read || fail_alloc) {
        backend = argv[0];
        args[0] = argv[0];
        args[2] = "--backend-consume";
        args[6] = argv[4];
        args[7] = argv[5];
    }
    MacNativeStream streams[] = {{data[0], sizes[0], 4}, {data[1], sizes[1], 5}};
    if (!strcmp(argv[7], "bad-slot"))
        streams[0].argument = 100;
    else if (!strcmp(argv[7], "argv-zero"))
        streams[0].argument = 0;
    else if (!strcmp(argv[7], "duplicate-slot"))
        streams[1].argument = streams[0].argument;
    else if (!strcmp(argv[7], "null-data"))
        streams[0].data = NULL;
    unsigned descriptors = 0;
    for (int i = 3; i < 1024; ++i)
        if (fcntl(i, F_GETFD) >= 0)
            ++descriptors;
    int ok = vo4_macos_stream_link(backend, args, streams, 2);
    for (int i = 3; i < 1024; ++i)
        if (fcntl(i, F_GETFD) >= 0)
            --descriptors;
    int status;
    int children = waitpid(-1, &status, WNOHANG);
    int children_ok = children == -1 && errno == ECHILD;
    struct sigaction restored = {0};
    int handler_ok = !interrupt || (!sigaction(interrupt, NULL, &restored) &&
                                    restored.sa_handler == record_signal && caught_signal == interrupt);
    if (descriptors || !children_ok || !handler_ok ||
        strcmp(args[4], "first") || strcmp(args[5], "second")) {
        fputs("archive streaming leaked resources or changed arguments\n", stderr);
        free(data[0]);
        free(data[1]);
        return 1;
    }
    free(data[0]);
    free(data[1]);
    if (interrupt || fail_pipe || fail_fork || fail_fcntl || fail_write || fail_close || fail_read || fail_alloc ||
        !strcmp(argv[7], "early") || !strcmp(argv[7], "bad-slot") ||
        !strcmp(argv[7], "argv-zero") || !strcmp(argv[7], "duplicate-slot") ||
        !strcmp(argv[7], "null-data") ||
        !strcmp(argv[7], "missing") || !strcmp(argv[7], "partial"))
        return ok ? 1 : 0;
    return ok ? 0 : 1;
}
