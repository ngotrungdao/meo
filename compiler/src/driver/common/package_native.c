#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
    *paths = (NativePaths){0};
}

static void native_preorder(Package *p, Package **order, size_t *count) {
    if (p->native_index != SIZE_MAX)
        return;
    p->native_index = *count;
    order[(*count)++] = p;
    Package *dep;
    for (size_t i = 0; (dep = package_native_dependency(p, i)); i++)
        native_preorder(dep, order, count);
}

static PackagePath *adapter_path(const Package *p, const char *item, const char *target) {
    const char *slot = p->standard ? strstr(item, "{target}") : NULL;
    if (!slot)
        return package_path_from_utf8(item);
    if (!target || strstr(slot + sizeof("{target}") - 1, "{target}"))
        return NULL;
    size_t prefix = (size_t)(slot - item), length = strlen(target);
    if (strlen(item) > SIZE_MAX - length - 1)
        return NULL;
    char *expanded = malloc(strlen(item) + length + 1);
    if (!expanded)
        return NULL;
    memcpy(expanded, item, prefix);
    memcpy(expanded + prefix, target, length);
    strcpy(expanded + prefix + length, slot + sizeof("{target}") - 1);
    PackagePath *path = package_path_from_utf8(expanded);
    free(expanded);
    return path;
}

static int append_native_paths(Package *p, const char *target, toml_datum_t entries, const char *field,
                               const PackagePath ***paths, size_t *count) {
    if (entries.type == TOML_UNKNOWN)
        return 1;
    for (int i = 0; i < entries.u.arr.size; i++) {
        const char *item = entries.u.arr.elem[i].u.str.ptr;
        PackagePath *rel = adapter_path(p, item, target);
        PackagePath *candidate = rel && package_relative_path(rel) ? package_join(p->root, rel) : NULL;
        PackagePath *path = candidate ? package_canonical(candidate, 0) : NULL;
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
            if (package_path_equal((*paths)[j], path)) {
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
        const PackagePath **grown = realloc((void *)*paths, (*count + 1) * sizeof(**paths));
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
    if (!total)
        return 1;
    Package **order = calloc(total, sizeof(*order));
    size_t *incoming = calloc(total, sizeof(*incoming));
    if (!order || !incoming) {
        free(order);
        free(incoming);
        fputs("out of memory ordering package native paths\n", stderr);
        return 0;
    }
    if (root)
        native_preorder(root, order, &count);
    else
        for (size_t i = 0; i < STD_PACKAGE_COUNT; i++)
            if (g->providers[i])
                native_preorder(g->providers[i], order, &count);
    Package *dep;
    for (size_t i = 0; i < count; i++)
        for (size_t j = 0; (dep = package_native_dependency(order[i], j)); j++)
            incoming[dep->native_index]++;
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
        /* A live archive can depend on any declared archive even if no
           Vo4 function directly names its symbols. Imports alone cannot. */
        if (!p->omit_native)
            for (size_t j = 0; j < p->dep_count; j++)
                p->deps[j]->omit_native = 0;
        if (!p->omit_native && (!append_native_paths(p, g->target, p->manifest.native_headers, "headers", &paths->headers, &paths->header_count) ||
            !append_native_paths(p, g->target, p->manifest.native_libraries, "libraries", &paths->libraries, &paths->library_count))) {
            ok = 0;
            break;
        }
        for (size_t j = 0; (dep = package_native_dependency(p, j)); j++)
            incoming[dep->native_index]--;
    }
    free(order);
    free(incoming);
    return ok;
}

