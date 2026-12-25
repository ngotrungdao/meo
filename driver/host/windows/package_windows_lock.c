#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../common/package_build_internal.h"

int package_local_lock(Graph *graph, Package *root, int update, int locked) {
    wchar_t temporary[MAX_PATH] = L"";
    wchar_t *path = package_join(root->root, L"meo.lock");
    FILE *file = NULL;
    char *expected = NULL, *actual = NULL;
    int expected_length = 0, actual_length = 0, ok = 0;
    if (!path) {
        fputs("cannot allocate lockfile path\n", stderr);
        goto cleanup;
    }
    DWORD attrs = GetFileAttributesW(path);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND) {
            fprintf(stderr, "cannot access meo.lock (Windows error %lu)\n", error);
            goto cleanup;
        }
        if (!update && !locked) {
            ok = 1;
            goto cleanup;
        }
        if (locked) {
            fputs("meo.lock is missing; run meoc update\n", stderr);
            goto cleanup;
        }
    } else if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        fputs("meo.lock must be a file\n", stderr);
        goto cleanup;
    }
    if (!GetTempFileNameW(root->root, L"vol", 0, temporary) ||
        !(file = _wfopen(temporary, L"wb"))) {
        fputs("cannot create temporary lockfile\n", stderr);
        goto cleanup;
    }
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
        if (!MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            fprintf(stderr, "cannot replace meo.lock (Windows error %lu)\n", GetLastError());
            goto cleanup;
        }
        temporary[0] = 0;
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
    if (!expected_doc.ok) {
        fprintf(stderr, "cannot parse generated lockfile: %s\n", expected_doc.errmsg);
    } else if (!actual_doc.ok) {
        fprintf(stderr, "invalid meo.lock: %s\n", actual_doc.errmsg);
    } else if (!package_lock_equal(expected_doc.toptab, actual_doc.toptab)) {
        fputs("meo.lock is stale; run meoc update\n", stderr);
    } else {
        ok = 1;
    }
    toml_free(expected_doc);
    toml_free(actual_doc);
cleanup:
    if (file && fclose(file))
        fputs("cannot close temporary lockfile\n", stderr);
    if (*temporary && !DeleteFileW(temporary)) {
        fprintf(stderr, "cannot remove temporary lockfile (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
    free(expected);
    free(actual);
    free(path);
    return ok;
}
