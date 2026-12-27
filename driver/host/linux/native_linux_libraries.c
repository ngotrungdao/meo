#define _GNU_SOURCE
#include "native_linux_libraries.h"
#include "../../target/target.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/memfd.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>
#include "../posix/archive_capture.h"

static int ar_check_linux(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    MeoNativeLibraryInfo info;
    return meo_current_target()->inspect_library(data, size, symbols, &info) && !info.dynamic;
}

typedef struct {
    dev_t device;
    ino_t inode;
    const char *path;
} LibraryIdentity;

struct LinuxNativeSnapshots {
    int *fds;
    LinuxNativeSnapshotKind *kinds;
    char **sonames;
    unsigned char *unnamed;
    NativeSymbol *symbols;
    size_t count;
};

size_t meo_linux_snapshot_count(const LinuxNativeSnapshots *snapshots) {
    return snapshots ? snapshots->count : 0;
}

const int *meo_linux_snapshot_fds(const LinuxNativeSnapshots *snapshots) {
    return snapshots ? snapshots->fds : NULL;
}

const LinuxNativeSnapshotKind *meo_linux_snapshot_kinds(const LinuxNativeSnapshots *snapshots) {
    return snapshots ? snapshots->kinds : NULL;
}

const char *meo_linux_snapshot_link_name(const LinuxNativeSnapshots *snapshots, size_t index) {
    return snapshots && index < snapshots->count ? snapshots->sonames[index] : NULL;
}

const unsigned char *meo_linux_snapshot_unnamed(const LinuxNativeSnapshots *snapshots) {
    return snapshots ? snapshots->unnamed : NULL;
}

int meo_linux_snapshot_provider(const LinuxNativeSnapshots *snapshots, const char *name,
                                size_t *index) {
    if (!snapshots || !name || !index)
        return 0;
    for (NativeSymbol *symbol = snapshots->symbols; symbol; symbol = symbol->next)
        if (!strcmp(symbol->name, name) && symbol->providers == 1) {
            *index = symbol->linux_provider;
            return *index < snapshots->count;
        }
    return 0;
}

int meo_inherit_linux_snapshots(const LinuxNativeSnapshots *snapshots) {
    if (!snapshots)
        return 1;
    for (size_t i = 0; i < snapshots->count; ++i) {
        int flags, status;
        do {
            flags = fcntl(snapshots->fds[i], F_GETFD);
        } while (flags < 0 && errno == EINTR);
        if (flags < 0)
            goto failure;
        do {
            status = fcntl(snapshots->fds[i], F_SETFD, flags & ~FD_CLOEXEC);
        } while (status < 0 && errno == EINTR);
        if (status < 0)
            goto failure;
    }
    return 1;
failure:
    {
        static const char message[] = "could not pass native library snapshots to linker\n";
        (void)write(STDERR_FILENO, message, sizeof(message) - 1);
    }
    return 0;
}

int meo_release_linux_snapshots(LinuxNativeSnapshots *snapshots) {
    int ok = 1;
    if (!snapshots)
        return 1;
    for (size_t i = 0; i < snapshots->count; ++i) {
        if (close(snapshots->fds[i])) {
            fputs("could not close staged native library\n", stderr);
            ok = 0;
        }
        free(snapshots->sonames[i]);
    }
    free(snapshots->fds);
    free(snapshots->kinds);
    free(snapshots->sonames);
    free(snapshots->unnamed);
    native_free_symbols(snapshots->symbols);
    free(snapshots);
    return ok;
}

