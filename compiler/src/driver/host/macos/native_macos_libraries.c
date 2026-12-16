#define _DARWIN_C_SOURCE 1
#include "native_macos_libraries.h"
#include "../../native/macho64/native_macho_archive.h"
#include "../../native/macho64/native_macho_dylib.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    dev_t device;
    ino_t inode;
} MacLibraryIdentity;

struct MacNativeSnapshots {
    int *fds;
    char **names;
    unsigned *current_versions, *compatibility_versions;
    size_t count;
    NativeSymbol *symbols;
    int deferred;
};

int vo4_release_macos_snapshots(MacNativeSnapshots *snapshots) {
    if (!snapshots)
        return 1;
    int ok = 1;
    for (size_t i = 0; i < snapshots->count; ++i) {
        if (snapshots->fds[i] >= 0 && close(snapshots->fds[i])) {
            fputs("could not close native library snapshot\n", stderr);
            ok = 0;
        }
        free(snapshots->names[i]);
    }
    free(snapshots->fds);
    free(snapshots->names);
    free(snapshots->current_versions);
    free(snapshots->compatibility_versions);
    native_free_symbols(snapshots->symbols);
    free(snapshots);
    return ok;
}

size_t vo4_macos_snapshot_count(const MacNativeSnapshots *snapshots) {
    return snapshots ? snapshots->count : 0;
}

int vo4_macos_snapshot_fd(const MacNativeSnapshots *snapshots, size_t index) {
    return snapshots->fds[index];
}

const char *vo4_macos_snapshot_name(const MacNativeSnapshots *snapshots, size_t index) {
    return snapshots->names[index];
}

unsigned vo4_macos_snapshot_current_version(const MacNativeSnapshots *snapshots, size_t index) {
    return snapshots->current_versions[index];
}

unsigned vo4_macos_snapshot_compatibility_version(const MacNativeSnapshots *snapshots, size_t index) {
    return snapshots->compatibility_versions[index];
}

int vo4_macos_snapshots_deferred(const MacNativeSnapshots *snapshots) {
    return snapshots && snapshots->deferred;
}

NativeSymbol *vo4_macos_snapshot_symbols(const MacNativeSnapshots *snapshots) {
    return snapshots ? snapshots->symbols : NULL;
}

static int snapshot_library(const unsigned char *data, size_t size) {
    char directory[] = "/tmp/vo4-native-XXXXXX";
    int dir = -1, writer = -1, reader = -1, created = 0, named = 0;
    struct stat written, read;
    if (!mkdtemp(directory))
        goto failure;
    created = 1;
    dir = open(directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dir < 0)
        goto failure;
    writer = openat(dir, "snapshot", O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0);
    if (writer < 0)
        goto failure;
    named = 1;
    if (fchmod(writer, 0400))
        goto failure;
    reader = openat(dir, "snapshot", O_RDONLY | O_CLOEXEC | O_NOFOLLOW, 0);
    if (reader < 0 || fstat(writer, &written) || fstat(reader, &read) ||
        !S_ISREG(written.st_mode) || written.st_dev != read.st_dev || written.st_ino != read.st_ino)
        goto failure;
    if (unlinkat(dir, "snapshot", 0))
        goto failure;
    named = 0;
    if (close(dir)) {
        dir = -1;
        goto failure;
    }
    dir = -1;
    if (rmdir(directory))
        goto failure;
    created = 0;
    size_t offset = 0;
    while (offset < size) {
        size_t chunk = size - offset > 1048576 ? 1048576 : size - offset;
        ssize_t count = write(writer, data + offset, chunk);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            goto failure;
        offset += (size_t)count;
    }
    if (close(writer)) {
        writer = -1;
        goto failure;
    }
    writer = -1;
    if (fstat(reader, &read) || read.st_nlink || read.st_size < 0 ||
        (uintmax_t)read.st_size != size)
        goto failure;
    if (reader < 3) {
        int next = fcntl(reader, F_DUPFD, 3);
        int closed = close(reader);
        reader = next;
        if (next < 0 || closed)
            goto failure;
    }
    int flags = fcntl(reader, F_GETFD);
    if (flags < 0 || fcntl(reader, F_SETFD, flags | FD_CLOEXEC))
        goto failure;
    return reader;
failure:
    fputs("could not prepare native library snapshot\n", stderr);
    if (named && unlinkat(dir, "snapshot", 0) && errno != ENOENT)
        fprintf(stderr, "could not remove native library snapshot in %s: %s\n", directory, strerror(errno));
    if (writer >= 0 && close(writer))
        fputs("could not close native library snapshot\n", stderr);
    if (reader >= 0 && close(reader))
        fputs("could not close native library snapshot\n", stderr);
    if (dir >= 0 && close(dir))
        fputs("could not close native library snapshot directory\n", stderr);
    if (created && rmdir(directory))
        fprintf(stderr, "could not remove native library snapshot directory %s: %s\n",
                directory, strerror(errno));
    return -1;
}

