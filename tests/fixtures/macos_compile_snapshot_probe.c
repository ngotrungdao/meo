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

static unsigned realloc_attempt, pipe_attempt, fork_attempt, fcntl_attempt, read_attempt;
static unsigned fail_realloc, fail_pipe, fail_fork, fail_fcntl, fail_read;
static void *live_snapshot;
static volatile sig_atomic_t caught_signal;

static void record_signal(int signal_number) {
    caught_signal = signal_number;
}

static void *probe_realloc(void *old, size_t size) {
    if (++realloc_attempt == fail_realloc)
        return NULL;
    void *result = realloc(old, size);
    if (result)
        live_snapshot = result;
    return result;
}

static void probe_free(void *memory) {
    if (memory && memory == live_snapshot)
        live_snapshot = NULL;
    free(memory);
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
    if (++fcntl_attempt == fail_fcntl) {
        errno = EIO;
        return -1;
    }
    return fcntl(fd, command, value);
}

static ssize_t probe_read(int fd, void *data, size_t size) {
    if (++read_attempt == fail_read) {
        errno = EIO;
        return -1;
    }
    return read(fd, data, size);
}

#define realloc probe_realloc
#define free probe_free
#define pipe probe_pipe
#define fork probe_fork
#define fcntl probe_fcntl
#define read probe_read
#include "host/macos/native_macos_stream.c"
#undef read
#undef fcntl
#undef fork
#undef pipe
#undef free
#undef realloc
#include "native/macho64/native_macho_archive.h"

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--sleep")) {
        char temporary[4096];
        int length = snprintf(temporary, sizeof(temporary), "%s.tmp", argv[2]);
        if (length < 0 || (size_t)length >= sizeof(temporary))
            return 2;
        FILE *ready = fopen(temporary, "wb");
        if (!ready || fprintf(ready, "%ld\n", (long)getpid()) < 0 || fclose(ready) ||
            rename(temporary, argv[2]))
            return 2;
        sleep(5);
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "--emit-file")) {
        FILE *input = fopen(argv[2], "rb");
        unsigned char buffer[8192];
        size_t bytes;
        if (!input)
            return 2;
        while ((bytes = fread(buffer, 1, sizeof(buffer), input)) != 0)
            if (fwrite(buffer, 1, bytes, stdout) != bytes)
                return 2;
        int ok = !ferror(input) && !fclose(input) && !fflush(stdout);
        return ok ? 0 : 1;
    }
    if (argc == 2 && !strcmp(argv[1], "--empty"))
        return 0;
    if (argc == 2 && !strcmp(argv[1], "--partial")) {
        if (write(STDOUT_FILENO, "partial", 7) != 7)
            return 2;
        return 1;
    }
    if (argc != 7)
        return 2;
    const char *backend = argv[1], *mode = argv[6];
    int interrupt = 0;
    char *compiler[] = {argv[1], "-std=c99", "-c", argv[2], "-o", "-", NULL};
    char *fake[] = {argv[0], NULL, NULL, NULL};
    if (!strncmp(mode, "alloc", 5))
        fail_realloc = (unsigned)strtoul(mode + 5, NULL, 10);
    else if (!strncmp(mode, "pipe", 4))
        fail_pipe = (unsigned)strtoul(mode + 4, NULL, 10);
    else if (!strncmp(mode, "fork", 4))
        fail_fork = (unsigned)strtoul(mode + 4, NULL, 10);
    else if (!strncmp(mode, "fcntl", 5))
        fail_fcntl = (unsigned)strtoul(mode + 5, NULL, 10);
    else if (!strncmp(mode, "read", 4))
        fail_read = (unsigned)strtoul(mode + 4, NULL, 10);
    else if (!strcmp(mode, "missing"))
        backend = "/this-vo4-test-compiler-does-not-exist";
    else if (!strcmp(mode, "empty") || !strcmp(mode, "partial")) {
        backend = argv[0];
        fake[1] = !strcmp(mode, "empty") ? "--empty" : "--partial";
    } else if (!strcmp(mode, "interrupt") || !strcmp(mode, "interrupt-term")) {
        struct sigaction action = {0};
        action.sa_handler = record_signal;
        interrupt = !strcmp(mode, "interrupt") ? SIGINT : SIGTERM;
        if (sigemptyset(&action.sa_mask) || sigaction(interrupt, &action, NULL))
            return 2;
        backend = argv[0];
        fake[1] = "--sleep";
        fake[2] = argv[2];
    } else if (strcmp(mode, "measure") && strcmp(mode, "link"))
        return 2;
    if (getenv("VO4_TEST_FAKE_COMPILER") && strcmp(mode, "empty") && strcmp(mode, "partial") &&
        strcmp(mode, "missing") && !interrupt) {
        backend = argv[0];
        fake[1] = "--emit-file";
        fake[2] = argv[2];
    }
    unsigned descriptors = 0;
    for (int i = 3; i < 1024; ++i)
        if (fcntl(i, F_GETFD) >= 0)
            ++descriptors;
    unsigned char *data = NULL;
    size_t size = 0;
    int ok = vo4_macos_compile_memory(backend, fake[1] ? fake : compiler, &data, &size);
    if (ok && !strcmp(mode, "link")) {
#if defined(__aarch64__) || defined(__arm64__)
        unsigned cpu = 0x0100000cu;
#else
        unsigned cpu = 0x01000007u;
#endif
        const char *available[] = {"vo4_unoccupied_witness"};
        const char *occupied[] = {"native_value"};
        char *link[] = {argv[1], "-dynamiclib", argv[4], argv[3], "object", "-o", argv[5], NULL};
        MacNativeStream stream = {data, size, 4};
        ok = native_macho_witness_names_available(data, size, cpu, available, 1) &&
             !native_macho_witness_names_available(data, size, cpu, occupied, 1) &&
             vo4_macos_stream_link(argv[1], link, &stream, 1);
    }
    probe_free(data);
    for (int i = 3; i < 1024; ++i)
        if (fcntl(i, F_GETFD) >= 0)
            --descriptors;
    int status;
    int children = waitpid(-1, &status, WNOHANG);
    int children_ok = children == -1 && errno == ECHILD;
    struct sigaction restored = {0};
    int handler_ok = !interrupt || (!sigaction(interrupt, NULL, &restored) &&
                                    restored.sa_handler == record_signal && caught_signal == interrupt);
    if (descriptors || !children_ok || !handler_ok || live_snapshot ||
        (!ok && (data || size))) {
        fputs("object snapshot leaked resources or returned partial output\n", stderr);
        return 1;
    }
    if (!strcmp(mode, "measure")) {
        printf("%d %u\n", ok, realloc_attempt);
        return ok ? 0 : 1;
    }
    if (strcmp(mode, "link"))
        return ok ? 1 : 0;
    return ok ? 0 : 1;
}
