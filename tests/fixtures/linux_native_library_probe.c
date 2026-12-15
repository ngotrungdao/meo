#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

static void *live[1024];
static unsigned attempts, fail_at;
static const char *failure;
static int tracked_fds[16], tracked_count, interrupted, write_interrupted, pread_interrupted, snapshot_fd = -1;
static int first_snapshot_fd = -1, writes, setfd_calls, getfd_interrupted, setfd_interrupted;

static void track_fd(int fd) {
    if (fd >= 0) {
        if (tracked_count == (int)(sizeof(tracked_fds) / sizeof(tracked_fds[0])))
            exit(98);
        tracked_fds[tracked_count++] = fd;
    }
}

static size_t free_slot(void) {
    size_t i = 0;
    while (i < sizeof(live) / sizeof(live[0]) && live[i])
        ++i;
    if (i == sizeof(live) / sizeof(live[0]))
        exit(98);
    return i;
}

static void *probe_malloc(size_t size) {
    if (++attempts == fail_at)
        return NULL;
    void *result = malloc(size);
    if (result)
        live[free_slot()] = result;
    return result;
}

static void *probe_calloc(size_t count, size_t size) {
    if (++attempts == fail_at)
        return NULL;
    void *result = calloc(count, size);
    if (result)
        live[free_slot()] = result;
    return result;
}

static void *probe_realloc(void *old, size_t size) {
    size_t slot = 0;
    if (old) {
        while (slot < sizeof(live) / sizeof(live[0]) && live[slot] != old)
            ++slot;
        if (slot == sizeof(live) / sizeof(live[0]))
            exit(98);
    } else {
        slot = free_slot();
    }
    if (++attempts == fail_at)
        return NULL;
    void *result = realloc(old, size);
    if (result)
        live[slot] = result;
    return result;
}

static void probe_free(void *pointer) {
    if (!pointer)
        return;
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i] == pointer) {
            live[i] = NULL;
            free(pointer);
            return;
        }
    fputs("unknown or duplicate free\n", stderr);
    exit(98);
}

static int probe_open(const char *path, int flags) {
    if (!strcmp(failure, "open")) {
        errno = EACCES;
        return -1;
    }
    int fd = open(path, flags);
    track_fd(fd);
    return fd;
}

static int probe_fstat(int fd, struct stat *info) {
    if (!strcmp(failure, "fstat") || !strcmp(failure, "fstat-close") ||
        (fd == snapshot_fd && !strcmp(failure, "snapshot-stat"))) {
        errno = EIO;
        return -1;
    }
    return fstat(fd, info);
}

static ssize_t probe_read(int fd, void *buffer, size_t count) {
    if (!strcmp(failure, "read")) {
        errno = EIO;
        return -1;
    }
    if (!strcmp(failure, "eof"))
        return 0;
    if (!strcmp(failure, "eintr") && !interrupted++) {
        errno = EINTR;
        return -1;
    }
    if (!strcmp(failure, "short") && count > 3)
        count = 3;
    return read(fd, buffer, count);
}

static int probe_close(int fd) {
    int i = 0;
    while (i < tracked_count && tracked_fds[i] != fd)
        ++i;
    if (i == tracked_count)
        exit(98);
    tracked_fds[i] = tracked_fds[--tracked_count];
    int result = close(fd);
    if (!strcmp(failure, "close") || !strcmp(failure, "fstat-close") ||
        (fd == first_snapshot_fd && !strcmp(failure, "first-snapshot-close")) ||
        (fd == snapshot_fd && (!strcmp(failure, "snapshot-close") || !strcmp(failure, "seal-close")))) {
        errno = EIO;
        return -1;
    }
    return result;
}

static long probe_syscall(long number, const char *name, unsigned flags) {
    if (!strcmp(failure, "memfd")) {
        errno = ENOSYS;
        return -1;
    }
    long fd = syscall(number, name, flags);
    track_fd((int)fd);
    if (fd >= 0) {
        snapshot_fd = (int)fd;
        if (first_snapshot_fd < 0)
            first_snapshot_fd = (int)fd;
    }
    return fd;
}

static ssize_t probe_write(int fd, const void *buffer, size_t count) {
    if (!strcmp(failure, "write") || (!strcmp(failure, "second-write") && ++writes == 2)) {
        errno = EIO;
        return -1;
    }
    if (!strcmp(failure, "zero-write"))
        return 0;
    if (!strcmp(failure, "write-eintr") && !write_interrupted++) {
        errno = EINTR;
        return -1;
    }
    if (!strcmp(failure, "write-short") && count > 3)
        count = 3;
    return write(fd, buffer, count);
}