static int validate_libraries(FILE *symbol_file, const char **libraries, size_t count,
                              MacNativeSnapshots **result, int deferred) {
    NativeSymbol *symbols = NULL;
    MacLibraryIdentity *identities = NULL;
    size_t seen = 0;
    unsigned char *data = NULL;
    MacNativeSnapshots *snapshots = NULL;
    int fd = -1, ok = 0;
    if (result)
        *result = NULL;
    if (!count)
        return 1;
    if (!native_read_symbols(symbol_file, &symbols) || count > SIZE_MAX / sizeof(*identities) ||
        !(identities = calloc(count, sizeof(*identities)))) {
        fputs("could not prepare native library validation\n", stderr);
        goto cleanup;
    }
    if (result) {
        snapshots = calloc(1, sizeof(*snapshots));
        if (!snapshots || count > SIZE_MAX / sizeof(*snapshots->fds) ||
            count > SIZE_MAX / sizeof(*snapshots->names) ||
            count > SIZE_MAX / sizeof(*snapshots->current_versions) ||
            !(snapshots->fds = malloc(count * sizeof(*snapshots->fds))) ||
            !(snapshots->names = calloc(count, sizeof(*snapshots->names))) ||
            !(snapshots->current_versions = malloc(count * sizeof(*snapshots->current_versions))) ||
            !(snapshots->compatibility_versions = malloc(count * sizeof(*snapshots->compatibility_versions)))) {
            fputs("could not allocate native library snapshots\n", stderr);
            goto cleanup;
        }
        snapshots->deferred = deferred;
    }
#if defined(__aarch64__) || defined(__arm64__)
    const unsigned cpu = 0x0100000cu;
#elif defined(__x86_64__)
    const unsigned cpu = 0x01000007u;
#else
    fputs("unsupported macOS architecture\n", stderr);
    goto cleanup;
#endif
    for (size_t i = 0; i < count; ++i) {
        fd = open(libraries[i], O_RDONLY | O_CLOEXEC | O_NONBLOCK);
        struct stat info;
        if (fd < 0 || fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size < 0 ||
            (uintmax_t)info.st_size > SIZE_MAX) {
            fprintf(stderr, "could not read native library %zu\n", i + 1);
            goto cleanup;
        }
        int duplicate = 0;
        for (size_t j = 0; j < seen; ++j)
            if (info.st_ino && identities[j].inode &&
                info.st_dev == identities[j].device && info.st_ino == identities[j].inode)
                duplicate = 1;
        if (duplicate) {
            if (close(fd)) {
                fd = -1;
                fputs("could not close native library\n", stderr);
                goto cleanup;
            }
            fd = -1;
            continue;
        }
        identities[seen++] = (MacLibraryIdentity){info.st_dev, info.st_ino};
        size_t size = (size_t)info.st_size, offset = 0;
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
        const char *install_name;
        unsigned current_version, compatibility_version;
        const unsigned char *slice = data;
        size_t slice_size = size;
        if (!native_select_macho_slice(&slice, &slice_size, cpu)) {
            fprintf(stderr, "native library %zu is malformed, unsupported, or incompatible with macOS\n", i + 1);
            goto cleanup;
        }
        if (slice_size >= 8 && (!memcmp(slice, "!<arch>\n", 8) || !memcmp(slice, "!<thin>\n", 8))) {
            if (!result && !memcmp(slice, "!<arch>\n", 8)) {
                if (!native_inspect_macho_archive(slice, slice_size, cpu, symbols)) {
                    fprintf(stderr, "native library %zu is a malformed, unsupported, or incompatible "
                            "macOS static archive\n", i + 1);
                    goto cleanup;
                }
                for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
                    if (symbol->local_definitions)
                        ++symbol->providers;
                free(data);
                data = NULL;
                continue;
            }
            fprintf(stderr, "native library %zu is a static archive; macOS static archive inputs are not "
                    "supported for linking yet\n", i + 1);
            goto cleanup;
        }
        if (!native_inspect_macho_dylib(slice, slice_size, cpu, symbols, &install_name,
                                        &current_version, &compatibility_version)) {
            fprintf(stderr, "native library %zu is malformed, unsupported, or incompatible with macOS\n", i + 1);
            goto cleanup;
        }
        if (snapshots) {
            if (!strcmp(install_name, "/usr/lib/libSystem.B.dylib")) {
                fputs("native library install name conflicts with the macOS runtime\n", stderr);
                goto cleanup;
            }
            for (size_t j = 0; j < snapshots->count; ++j)
                if (!strcmp(install_name, snapshots->names[j])) {
                    fputs("multiple native libraries have the same install name\n", stderr);
                    goto cleanup;
                }
            size_t length = strlen(install_name) + 1;
            char *name = malloc(length);
            if (!name) {
                fputs("could not allocate native library install name\n", stderr);
                goto cleanup;
            }
            memcpy(name, install_name, length);
            int snapshot = deferred ? -1 : snapshot_library(slice, slice_size);
            if (!deferred && snapshot < 0) {
                free(name);
                goto cleanup;
            }
            snapshots->fds[snapshots->count] = snapshot;
            snapshots->current_versions[snapshots->count] = current_version;
            snapshots->compatibility_versions[snapshots->count] = compatibility_version;
            snapshots->names[snapshots->count++] = name;
        }
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
            if (symbol->local_definitions) {
                ++symbol->providers;
                if (snapshots)
                    symbol->mac_provider = snapshots->count - 1;
            }
        free(data);
        data = NULL;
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
    free(data);
    free(identities);
    if (ok && result) {
        snapshots->symbols = symbols;
        symbols = NULL;
        *result = snapshots;
    } else if (!vo4_release_macos_snapshots(snapshots)) {
        ok = 0;
    }
    native_free_symbols(symbols);
    return ok;
}

int vo4_validate_macos_native_emit(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    MacNativeValidation *native = context;
    return vo4_validate_linux_headers(&native->headers, generated, declarations, symbols) &&
           validate_libraries(symbols, native->libraries, native->library_count, NULL, 0);
}

int vo4_validate_macos_native_build(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    MacNativeValidation *native = context;
    if (native->require_pinned_libraries && native->library_count) {
        fputs("macOS runtime identity pinning for native libraries is not available; build refused\n", stderr);
        return 0;
    }
    if (!vo4_validate_linux_headers(&native->headers, generated, declarations, symbols))
        return 0;
    if (fseek(symbols, 0, SEEK_END) || ftell(symbols) < 0) {
        fputs("could not inspect external declarations\n", stderr);
        return 0;
    }
    if (ftell(symbols) && !native->library_count) {
        fputs("external functions require explicitly supplied native libraries\n", stderr);
        return 0;
    }
    return validate_libraries(symbols, native->libraries, native->library_count, &native->snapshots,
                              !native->allow_unsafe_snapshots);
}

int vo4_validate_macos_ios_build(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    MacNativeValidation *native = context;
    return vo4_validate_linux_headers(&native->headers, generated, declarations, symbols);
}
