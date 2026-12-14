#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>
#include <limits.h>
#include "package_build_internal.h"

static void order_packages(Package *p, Package **ordered, size_t *count) {
    if (p->lock_id != SIZE_MAX)
        return;
    p->lock_id = *count;
    ordered[(*count)++] = p;
    for (size_t i = 0; i < p->dep_count; i++)
        order_packages(p->deps[i], ordered, count);
}

static int write_string(FILE *file, const char *text) {
    if (fputc('"', file) == EOF)
        return 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (*p == '"' || *p == '\\') {
            if (fputc('\\', file) == EOF || fputc(*p, file) == EOF)
                return 0;
        } else if (*p < 0x20 || *p == 0x7f) {
            if (fprintf(file, "\\u%04x", (unsigned)*p) < 0)
                return 0;
        } else if (fputc(*p, file) == EOF) {
            return 0;
        }
    }
    return fputc('"', file) != EOF;
}

static int write_local_lock(FILE *file, Graph *graph, Package *root) {
    size_t count = 0, capacity = 0;
    for (Package *p = graph->packages; p; p = p->next)
        capacity++;
    Package **packages = calloc(capacity, sizeof(*packages));
    if (!packages)
        return 0;
    order_packages(root, packages, &count);
    int ok = fprintf(file, "format = 1\n") >= 0;
    for (size_t i = 0; ok && i < count; i++) {
        Package *p = packages[i];
        ok = fprintf(file, "\n[[packages]]\nid = %llu\nname = ",
                     (unsigned long long)i) >= 0 &&
             write_string(file, p->manifest.name) &&
             fputs("\nkind = ", file) != EOF &&
             write_string(file, p->manifest.kind) && fputc('\n', file) != EOF;
        for (size_t j = 0; ok && j < p->dep_count; j++) {
            Package *dep = p->deps[j];
            toml_datum_t item = toml_get(p->manifest.dependencies, dep->manifest.name);
            toml_datum_t path = toml_get(item, "path");
            if (path.type != TOML_STRING) {
                fputs("cannot lock an unsupported dependency\n", stderr);
                ok = 0;
                break;
            }
            ok = fprintf(file, "\n[[edges]]\nfrom = %llu\nto = %llu\nname = ",
                         (unsigned long long)i, (unsigned long long)dep->lock_id) >= 0 &&
                 write_string(file, dep->manifest.name) &&
                 fputs("\npath = ", file) != EOF &&
                 write_string(file, path.u.str.ptr) && fputc('\n', file) != EOF;
        }
    }
    free(packages);
    return ok;
}

static int lock_equal(toml_datum_t a, toml_datum_t b) {
    if (a.type != b.type)
        return 0;
    if (a.type == TOML_INT64)
        return a.u.int64 == b.u.int64;
    if (a.type == TOML_STRING)
        return a.u.str.len == b.u.str.len &&
               !memcmp(a.u.str.ptr, b.u.str.ptr, (size_t)a.u.str.len);
    if (a.type == TOML_ARRAY) {
        if (a.u.arr.size != b.u.arr.size)
            return 0;
        for (int i = 0; i < a.u.arr.size; i++)
            if (!lock_equal(a.u.arr.elem[i], b.u.arr.elem[i]))
                return 0;
        return 1;
    }
    if (a.type == TOML_TABLE) {
        if (a.u.tab.size != b.u.tab.size)
            return 0;
        for (int i = 0; i < a.u.tab.size; i++) {
            int j;
            for (j = 0; j < b.u.tab.size; j++)
                if (a.u.tab.len[i] == b.u.tab.len[j] &&
                    !memcmp(a.u.tab.key[i], b.u.tab.key[j], (size_t)a.u.tab.len[i]))
                    break;
            if (j == b.u.tab.size || !lock_equal(a.u.tab.value[i], b.u.tab.value[j]))
                return 0;
        }
        return 1;
    }
    return 0;
}

int package_local_lock(Graph *graph, Package *root, int update, int locked) {
    wchar_t temporary[MAX_PATH] = L"";
    wchar_t *path = package_join(root->root, L"vo4.lock");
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
            fprintf(stderr, "cannot access vo4.lock (Windows error %lu)\n", error);
            goto cleanup;
        }
        if (!update && !locked) {
            ok = 1;
            goto cleanup;
        }
        if (locked) {
            fputs("vo4.lock is missing; run vo4c update\n", stderr);
            goto cleanup;
        }
    } else if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        fputs("vo4.lock must be a file\n", stderr);
        goto cleanup;
    }
    if (!GetTempFileNameW(root->root, L"vol", 0, temporary) ||
        !(file = _wfopen(temporary, L"wb"))) {
        fputs("cannot create temporary lockfile\n", stderr);
        goto cleanup;
    }
    if (!write_local_lock(file, graph, root)) {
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
            fprintf(stderr, "cannot replace vo4.lock (Windows error %lu)\n", GetLastError());
            goto cleanup;
        }
        temporary[0] = 0;
        if (puts("updated vo4.lock") == EOF || fflush(stdout)) {
            fputs("updated vo4.lock but could not report success\n", stderr);
            goto cleanup;
        }
        ok = 1;
        goto cleanup;
    }
    expected = package_read_file(temporary, &expected_length);
    actual = package_read_file(path, &actual_length);
    if (!expected || !actual) {
        fputs("cannot read vo4.lock or its expected graph\n", stderr);
        goto cleanup;
    }
    toml_result_t expected_doc = toml_parse(expected, expected_length);
    toml_result_t actual_doc = toml_parse(actual, actual_length);
    if (!expected_doc.ok) {
        fprintf(stderr, "cannot parse generated lockfile: %s\n", expected_doc.errmsg);
    } else if (!actual_doc.ok) {
        fprintf(stderr, "invalid vo4.lock: %s\n", actual_doc.errmsg);
    } else if (!lock_equal(expected_doc.toptab, actual_doc.toptab)) {
        fputs("vo4.lock is stale; run vo4c update\n", stderr);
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

