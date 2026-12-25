#define _XOPEN_SOURCE 700
#include "../../common/package_build_internal.h"
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

int package_local_lock(Graph *graph, Package *root, int update, int locked) {
    PackagePath *path = package_join_utf8(root->root, "meo.lock");
    char *expected = NULL, *actual = NULL, *temporary = NULL;
    int expected_length = 0, actual_length = 0, ok = 0, fd = -1, created = 0;
    FILE *file = NULL;
    struct stat info;
    if (!path) {
        fputs("cannot allocate lockfile path\n", stderr);
        goto cleanup;
    }
    if (stat(path, &info)) {
        if (errno != ENOENT) {
            fprintf(stderr, "cannot access meo.lock: %s\n", strerror(errno));
            goto cleanup;
        }
        if (locked) {
            fputs("meo.lock is missing; run meoc update\n", stderr);
            goto cleanup;
        }
        if (!update) {
            ok = 1;
            goto cleanup;
        }
    } else if (!S_ISREG(info.st_mode)) {
        fputs("meo.lock must be a file\n", stderr);
        goto cleanup;
    }
    size_t length = strlen(path);
    if (length > SIZE_MAX - sizeof(".tmp-XXXXXX") ||
        !(temporary = malloc(length + sizeof(".tmp-XXXXXX")))) {
        fputs("cannot allocate temporary lockfile path\n", stderr);
        goto cleanup;
    }
    sprintf(temporary, "%s.tmp-XXXXXX", path);
    fd = mkstemp(temporary);
    if (fd >= 0)
        created = 1;
    if (fd < 0) {
        fputs("cannot create temporary lockfile\n", stderr);
        goto cleanup;
    }
    mode_t mask = umask(0);
    umask(mask);
    if (fchmod(fd, 0666 & ~mask) || !(file = fdopen(fd, "wb"))) {
        fputs("cannot prepare temporary lockfile\n", stderr);
        goto cleanup;
    }
    fd = -1;
    if (!package_write_local_lock(file, graph, root)) {
        fputs("cannot write temporary lockfile\n", stderr);
        goto cleanup;
    }
    if (fclose(file)) {
        file = NULL;
        fputs("cannot finish temporary lockfile\n", stderr);
        goto cleanup;
    }
    file = NULL;
    if (update) {
        if (rename(temporary, path)) {
            fprintf(stderr, "cannot replace meo.lock: %s\n", strerror(errno));
            goto cleanup;
        }
        free(temporary);
        temporary = NULL;
        created = 0;
        if (puts("updated meo.lock") == EOF || fflush(stdout)) {
            fputs("updated meo.lock but could not report success\n", stderr);
            goto cleanup;
        }
        ok = 1;
        goto cleanup;
    }
    expected = package_read_file(temporary, &expected_length);
    actual = package_read_file(path, &actual_length);
    if (!expected || !actual) {
        fputs("cannot read meo.lock or its expected graph\n", stderr);
        goto cleanup;
    }
    toml_result_t expected_doc = toml_parse(expected, expected_length);
    toml_result_t actual_doc = toml_parse(actual, actual_length);
    if (!expected_doc.ok)
        fprintf(stderr, "cannot parse generated lockfile: %s\n", expected_doc.errmsg);
    else if (!actual_doc.ok)
        fprintf(stderr, "invalid meo.lock: %s\n", actual_doc.errmsg);
    else if (!package_lock_equal(expected_doc.toptab, actual_doc.toptab))
        fputs("meo.lock is stale; run meoc update\n", stderr);
    else
        ok = 1;
    toml_free(expected_doc);
    toml_free(actual_doc);
cleanup:
    if (file && fclose(file)) {
        fputs("cannot close temporary lockfile\n", stderr);
        ok = 0;
    }
    if (fd >= 0 && close(fd)) {
        fputs("cannot close temporary lockfile descriptor\n", stderr);
        ok = 0;
    }
    if (created && unlink(temporary) && errno != ENOENT) {
        fprintf(stderr, "cannot remove temporary lockfile: %s\n", strerror(errno));
        ok = 0;
    }
    free(temporary);
    free(expected);
    free(actual);
    free(path);
    return ok;
}
