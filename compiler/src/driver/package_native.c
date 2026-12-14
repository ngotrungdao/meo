#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>
#include <limits.h>
#include "package_build_internal.h"

void package_free_native_paths(NativePaths *paths) {
    for (size_t i = 0; i < paths->header_count; i++)
        free((void *)paths->headers[i]);
    for (size_t i = 0; i < paths->library_count; i++)
        free((void *)paths->libraries[i]);
    free(paths->headers);
    free(paths->libraries);
}

static void native_preorder(Package *p, Package **order, size_t *count) {
    if (p->native_index != SIZE_MAX)
        return;
    p->native_index = *count;
    order[(*count)++] = p;
    for (size_t i = 0; i < p->dep_count; i++)
        native_preorder(p->deps[i], order, count);
}

static int append_native_paths(Package *p, toml_datum_t entries, const char *field,
                               const wchar_t ***paths, size_t *count) {
    if (entries.type == TOML_UNKNOWN)
        return 1;
    for (int i = 0; i < entries.u.arr.size; i++) {
        const char *item = entries.u.arr.elem[i].u.str.ptr;
        wchar_t *rel = package_wide(item);
        wchar_t *candidate = rel && package_relative_path(rel) ? package_join(p->root, rel) : NULL;
        wchar_t *path = candidate ? package_canonical(candidate, 0) : NULL;
        free(rel);
        free(candidate);
        if (!path || !package_inside(p->root, path)) {
            fprintf(stderr, "%s: native.%s path '%s' must name a file inside the package\n",
                    p->manifest_path, field, item);
            free(path);
            return 0;
        }
        int duplicate = 0;
        for (size_t j = 0; j < *count; j++)
            if (!wcscmp((*paths)[j], path)) {
                duplicate = 1;
                break;
            }
        if (duplicate) {
            free(path);
            continue;
        }
        if (*count == SIZE_MAX / sizeof(**paths)) {
            free(path);
            fputs("too many package native paths\n", stderr);
            return 0;
        }
        const wchar_t **grown = realloc((void *)*paths, (*count + 1) * sizeof(**paths));
        if (!grown) {
            free(path);
            fputs("out of memory collecting package native paths\n", stderr);
            return 0;
        }
        *paths = grown;
        (*paths)[(*count)++] = path;
    }
    return 1;
}

int package_collect_native_paths(Graph *g, Package *root, NativePaths *paths) {
    size_t total = 0, count = 0;
    for (Package *p = g->packages; p; p = p->next)
        total++;
    Package **order = calloc(total, sizeof(*order));
    size_t *incoming = calloc(total, sizeof(*incoming));
    if (!order || !incoming) {
        free(order);
        free(incoming);
        fputs("out of memory ordering package native paths\n", stderr);
        return 0;
    }
    native_preorder(root, order, &count);
    for (size_t i = 0; i < count; i++)
        for (size_t j = 0; j < order[i]->dep_count; j++)
            incoming[order[i]->deps[j]->native_index]++;
    int ok = 1;
    for (size_t processed = 0; processed < count; processed++) {
        size_t i = 0;
        while (i < count && incoming[i] != 0)
            i++;
        if (i == count) {
            fputs("cannot order package native dependencies\n", stderr);
            ok = 0;
            break;
        }
        Package *p = order[i];
        incoming[i] = SIZE_MAX;
        if (!append_native_paths(p, p->manifest.native_headers, "headers", &paths->headers, &paths->header_count) ||
            !append_native_paths(p, p->manifest.native_libraries, "libraries", &paths->libraries, &paths->library_count)) {
            ok = 0;
            break;
        }
        for (size_t j = 0; j < p->dep_count; j++)
            incoming[p->deps[j]->native_index]--;
    }
    free(order);
    free(incoming);
    return ok;
}

