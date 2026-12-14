#define _GNU_SOURCE
#include "host/linux/native_linux_libraries.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static int equal_files(const char *a, const char *b) {
    FILE *left = fopen(a, "rb"), *right = fopen(b, "rb");
    int ok = left && right;
    if (ok) {
        int x, y;
        do {
            x = fgetc(left);
            y = fgetc(right);
            if (x != y) {
                ok = 0;
                break;
            }
        } while (x != EOF);
        if (ferror(left) || ferror(right))
            ok = 0;
    }
    if (left && fclose(left))
        ok = 0;
    if (right && fclose(right))
        ok = 0;
    return ok;
}

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "--child")) {
        char path[80];
        snprintf(path, sizeof(path), "/proc/self/fd/%s", argv[2]);
        return equal_files(path, argv[3]) ? 0 : 1;
    }
    if ((argc != 11 && argc != 12) ||
        (argc == 12 && strcmp(argv[11], "shared")) ||
        (strcmp(argv[9], "binary") && strcmp(argv[9], "auto")))
        return 2;
    LinuxNativeSnapshots *empty = NULL;
    if (!vo4_stage_linux_libraries(NULL, NULL, 0, &empty) ||
        vo4_linux_snapshot_count(empty) || vo4_linux_snapshot_fds(empty) ||
        vo4_linux_snapshot_kinds(empty) ||
        !vo4_release_linux_snapshots(empty))
        return 2;
    FILE *symbols = tmpfile();
    if (!symbols || fprintf(symbols, "%s\n", argv[10]) < 0)
        return 2;
    const char *libraries[] = {argv[1], argv[1], argv[2], argv[4]};
    LinuxNativeSnapshots *snapshots = NULL;
    int ok = vo4_stage_linux_libraries(symbols, libraries, 4, &snapshots);
    if (fclose(symbols))
        ok = 0;
    if (!ok || vo4_linux_snapshot_count(snapshots) != 2) {
        ok = 0;
        goto cleanup;
    }
    const LinuxNativeSnapshotKind *kinds = vo4_linux_snapshot_kinds(snapshots);
    if (!kinds || kinds[0] != (argc == 12 ? VO4_LINUX_NATIVE_SHARED : VO4_LINUX_NATIVE_ARCHIVE) ||
        kinds[1] != VO4_LINUX_NATIVE_ARCHIVE) {
        ok = 0;
        goto cleanup;
    }
    int fd = vo4_linux_snapshot_fds(snapshots)[0];
    int second_fd = vo4_linux_snapshot_fds(snapshots)[1];
    int seals = F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL;
    int actual = fcntl(fd, F_GET_SEALS), flags = fcntl(fd, F_GETFD);
    if (actual < 0 || (actual & seals) != seals || flags < 0 || !(flags & FD_CLOEXEC)) {
        ok = 0;
        goto cleanup;
    }
    FILE *original = fopen(argv[1], "wb");
    if (!original) {
        ok = 0;
        goto cleanup;
    }
    int written = fputs("changed", original) != EOF;
    if (fclose(original))
        written = 0;
    if (!written) {
        ok = 0;
        goto cleanup;
    }
    char path[80];
    snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
    if (!equal_files(path, argv[3])) {
        ok = 0;
        goto cleanup;
    }
    original = fopen(argv[4], "wb");
    if (!original) {
        ok = 0;
        goto cleanup;
    }
    written = fputs("changed", original) != EOF;
    if (fclose(original))
        written = 0;
    char second_path[80];
    snprintf(second_path, sizeof(second_path), "/proc/self/fd/%d", second_fd);
    int second_seals = fcntl(second_fd, F_GET_SEALS);
    int second_flags = fcntl(second_fd, F_GETFD);
    if (!written || !equal_files(second_path, argv[5]) ||
        second_seals < 0 || (second_seals & seals) != seals ||
        second_flags < 0 || !(second_flags & FD_CLOEXEC)) {
        ok = 0;
        goto cleanup;
    }
    errno = 0;
    if (pwrite(fd, "x", 1, 0) != -1 || errno != EPERM) {
        ok = 0;
        goto cleanup;
    }
    errno = 0;
    if (ftruncate(fd, 0) != -1 || errno != EPERM) {
        ok = 0;
        goto cleanup;
    }
    void *mapping = mmap(NULL, 1, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapping != MAP_FAILED) {
        munmap(mapping, 1);
        ok = 0;
        goto cleanup;
    }
    pid_t child = fork();
    if (child < 0) {
        ok = 0;
        goto cleanup;
    }
    if (!child) {
        if (fcntl(fd, F_SETFD, flags & ~FD_CLOEXEC))
            _exit(2);
        char number[32];
        snprintf(number, sizeof(number), "%d", fd);
        execl("/proc/self/exe", argv[0], "--child", number, argv[3], (char *)NULL);
        _exit(2);
    }
    int status;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited != child || !WIFEXITED(status) || WEXITSTATUS(status))
        ok = 0;
    if (!ok)
        goto cleanup;
    child = fork();
    if (child < 0) {
        ok = 0;
        goto cleanup;
    }
    if (!child) {
        if (!vo4_inherit_linux_snapshots(snapshots))
            _exit(2);
        if (!strcmp(argv[9], "binary"))
            execlp(argv[6], argv[6], "-std=c99", "-o", argv[8], argv[7],
                   "-x", "binary", path, second_path, "-x", "none", "-lm", (char *)NULL);
        else
            execlp(argv[6], argv[6], "-std=c99", "-o", argv[8], argv[7],
                   path, second_path, "-lm", (char *)NULL);
        _exit(2);
    }
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited != child || !WIFEXITED(status) || WEXITSTATUS(status))
        ok = 0;
    int parent_flags = fcntl(fd, F_GETFD), parent_second_flags = fcntl(second_fd, F_GETFD);
    if (parent_flags < 0 || !(parent_flags & FD_CLOEXEC) ||
        parent_second_flags < 0 || !(parent_second_flags & FD_CLOEXEC))
        ok = 0;
    if (!vo4_release_linux_snapshots(snapshots))
        ok = 0;
    snapshots = NULL;
    errno = 0;
    if (fcntl(fd, F_GETFD) != -1 || errno != EBADF)
        ok = 0;
    errno = 0;
    if (fcntl(second_fd, F_GETFD) != -1 || errno != EBADF)
        ok = 0;
cleanup:
    if (!vo4_release_linux_snapshots(snapshots))
        ok = 0;
    if (!ok)
        fputs("native snapshot immutability or cleanup failed\n", stderr);
    return ok ? 0 : 1;
}
