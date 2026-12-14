#define _XOPEN_SOURCE 700
#include "native_archive.h"
#include "native_linux_libraries.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

typedef struct {
    dev_t device;
    ino_t inode;
    const char *path;
} LibraryIdentity;

int vo4_validate_linux_libraries(FILE *symbol_file, const char **libraries, size_t count) {
    NativeSymbol *symbols = NULL;
    LibraryIdentity *identities = NULL;
    size_t identity_count = 0;
    int fd = -1, ok = 0;
    unsigned char *data = NULL;
    if (!count)
        return 1;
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
        int valid = native_inspect_archive(data, size, symbols);
        free(data);
        data = NULL;
        if (!valid) {
            fprintf(stderr, "native library %zu is malformed, unsupported, or incompatible with Linux x86-64\n", i + 1);
            goto cleanup;
        }
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
            if (symbol->local_definitions)
                ++symbol->providers;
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
    native_free_symbols(symbols);
    return ok;
}