static int probe_fcntl(int fd, int command, ...) {
    if (command == F_GETFD) {
        if (!strcmp(failure, "child-fcntl-get-eintr") && !getfd_interrupted++) {
            errno = EINTR;
            return -1;
        }
        if (!strcmp(failure, "child-fcntl-get")) {
            errno = EIO;
            return -1;
        }
        return fcntl(fd, command);
    }
    va_list arguments;
    va_start(arguments, command);
    int flags = va_arg(arguments, int);
    va_end(arguments);
    if (command == F_DUPFD_CLOEXEC) {
        if (!strcmp(failure, "dupfd")) {
            errno = EMFILE;
            return -1;
        }
        int duplicate = fcntl(fd, command, flags);
        track_fd(duplicate);
        if (fd == snapshot_fd && duplicate >= 0)
            snapshot_fd = duplicate;
        return duplicate;
    }
    if (command == F_SETFD && !strcmp(failure, "child-fcntl-set-eintr") && !setfd_interrupted++) {
        errno = EINTR;
        return -1;
    }
    if ((command == F_SETFD &&
         (!strcmp(failure, "child-fcntl-set") ||
          (!strcmp(failure, "child-fcntl-set-second") && ++setfd_calls == 2))) ||
        (command == F_ADD_SEALS && (!strcmp(failure, "seal") || !strcmp(failure, "seal-close")))) {
        errno = EIO;
        return -1;
    }
    if (command == F_ADD_SEALS && !strcmp(failure, "corrupt-before-seal") && pwrite(fd, "x", 1, 0) != 1)
        exit(98);
    if (command == F_ADD_SEALS && !strcmp(failure, "extend-before-seal")) {
        off_t end = lseek(fd, 0, SEEK_END);
        if (end < 0 || pwrite(fd, "x", 1, end) != 1)
            exit(98);
    }
    return fcntl(fd, command, flags);
}

static ssize_t probe_pread(int fd, void *buffer, size_t count, off_t offset) {
    if (!strcmp(failure, "pread")) {
        errno = EIO;
        return -1;
    }
    if (!strcmp(failure, "pread-eof"))
        return 0;
    if (!strcmp(failure, "pread-eintr") && !pread_interrupted++) {
        errno = EINTR;
        return -1;
    }
    if (!strcmp(failure, "pread-short") && count > 3)
        count = 3;
    return pread(fd, buffer, count, offset);
}

static off_t probe_lseek(int fd, off_t offset, int whence) {
    if (!strcmp(failure, "seek")) {
        errno = EIO;
        return -1;
    }
    return lseek(fd, offset, whence);
}

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#include "common/native_symbols.c"
#include "native/archive/native_archive.c"
#include "native/elf64/native_elf_object.c"
#include "native/elf64/native_linux_shared.c"
#define open probe_open
#define fstat probe_fstat
#define read probe_read
#define close probe_close
#define syscall probe_syscall
#define write probe_write
#define fcntl probe_fcntl
#define lseek probe_lseek
#define pread probe_pread
#include "host/linux/native_linux_libraries.c"
#undef pread
#undef lseek
#undef fcntl
#undef write
#undef syscall
#undef close
#undef read
#undef fstat
#undef open
#undef free
#undef realloc
#undef calloc
#undef malloc

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--exports")) {
        FILE *header = tmpfile();
        if (!header || fputs("uint32_t vo4_p1_x_abi_version(void);\n"
                             "vo4_status vo4_p1_x_value(", header) == EOF)
            return 2;
        for (int i = 0; i < 256; ++i)
            if (fputc('x', header) == EOF)
                return 2;
        if (fputs(");\n", header) == EOF)
            return 2;
        fail_at = (unsigned)strtoul(argv[2], NULL, 10);
        NativeSymbol *exports = NULL;
        int ok = native_read_library_exports(header, &exports);
        if (ok && (!native_matches_symbol(exports, "vo4_p1_x_abi_version") ||
                   !native_matches_symbol(exports, "vo4_p1_x_value")))
            return 98;
        native_free_symbols(exports);
        if (fclose(header))
            return 2;
        for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
            if (live[i])
                return 98;
        printf("%d %u\n", ok, attempts);
        return 0;
    }
    if (argc < 4 || argc > 7)
        return 2;
    FILE *symbols = tmpfile();
    if (!symbols || fputs("add 2 1\n", symbols) == EOF)
        return 2;
    const char *libraries[] = {argv[1], argc >= 6 ? argv[5] : NULL};
    size_t count = argc >= 6 ? 2 : 1;
    if (argc == 7 && (strcmp(argv[6], "close-stdin") || close(STDIN_FILENO)))
        return 2;
    fail_at = (unsigned)strtoul(argv[2], NULL, 10);
    failure = argv[3];
    LinuxNativeSnapshots *snapshots = NULL;
    int stage = argc >= 5 && !strcmp(argv[4], "stage");
    int ok = stage ? vo4_stage_linux_libraries(symbols, libraries, count, &snapshots)
                   : vo4_validate_linux_libraries(symbols, libraries, count);
    if (ok && !strncmp(failure, "child-fcntl-", 12)) {
        pid_t child = fork(), waited;
        int status;
        if (child < 0)
            return 2;
        if (!child)
            _exit(vo4_inherit_linux_snapshots(snapshots) ? 0 : 1);
        do {
            waited = waitpid(child, &status, 0);
        } while (waited < 0 && errno == EINTR);
        if (waited != child || !WIFEXITED(status))
            return 2;
        ok = WEXITSTATUS(status) == 0;
    }
    if (!vo4_release_linux_snapshots(snapshots))
        ok = 0;
    if (fclose(symbols))
        return 2;
    if (tracked_count) {
        fputs("native library descriptor leaked\n", stderr);
        return 98;
    }
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i]) {
            fputs("native library validation leaked memory\n", stderr);
            return 98;
        }
    printf("%d %u\n", ok, attempts);
    return 0;
}