int meo_seal_linux_buffer(const unsigned char *data, size_t size) {
    int fd = (int)syscall(SYS_memfd_create, "meo-native-library", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) {
        fprintf(stderr, "could not create native library snapshot: %s\n", strerror(errno));
        return -1;
    }
    if (fd < 3) {
        int duplicate = fcntl(fd, F_DUPFD_CLOEXEC, 3);
        int closed = close(fd);
        if (duplicate < 0 || closed) {
            if (duplicate >= 0 && close(duplicate))
                fputs("could not close native library snapshot\n", stderr);
            fputs("could not prepare native library snapshot descriptor\n", stderr);
            return -1;
        }
        fd = duplicate;
    }
    size_t offset = 0;
    while (offset < size) {
        size_t chunk = size - offset > 1048576 ? 1048576 : size - offset;
        ssize_t written = write(fd, data + offset, chunk);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0) {
            fputs("could not write native library snapshot\n", stderr);
            goto failure;
        }
        offset += (size_t)written;
    }
    int seals = F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL;
    if (fcntl(fd, F_ADD_SEALS, seals) || lseek(fd, 0, SEEK_SET) < 0) {
        fputs("could not seal native library snapshot\n", stderr);
        goto failure;
    }
    /* Verify after sealing: another process could have accessed the unsealed fd. */
    struct stat snapshot_info;
    if (fstat(fd, &snapshot_info) || snapshot_info.st_size < 0 ||
        (uintmax_t)snapshot_info.st_size != (uintmax_t)size) {
        fputs("native library snapshot does not match inspected data\n", stderr);
        goto failure;
    }
    unsigned char check[8192];
    offset = 0;
    while (offset < size) {
        size_t chunk = size - offset > sizeof(check) ? sizeof(check) : size - offset;
        ssize_t read_size = pread(fd, check, chunk, (off_t)offset);
        if (read_size < 0 && errno == EINTR)
            continue;
        if (read_size <= 0 || memcmp(check, data + offset, (size_t)read_size)) {
            fputs("native library snapshot does not match inspected data\n", stderr);
            goto failure;
        }
        offset += (size_t)read_size;
    }
    return fd;
failure:
    if (close(fd))
        fputs("could not close native library snapshot\n", stderr);
    return -1;
}

