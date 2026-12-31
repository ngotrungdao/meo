#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

int package_write_local_lock(FILE *file, Graph *graph, Package *root) {
    size_t count = 0, capacity = 0;
    for (Package *p = graph->packages; p; p = p->next)
        capacity++;
    Package **packages = calloc(capacity, sizeof(*packages));
    if (!packages)
        return 0;
    order_packages(root, packages, &count);
    int ok = fprintf(file, "format = 1\n") >= 0;
    if (ok && graph->source_lock_digest[0]) ok = fprintf(file, "sources = \"%s\"\n", graph->source_lock_digest) >= 0;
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
            toml_datum_t git = toml_get(item, "git");
            if (path.type != TOML_STRING && git.type != TOML_STRING) {
                fputs("cannot lock an unsupported dependency\n", stderr);
                ok = 0;
                break;
            }
            ok = fprintf(file, "\n[[edges]]\nfrom = %llu\nto = %llu\nname = ",
                         (unsigned long long)i, (unsigned long long)dep->lock_id) >= 0 &&
                 write_string(file, dep->manifest.name) &&
                 fputs(path.type == TOML_STRING ? "\npath = " : "\ngit = ", file) != EOF &&
                 write_string(file, path.type == TOML_STRING ? path.u.str.ptr : git.u.str.ptr) && fputc('\n', file) != EOF;
        }
    }
    free(packages);
    return ok;
}

int package_lock_equal(toml_datum_t a, toml_datum_t b) {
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
            if (!package_lock_equal(a.u.arr.elem[i], b.u.arr.elem[i]))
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
            if (j == b.u.tab.size || !package_lock_equal(a.u.tab.value[i], b.u.tab.value[j]))
                return 0;
        }
        return 1;
    }
    return 0;
}

