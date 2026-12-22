#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include "package_build_internal.h"

_Thread_local NativeUnits vo4_link_units;

void package_free_native_paths(NativePaths *paths) {
    for (size_t i = 0; i < paths->header_count; i++)
        free((void *)paths->headers[i]);
    for (size_t i = 0; i < paths->library_count; i++)
        free((void *)paths->libraries[i]);
    for (size_t i = 0; i < paths->units.count; i++) free((void *)paths->units.files[i]);
    free(paths->units.files);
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

static PackagePath *adapter_path(const char *item, const char *target) {
    const char *slot = strstr(item, "{target}");
    int os = !slot;
    if (os) slot = strstr(item, "{os}");
    if (!slot) return package_path_from_utf8(item);
    if (!target || !*target || strstr(slot + 1, "{target}") ||
        (os ? strstr(slot + 1, "{os}") : strstr(item, "{os}")))
        return NULL;
    size_t prefix = (size_t)(slot - item);
    size_t length = os ? strcspn(target, "-") : strlen(target);
    if (strlen(item) > SIZE_MAX - length - 1)
        return NULL;
    char *expanded = malloc(strlen(item) + length + 1);
    if (!expanded)
        return NULL;
    memcpy(expanded, item, prefix);
    memcpy(expanded + prefix, target, length);
    strcpy(expanded + prefix + length, slot + (os ? strlen("{os}") : strlen("{target}")));
    PackagePath *path = package_path_from_utf8(expanded);
    free(expanded);
    return path;
}

static int append_native_paths(Package *p, const char *target, toml_datum_t entries, const char *field,
                               const PackagePath ***paths, size_t *count) {
    if (entries.type == TOML_UNKNOWN)
        return 1;
    int single = entries.type == TOML_STRING;
    int total = single ? 1 : entries.u.arr.size;
    for (int i = 0; i < total; i++) {
        const char *item = single ? entries.u.str.ptr : entries.u.arr.elem[i].u.str.ptr;
        PackagePath *rel = adapter_path(item, target);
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
        if (!strcmp(field, "units")) {
            char *name = package_path_to_utf8(path);
            size_t n = name ? strlen(name) : 0;
            int valid = n > 2 && !strcmp(name + n - 2, ".c");
            free(name);
            if (!valid) {
                fprintf(stderr, "%s: native.units requires .c files\n", p->manifest_path);
                free(path);
                return 0;
            }
        }
        int duplicate = 0;
        for (size_t j = 0; j < *count; j++)
            if (package_path_equal((*paths)[j], path)) {
                duplicate = 1;
                break;
            }
        if (duplicate) {
            free(path);
            if (!strcmp(field, "units") || !strcmp(field, "sources")) {
                fprintf(stderr, "%s: duplicate native.%s path\n", p->manifest_path, field);
                return 0;
            }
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

/* Assemble once in manifest order. Publish only a complete, owned buffer. */
char *package_read_native_sources(Package *p, const char *target) {
    toml_datum_t entries = p->manifest.native_sources;
    const PackagePath **paths = NULL;
    size_t count = 0, used = 0;
    char *source = NULL;
    if (!append_native_paths(p, target, entries, entries.type == TOML_STRING ? "source" : "sources",
                             &paths, &count))
        goto failed;
    for (size_t i = 0; i < count; ++i) {
        int length = 0;
        char *part = package_read_file(paths[i], &length);
        if (!part || !length || used > SIZE_MAX - (size_t)length - 2) {
            free(part);
            fprintf(stderr, "%s: invalid native source %zu\n", p->manifest_path, i + 1);
            goto failed;
        }
        if (!i) {
            source = part;
            used = (size_t)length;
            continue;
        }
        char *grown = realloc(source, used + (size_t)length + 2);
        if (!grown) {
            free(part);
            goto failed;
        }
        source = grown;
        source[used++] = '\n';
        memcpy(source + used, part, (size_t)length + 1);
        used += (size_t)length;
        free(part);
    }
    goto done;
failed:
    free(source);
    source = NULL;
done:
    for (size_t i = 0; i < count; ++i) free((void *)paths[i]);
    free(paths);
    return source;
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
        if (!p->omit_native || p->use_units)
            for (size_t j = 0; j < p->dep_count; j++) {
                Package *dep = p->deps[j];
                dep->omit_native = 0;
                dep->use_units = dep->manifest.native_units.type == TOML_ARRAY;
            }
        if (p->use_units && !append_native_paths(p, g->target, p->manifest.native_units, "units",
                                                  &paths->units.files, &paths->units.count)) {
            ok = 0;
            break;
        }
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