static int inspect_libraries(FILE *symbol_file, const char **libraries, size_t count,
                             LinuxNativeSnapshots **result) {
    NativeSymbol *symbols = NULL;
    LibraryIdentity *identities = NULL;
    ArDirectory thin = {0};
    size_t mapped = 0;
    LinuxNativeSnapshots *snapshots = NULL;
    size_t identity_count = 0;
    int fd = -1, ok = 0;
    unsigned char *data = NULL;
    if (result)
        *result = NULL;
    if (!count)
        return 1;
    if (result) {
        snapshots = calloc(1, sizeof(*snapshots));
        if (!snapshots || count > SIZE_MAX / sizeof(*snapshots->fds) ||
            count > SIZE_MAX / sizeof(*snapshots->kinds) ||
            count > SIZE_MAX / sizeof(*snapshots->sonames) ||
            !(snapshots->fds = malloc(count * sizeof(*snapshots->fds))) ||
            !(snapshots->kinds = malloc(count * sizeof(*snapshots->kinds))) ||
            !(snapshots->sonames = calloc(count, sizeof(*snapshots->sonames))) ||
            !(snapshots->unnamed = calloc(count, sizeof(*snapshots->unnamed)))) {
            fputs("could not allocate native library snapshots\n", stderr);
            goto cleanup;
        }
    }
    if (!native_read_symbols(symbol_file, &symbols)) {
        fputs("could not read external declaration metadata\n", stderr);
        goto cleanup;
    }
    if (count > SIZE_MAX / sizeof(*identities) ||
        !(identities = calloc(count, sizeof(*identities)))) {
        fputs("could not allocate native library metadata\n", stderr);
        goto cleanup;
    }
    for (size_t i = 0; i < count; ++i) {
        fd = open(libraries[i], O_RDONLY | O_CLOEXEC | O_NONBLOCK);
        if (fd < 0) {
            fprintf(stderr, "could not open native library %zu: %s\n", i + 1, strerror(errno));
            goto cleanup;
        }
        struct stat info;
        if (fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size < 0 ||
            (uintmax_t)info.st_size > SIZE_MAX) {
            fprintf(stderr, "could not inspect native library %zu\n", i + 1);
            goto cleanup;
        }
        if (ar_seen(&thin, &info)) {
            fprintf(stderr, "library conflicts with a thin archive member '%s'\n", libraries[i]);
            goto cleanup;
        }
        int duplicate = 0;
        for (size_t j = 0; j < identity_count; ++j)
            if ((info.st_ino && identities[j].inode &&
                 identities[j].device == info.st_dev && identities[j].inode == info.st_ino) ||
                ((!info.st_ino || !identities[j].inode) && !strcmp(identities[j].path, libraries[i]))) {
                duplicate = 1;
                break;
            }
        if (duplicate) {
            if (close(fd)) {
                fd = -1;
                fputs("could not close native library\n", stderr);
                goto cleanup;
            }
            fd = -1;
            continue;
        }
        identities[identity_count++] = (LibraryIdentity){info.st_dev, info.st_ino, libraries[i]};
        size_t size = (size_t)info.st_size, offset = 0;
        if (size > AR_BYTES && !ar_large_ordinary(&fd, size, ar_posix_at)) {
            fprintf(stderr, "invalid archive or expanded archive budget exceeded: '%s'\n", libraries[i]);
            goto cleanup;
        }
        data = malloc(size ? size : 1);
        if (!data) {
            fputs("could not allocate native library data\n", stderr);
            goto cleanup;
        }
        while (offset < size) {
            size_t chunk = size - offset > 1048576 ? 1048576 : size - offset;
            ssize_t bytes = read(fd, data + offset, chunk);
            if (bytes < 0 && errno == EINTR)
                continue;
            if (bytes <= 0) {
                fprintf(stderr, "could not read native library %zu\n", i + 1);
                goto cleanup;
            }
            offset += (size_t)bytes;
        }
        if (close(fd)) {
            fd = -1;
            fputs("could not close native library\n", stderr);
            goto cleanup;
        }
        fd = -1;
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
            symbol->local_definitions = 0;
        if (!ar_posix_prepare(&thin, libraries[i], &info, &data, &size, 0, ar_check_linux, &mapped))
            goto cleanup;
        const MeoTarget *target = meo_current_target();
        MeoNativeLibraryInfo library;
        int valid = target->inspect_library(data, size, symbols, &library);
        if (!valid) {
            fprintf(stderr, "native library %zu is malformed, unsupported, or incompatible with %s\n",
                    i + 1, target->description);
            goto cleanup;
        }
        int shared = library.dynamic;
        const char *soname = library.soname;
        if (snapshots) {
            char *soname_copy = NULL;
            int unnamed = shared && !soname;
            if (unnamed) {
                soname = strrchr(libraries[i], '/');
                soname = soname ? soname + 1 : libraries[i];
                if (!*soname) {
                    fputs("could not determine shared library filename\n", stderr);
                    goto cleanup;
                }
            }
            if (soname) {
                size_t length = strlen(soname) + 1;
                soname_copy = malloc(length);
                if (!soname_copy) {
                    fputs("could not allocate native library SONAME\n", stderr);
                    goto cleanup;
                }
                memcpy(soname_copy, soname, length);
            }
            int snapshot = meo_seal_linux_buffer(data, size);
            if (snapshot < 0) {
                free(soname_copy);
                goto cleanup;
            }
            snapshots->fds[snapshots->count] = snapshot;
            snapshots->kinds[snapshots->count] = shared ? MEO_LINUX_NATIVE_SHARED : MEO_LINUX_NATIVE_ARCHIVE;
            snapshots->sonames[snapshots->count] = soname_copy;
            snapshots->unnamed[snapshots->count++] = (unsigned char)unnamed;
        }
        int released = ar_posix_release(data, mapped);
        data = NULL;
        mapped = 0;
        if (!released)
            goto cleanup;
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
            if (symbol->local_definitions) {
                ++symbol->providers;
                if (snapshots)
                    symbol->linux_provider = snapshots->count - 1;
            }
    }
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (!symbol->providers) {
            fprintf(stderr, "no explicitly supplied native library provides '%s'\n", symbol->name);
            goto cleanup;
        }
        if (symbol->providers > 1) {
            fprintf(stderr, "multiple explicitly supplied native libraries provide '%s'\n", symbol->name);
            goto cleanup;
        }
    }
    ok = 1;
cleanup:
    if (fd >= 0 && close(fd)) {
        fputs("could not close native library\n", stderr);
        ok = 0;
    }
    if (!ar_posix_release(data, mapped))
        ok = 0;
    free(thin.members);
    free(identities);
    if (ok && result) {
        snapshots->symbols = symbols;
        symbols = NULL;
        *result = snapshots;
    } else if (!meo_release_linux_snapshots(snapshots)) {
        ok = 0;
    }
    native_free_symbols(symbols);
    return ok;
}

int meo_validate_linux_libraries(FILE *symbols, const char **libraries, size_t count) {
    return inspect_libraries(symbols, libraries, count, NULL);
}

int meo_stage_linux_libraries(FILE *symbols, const char **libraries, size_t count,
                              LinuxNativeSnapshots **result) {
    if (!result) {
        fputs("invalid native snapshot output\n", stderr);
        return 0;
    }
    return inspect_libraries(symbols, libraries, count, result);
}
