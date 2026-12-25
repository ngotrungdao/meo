#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include "package_build_internal.h"

_Thread_local NativeUnits meo_link_units;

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

static int selected_input(Package *p, const char *path, MeoUsesSymbol uses, void *binding) {
    toml_datum_t rules = p->manifest.native_select;
    if (!uses || rules.type != TOML_TABLE) return 1;
    for (int i = 0; i < rules.u.tab.size; ++i) {
        if (strcmp(rules.u.tab.key[i], path)) continue;
        toml_datum_t names = rules.u.tab.value[i];
        int selected = 0;
        for (int j = 0; j < names.u.arr.size; ++j) {
            const char *name = names.u.arr.elem[j].u.str.ptr;
            int state = uses(binding, name);
            if (state < 0) {
                fprintf(stderr, "%s: unknown native.select symbol '%s' for '%s'\n", p->manifest_path, name, path);
                return -1;
            }
            selected |= state;
        }
        return selected;
    }
    return 1;
}

static int append_native_paths(Package *p, const char *target, toml_datum_t entries, const char *field,
                               const PackagePath ***paths, size_t *count, MeoUsesSymbol uses, void *binding) {
    if (entries.type == TOML_UNKNOWN)
        return 1;
    int single = entries.type == TOML_STRING;
    int total = single ? 1 : entries.u.arr.size;
    for (int i = 0; i < total; i++) {
        const char *item = single ? entries.u.str.ptr : entries.u.arr.elem[i].u.str.ptr;
        int selected = selected_input(p, item, uses, binding);
        if (selected < 0) return 0;
        if (!selected) continue;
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

/* Offsets survive growth of the assembled source. Blocks stay local to
   a file, but helper references may cross file boundaries. */
typedef struct NativeBlock {
    size_t begin, end;
    int automatic, live;
    struct NativeBlock *next;
} NativeBlock;

typedef struct {
    NativeBlock *items;
    size_t count, capacity;
} NativeBlocks;

static void *grow_index(void *items, size_t *capacity, size_t size) {
    if (*capacity > SIZE_MAX / 2 / size) return NULL;
    size_t next = *capacity ? 2 * *capacity : 8;
    void *grown = realloc(items, next * size);
    if (grown) *capacity = next;
    return grown;
}

static int add_block(NativeBlocks *blocks, size_t begin, size_t end, int automatic, int live) {
    if (blocks->count == blocks->capacity) {
        NativeBlock *items = grow_index(blocks->items, &blocks->capacity, sizeof(*items));
        if (!items) return 0;
        blocks->items = items;
    }
    blocks->items[blocks->count++] = (NativeBlock){begin, end, automatic, live, NULL};
    return 1;
}

static int index_blocks(NativeBlocks *blocks, char *part, size_t offset, MeoUsesSymbol uses, void *binding) {
    int inside = 0, automatic = 0, live = 1;
    char *begin = part, *line = part;
    while (*line) {
        char *end = line + strcspn(line, "\r\n");
        char *next = end + strspn(end, "\r\n");
        char *start = line + strspn(line, " \t");
        if (!strncmp(start, "// meo:", 7)) {
            if (!add_block(blocks, offset + (begin - part), offset + (line - part), automatic, live))
                return 0;
            char *tag = start + 7;
            if (inside) {
                if (strncmp(tag, "end", 3) || tag + 3 + strspn(tag + 3, " \t") != end) return 0;
                inside = automatic = 0;
                live = 1;
            } else {
                inside = 1;
                live = 0;
                automatic = !strncmp(tag, "auto", 4) && tag + 4 + strspn(tag + 4, " \t") == end;
                if (!automatic) {
                    if (strncmp(tag, "begin ", 6)) return 0;
                    char *name = tag + 6 + strspn(tag + 6, " \t");
                    if (name == end) return 0;
                    while (name < end) {
                        char *stop = name + strcspn(name, " \t\r\n");
                        char saved = *stop;
                        *stop = 0;
                        int state = uses(binding, name);
                        if (state < 0) fprintf(stderr, "unknown native block symbol '%s'\n", name);
                        *stop = saved;
                        if (state < 0) return 0;
                        live |= state;
                        name = stop + strspn(stop, " \t");
                    }
                }
            }
            begin = next;
        }
        line = next;
    }
    return !inside && add_block(blocks, offset + (begin - part), offset + (line - part), 0, 1);
}

static int identifier_byte(unsigned char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '_';
}

/* Both source and block storage are stable between assembly and compaction.
   One-based links survive growth of the helper array. */
typedef struct {
    const char *name;
    size_t length, next;
    NativeBlock *block;
} NativeHelper;

enum { HELPER_BUCKETS = 256 };
typedef struct {
    NativeHelper *items;
    size_t count, capacity, buckets[HELPER_BUCKETS];
} HelperIndex;

static size_t helper_bucket(const char *name, const char *end) {
    unsigned hash = 0;
    while (name < end) hash = hash * 33u + (unsigned char)*name++;
    return hash % HELPER_BUCKETS;
}

static int add_helper(HelperIndex *index, const char *name, const char *end, NativeBlock *block) {
    if (index->count == index->capacity) {
        NativeHelper *items = grow_index(index->items, &index->capacity, sizeof(*items));
        if (!items) return 0;
        index->items = items;
    }
    size_t *head = &index->buckets[helper_bucket(name, end)];
    index->items[index->count++] = (NativeHelper){name, (size_t)(end - name), *head, block};
    *head = index->count;
    return 1;
}

/* Only static function heads with the opening parenthesis on the same
   line are automatic. Macro-generated names require explicit triggers. */
static int index_helpers(HelperIndex *index, NativeBlocks *blocks, char *source,
                         MeoUsesSymbol uses, void *binding) {
    for (size_t i = 0; i < blocks->count; ++i) {
        NativeBlock *b = &blocks->items[i];
        if (!b->automatic) continue;
        int found = 0;
        for (char *line = source + b->begin; line < source + b->end; ) {
            char *end = line + strcspn(line, "\r\n");
            char *start = line + strspn(line, " \t");
            line = end + strspn(end, "\r\n");
            if (strncmp(start, "static ", 7)) continue;
            char *stop = start + strcspn(start, "(=;\r\n");
            if (*stop != '(') continue;
            while (stop > start && (stop[-1] == ' ' || stop[-1] == '\t')) --stop;
            char *name = stop;
            while (name > start && identifier_byte(name[-1])) --name;
            if (name == stop) continue;
            found = 1;
            char saved = *stop;
            *stop = 0;
            int live = uses(binding, name) > 0;
            *stop = saved;
            if (live) { b->live = 1; break; }
            if (!add_helper(index, name, stop, b)) return 0;
        }
        if (!found) {
            fputs("native auto block requires a static function head\n", stderr);
            return 0;
        }
    }
    return 1;
}

/* Mark before enqueueing so cycles and repeated names never rescan a
   block. As before, comments and strings can conservatively retain code. */
static void follow_references(const HelperIndex *index, NativeBlocks *blocks, const char *source) {
    NativeBlock *pending = NULL;
    for (size_t i = 0; i < blocks->count; ++i) {
        NativeBlock *b = &blocks->items[i];
        if (b->live) { b->next = pending; pending = b; }
    }
    while (pending) {
        NativeBlock *b = pending;
        pending = b->next;
        const char *end = source + b->end;
        for (const char *p = source + b->begin; p < end; ) {
            if (!identifier_byte(*p)) { ++p; continue; }
            const char *name = p++;
            while (p < end && identifier_byte(*p)) ++p;
            size_t length = (size_t)(p - name);
            for (size_t n = index->buckets[helper_bucket(name, p)]; n; ) {
                const NativeHelper *h = &index->items[n - 1];
                n = h->next;
                if (h->block->live || h->length != length || memcmp(h->name, name, length)) continue;
                h->block->live = 1;
                h->block->next = pending;
                pending = h->block;
            }
        }
    }
}

static int select_blocks(NativeBlocks *blocks, char *source, MeoUsesSymbol uses, void *binding) {
    HelperIndex index = {0};
    int ok = index_helpers(&index, blocks, source, uses, binding);
    if (ok && index.count) follow_references(&index, blocks, source);
    free(index.items);
    if (!ok) return 0;

    char *out = source;
    size_t next = 0;
    for (size_t i = 0; i < blocks->count; ++i) {
        NativeBlock b = blocks->items[i];
        size_t skip = b.live ? b.begin : b.end;
        for (; next < skip; ++next)
            if (source[next] == '\r' || source[next] == '\n') *out++ = source[next];
        if (b.live) {
            memmove(out, source + b.begin, b.end - b.begin);
            out += b.end - b.begin;
        }
        next = b.end;
    }
    *out = 0;
    return 1;
}

/* Assemble once in manifest order. Publish only a complete, owned buffer. */
char *package_read_native_sources(Package *p, const char *target, MeoUsesSymbol uses, void *binding) {
    toml_datum_t entries = p->manifest.native_sources;
    const PackagePath **paths = NULL;
    size_t count = 0, used = 0;
    char *source = NULL;
    NativeBlocks blocks = {0};
    if (!append_native_paths(p, target, entries, entries.type == TOML_STRING ? "source" : "sources",
                             &paths, &count, uses, binding))
        goto failed;
    for (size_t i = 0; i < count; ++i) {
        int length = 0;
        char *part = package_read_file(paths[i], &length);
        if (!part || !length || used > SIZE_MAX - (size_t)length - 2) {
            free(part);
            fprintf(stderr, "%s: invalid native source %zu\n", p->manifest_path, i + 1);
            goto failed;
        }
        if (uses && p->manifest.native_select.type == TOML_TABLE &&
            (!index_blocks(&blocks, part, used + (i != 0), uses, binding) || strlen(part) != (size_t)length)) {
            fprintf(stderr, "%s: malformed native selection block in source %zu\n", p->manifest_path, i + 1);
            free(part);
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
    if (blocks.count && !select_blocks(&blocks, source, uses, binding)) goto failed;
    goto done;
failed:
    free(source);
    source = NULL;
done:
    free(blocks.items);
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
        for (size_t i = 0; i < g->provider_count; i++)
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
           Meo function directly names its symbols. Imports alone cannot. */
        if (!p->omit_native || p->use_units)
            for (size_t j = 0; j < p->dep_count; j++) {
                Package *dep = p->deps[j];
                /* No Meo call graph exists for C-to-C references. */
                dep->uses_symbol = NULL;
                dep->omit_native = 0;
                dep->use_units = dep->manifest.native_units.type == TOML_ARRAY;
            }
        if (p->use_units && !append_native_paths(p, g->target, p->manifest.native_units, "units",
                                                  &paths->units.files, &paths->units.count, p->uses_symbol, p)) {
            ok = 0;
            break;
        }
        if (!p->omit_native && (!append_native_paths(p, g->target, p->manifest.native_headers, "headers", &paths->headers, &paths->header_count, p->uses_symbol, p) ||
            !append_native_paths(p, g->target, p->manifest.native_libraries, "libraries", &paths->libraries, &paths->library_count, p->uses_symbol, p))) {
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

