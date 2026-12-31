#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <limits.h>
#include "package_build_internal.h"
#include "unit_check.h"

_Thread_local NativeUnits meo_link_units;

int package_free_native_paths(NativePaths *paths) {
    int ok = 1;
    for (size_t i = 0; i < paths->wrapped_headers.count; ++i)
        if (!package_remove_unit((PackagePath *)paths->wrapped_headers.files[i])) {
            fputs("cannot remove staged validation header\n", stderr);
            ok = 0;
        }
    free(paths->wrapped_headers.files);
    for (size_t i = 0; i < paths->staged.dir_count; ++i)
        free((void *)paths->staged.dirs[i]);
    free(paths->staged.dirs);
    for (size_t i = 0; i < paths->staged.framework_count; ++i)
        free((void *)paths->staged.frameworks[i].name);
    free(paths->staged.frameworks);
    for (size_t i = 0; i < paths->header_count; i++)
        free((void *)paths->headers[i]);
    for (size_t i = 0; i < paths->library_count; i++)
        free((void *)paths->libraries[i]);
    for (size_t i = 0; i < paths->staged.count; ++i) {
        PackagePath *path = (PackagePath *)paths->staged.files[i];
        if (path == paths->units.files[i]) continue;
        if (!package_remove_unit(path)) {
            fputs("cannot remove staged C unit\n", stderr);
            ok = 0;
        }
        free(path);
    }
    while (paths->staged.checks) {
        MeoUnitCheck *check = paths->staged.checks;
        paths->staged.checks = check->next;
        if (check->ir && !package_remove_unit(check->ir)) {
            fputs("cannot remove native ownership check file\n", stderr);
            ok = 0;
        }
        free(check->ir);
        free(check->reserved);
        free(check);
    }
    free(paths->trace);
    free(paths->staged.files);
    for (size_t i = 0; i < paths->units.count; i++) free((void *)paths->units.files[i]);
    free(paths->units.files);
    free(paths->headers);
    free(paths->libraries);
    *paths = (NativePaths){0};
    return ok;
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
        PackagePath *candidate = rel && package_relative_path(rel) ? package_join(p->native_root, rel) : NULL;
        PackagePath *path = candidate ? package_canonical(candidate, 0) : NULL;
        free(rel);
        free(candidate);
        if (!path || !package_inside(p->native_root, path)) {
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
/* Keep the original selected inputs after the compiler arena expires.
   The backend may only report a temporary object name on a link failure. */
static int native_note(NativePaths *paths, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(NULL, 0, fmt, args);
    va_end(args);
    if (n < 0 || (size_t)n >= SIZE_MAX - paths->trace_length) return 0;
    char *text = realloc(paths->trace, paths->trace_length + (size_t)n + 1);
    if (!text) return 0;
    paths->trace = text;
    va_start(args, fmt);
    int written = vsnprintf(text + paths->trace_length, (size_t)n + 1, fmt, args);
    va_end(args);
    if (written != n) {
        text[paths->trace_length] = 0;
        return 0;
    }
    paths->trace_length += (size_t)n;
    return 1;
}

/* Definitions are scoped even when multiple providers share generated C. */
static int macros(Package *p, NativePaths *buffer, int begin) {
    toml_datum_t defs = p->manifest.defines;
    if (defs.type != TOML_TABLE) return 1;
    for (int i = 0; i < defs.u.tab.size; ++i) {
        const char *key = defs.u.tab.key[i];
        if (begin) {
            if (!native_note(buffer, "\n#pragma push_macro(\"%s\")\n#undef %s\n#define %s (%lld)\n",
                             key, key, key, (long long)defs.u.tab.value[i].u.int64)) return 0;
        } else if (!native_note(buffer, "\n#pragma pop_macro(\"%s\")\n", key)) return 0;
    }
    return 1;
}

static int write_macros(FILE *file, Package *p, int begin) {
    NativePaths buffer = {0};
    int ok = macros(p, &buffer, begin) && (!buffer.trace || fputs(buffer.trace, file) != EOF);
    free(buffer.trace);
    return ok;
}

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
    if (source && p->manifest.defines.type == TOML_TABLE) {
        NativePaths text = {0};
        if (!macros(p, &text, 1) || !native_note(&text, "%s", source) || !macros(p, &text, 0)) {
            free(text.trace);
            goto failed;
        }
        free(source);
        source = text.trace;
    }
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

/* A canonical absolute include preserves the unit's own directory for
   quoted sibling includes. Never escape into a second directive. */
static int include_unit_input(FILE *out, const PackagePath *file) {
    char *name = package_path_to_utf8(file);
    if (!name) return 0;
#ifdef _WIN32
    for (char *p = name; *p; ++p)
        if (*p == '\\') *p = '/';
#endif
    int ok = !strpbrk(name, "\"\r\n") && !strstr(name, "??") &&
             fprintf(out, "#include \"%s\"\n", name) > 0;
    if (!ok) fprintf(stderr, "cannot include native path '%s' in C unit\n", name);
    free(name);
    return ok;
}

static int note_paths(NativePaths *paths, const char *kind, const PackagePath **files,
                      size_t start, size_t count) {
    for (size_t i = start; i < count; ++i) {
        char *name = package_path_to_utf8(files[i]);
        int ok = name && native_note(paths, "  %s %zu: %s\n", kind, i + 1, name);
        free(name);
        if (!ok) return 0;
    }
    return 1;
}

static int note_provider(Package *p, NativePaths *paths, const MeoNativeContract *contracts,
                         const char *target, size_t first_unit, size_t headers, size_t libraries) {
    if (first_unit == paths->units.count && headers == paths->header_count &&
        libraries == paths->library_count) return 1;
    if (!native_note(paths, "%s: selected native inputs for %s\n",
                     p->manifest_path, target ? target : "current target")) return 0;
    for (const MeoNativeContract *c = contracts; c; c = c->next) {
        if (c->owner != p) continue;
        for (MeoNativeImport *f = c->imports; f; f = f->next)
            if ((!f->unit_import || *f->unit_import) &&
                !native_note(paths, "  %s:%d:%zu: %s C binding '%s'\n",
                             f->path ? f->path : p->manifest_path, f->line, f->column,
                             f->linked ? "linked" : "source", f->name)) return 0;
    }
    if (first_unit != paths->units.count) {
        toml_datum_t src = p->manifest.native_sources;
        int single = src.type == TOML_STRING;
        int count = single ? 1 : src.type == TOML_ARRAY ? src.u.arr.size : 0;
        for (int i = 0; i < count; ++i) {
            const char *name = single ? src.u.str.ptr : src.u.arr.elem[i].u.str.ptr;
            if (selected_input(p, name, p->uses_symbol, p) > 0 &&
                !native_note(paths, "  source: %s\n", name)) return 0;
        }
        if (!native_note(paths, "  Check native.units against the same declarations as the Meo binding.\n"))
            return 0;
    }
    return note_paths(paths, "unit", paths->units.files, first_unit, paths->units.count) &&
           note_paths(paths, "header", paths->headers, headers, paths->header_count) &&
           note_paths(paths, "library", paths->libraries, libraries, paths->library_count);
}

/* Clang -E -dI expands package headers and macros. Replay only the direct
   system includes so the shared C file gets one copy of the SDK types. */
#define ADAPTER_SPLIT "MEO_PRIVATE_INLINE_BOUNDARY_144B"
static int split_adapter(char *text, FILE *header, char **source) {
    int system = 0, body = 0;
    char *pending = NULL, *dst = text;
    for (char *line = text; line && *line;) {
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        size_t n = strlen(line);
        if (n && line[n-1] == '\r') line[--n] = 0;
        char *emit = NULL;
        if (!strncmp(line, "# ", 2) && strrchr(line, '"')) {
            char *flags = strrchr(line, '"') + 1;
            int sdk = strstr(flags, " 3") != NULL;
            if (strstr(flags, " 1")) {
                if (sdk && !system) emit = pending;
                pending = NULL;
            }
            system = sdk;
        } else if (!system && !strncmp(line, "#include ", 9)) {
            pending = line;
        } else if (!system && !strcmp(line, ADAPTER_SPLIT)) {
            if (body) return 0;
            body = 1;
        } else if (!system && n) {
            emit = line;
        }
        if (emit) {
            if (body) {
                size_t len = strlen(emit);
                memmove(dst, emit, len);
                dst += len;
                *dst++ = '\n';
            } else if (!header || fprintf(header, "%s\n", emit) < 0) return 0;
        }
        line = next;
    }
    if (!body) return 0;
    *dst = 0;
    *source = text;
    return 1;
}

static int isolate_adapter(Graph *g, Package *p, NativePaths *paths, size_t first, size_t dir) {
    size_t count = paths->staged.dir_count - dir;
    int headers = first < paths->header_count;
    if ((!count && p->manifest.defines.type != TOML_TABLE) ||
        (!headers && !p->native_source)) return 1;
    if (!g->preprocess) return 0;
    PackagePath *input = NULL, *output = NULL;
    FILE *file = package_open_unit(&input);
    if (!file) return 0;
    int ok = write_macros(file, p, 1);
    for (size_t i = first; ok && i < paths->header_count; ++i)
        ok = include_unit_input(file, paths->headers[i]);
    if (fprintf(file, "\n" ADAPTER_SPLIT "\n%s\n", p->native_source ? p->native_source : "") < 0)
        ok = 0;
    if (fclose(file) || !ok) goto failed;
    file = package_open_unit(&output);
    if (!file || fclose(file) || !g->preprocess(input, output, paths->staged, dir, count, MEO_INLINE_ADAPTER))
        goto failed;
    FILE *header = NULL;
    if (headers) {
        NativeUnits *list = &paths->wrapped_headers;
        const PackagePath **grown = realloc(list->files, (list->count + 1) * sizeof *grown);
        if (!grown) goto failed;
        list->files = grown;
        PackagePath *temp = NULL;
        header = package_open_unit(&temp);
        if (!header) goto failed;
        list->files[list->count++] = temp;
        for (size_t i = first; i < paths->header_count; ++i) free((void *)paths->headers[i]);
        paths->headers[first] = temp;
        paths->header_count = first + 1;
    }
    int length = 0;
    char *text = package_read_file(output, &length);
    ok = text && split_adapter(text, header, &p->prepared_source);
    if (!ok) free(text);
    if (header && fclose(header)) ok = 0;
    goto done;
failed:
    ok = 0;
done:
    if (!package_remove_unit(input)) ok = 0;
    if (output && !package_remove_unit(output)) ok = 0;
    free(input);
    free(output);
    return ok;
}

static int collect_settings(Package *p, NativeUnits *units) {
    toml_datum_t frameworks = p->manifest.frameworks;
    if (frameworks.type == TOML_ARRAY) {
        for (int i = 0; i < frameworks.u.arr.size; ++i) {
            const char *name = frameworks.u.arr.elem[i].u.str.ptr;
            size_t n = units->framework_count, j = 0;
            while (j < n && strcmp(name, units->frameworks[j].name)) ++j;
            if (j < n) continue;
            if (n >= SIZE_MAX / sizeof *units->frameworks) return 0;
            MeoFramework *next = realloc(units->frameworks, (n + 1) * sizeof *next);
            if (!next) return 0;
            units->frameworks = next;
            size_t length = strlen(name) + 1, path = strlen(p->manifest_path) + 1;
            if (path > SIZE_MAX - length) return 0;
            char *copy = malloc(length + path);
            if (!copy) return 0;
            memcpy(copy, name, length);
            memcpy(copy + length, p->manifest_path, path);
            units->frameworks[units->framework_count++] =
                (MeoFramework){copy, copy + length, frameworks.u.arr.elem[i].u.str.line};
        }
    }
    toml_datum_t dirs = p->manifest.include_dirs;
    if (dirs.type != TOML_ARRAY) return 1;
    for (int i = 0; i < dirs.u.arr.size; ++i) {
        const char *item = dirs.u.arr.elem[i].u.str.ptr;
        PackagePath *candidate = package_join_utf8(p->native_root, item);
        PackagePath *dir = candidate ? package_canonical(candidate, 1) : NULL;
        free(candidate);
        if (!dir || !package_inside(p->native_root, dir)) {
            fprintf(stderr, "%s: native.include_dirs '%s' must name a directory inside the package\n",
                    p->manifest_path, item);
            free(dir);
            return 0;
        }
        for (size_t j = 0; j < units->dir_count; ++j)
            if (package_path_equal(dir, units->dirs[j])) {
                fprintf(stderr, "%s: duplicate native.include_dirs '%s'\n", p->manifest_path, item);
                free(dir);
                return 0;
            }
        const PackagePath **next = units->dir_count < SIZE_MAX / sizeof *next ?
            realloc(units->dirs, (units->dir_count + 1) * sizeof *next) : NULL;
        if (!next) { free(dir); return 0; }
        units->dirs = next;
        units->dirs[units->dir_count++] = dir;
    }
    return 1;
}

static MeoUnitCheck *new_unit_check(NativeUnits *units) {
    MeoUnitCheck *check = calloc(1, sizeof *check);
    if (!check) return NULL;
    check->index = units->count;
    check->next = units->checks;
    units->checks = check;
    FILE *file = package_open_unit(&check->ir);
    return file && !fclose(file) ? check : NULL;
}

/* Copy only foreign source names while the invocation arena is live.
   Each partial allocation is already owned by package_free_native_paths. */
static int reserve_imports(NativeUnits *units, Package *owner, const MeoNativeContract *all, size_t first_dir, int isolate) {
    MeoUnitCheck *check = NULL;
    size_t used = 0;
    for (const MeoNativeContract *c = all; c; c = c->next) {
        if (!c->prototypes || c->owner == owner) continue;
        for (MeoNativeImport *f = c->imports; f; f = f->next) {
            if (f->linked) continue;
            if (!check && !(check = new_unit_check(units))) return 0;
            size_t n = strlen(f->name) + 1;
            if (n >= SIZE_MAX - used) return 0;
            char *names = realloc(check->reserved, used + n + 1);
            if (!names) return 0;
            check->reserved = names;
            memcpy(names + used, f->name, n);
            used += n;
            names[used] = 0;
        }
    }
    /* Compile each independent unit with just its owner's search roots. */
    if (isolate && !check && !(check = new_unit_check(units))) return 0;
    if (check) {
        check->dir_start = first_dir;
        check->dir_count = units->dir_count - first_dir;
    }
    return 1;
}

static int stage_units(Graph *g, Package *p, NativePaths *paths, const MeoNativeContract *contracts,
                       size_t headers, size_t first_dir, int isolate) {
    NativeUnits *units = &paths->units, *staged = &paths->staged;
    if (units->count == staged->count) return 1;
    /* append_native_paths has already checked the allocation bound. */
    const PackagePath **grown = realloc(staged->files, units->count * sizeof(*grown));
    if (!grown) return 0;
    staged->files = grown;
    const MeoNativeContract *all = contracts;
    while (contracts && (contracts->owner != p || !contracts->prototypes)) contracts = contracts->next;
    int mixed = contracts && p->manifest.native_linked_symbols.type == TOML_ARRAY;
    while (staged->count < units->count) {
        if (!reserve_imports(staged, p, all, first_dir, isolate || mixed)) return 0;
        const PackagePath *original = units->files[staged->count];
        /* A transitive C-only dependency has no Meo declaration to check. */
        if (!contracts && p->manifest.defines.type != TOML_TABLE) {
            staged->files[staged->count++] = original;
            continue;
        }
        PackagePath *path = NULL;
        FILE *file = package_open_unit(&path);
        if (!file) return 0;
        staged->files[staged->count++] = path;
        /* Only typedef-dependent contracts need the package's C declarations
           first. Both orders must check the prototype before the unit body. */
        int after_headers = contracts && contracts->requires_headers;
        int ok = fputs("#include <stdint.h>\n#include <stddef.h>\n", file) != EOF &&
                 (!contracts || after_headers || fputs(contracts->prototypes, file) != EOF) &&
                 write_macros(file, p, 1);
        if (package_source_headers(p) || after_headers)
            for (size_t i = headers; ok && i < paths->header_count; ++i)
                ok = include_unit_input(file, paths->headers[i]);
        if (ok && after_headers) ok = fputs(contracts->prototypes, file) != EOF;
        if (ok) ok = include_unit_input(file, original);
        if (fclose(file)) ok = 0;
        if (!ok) return 0;
        if (mixed) {
            /* Inspect only selected units. Use the same private IR at link
               time so preprocessing and final code cannot disagree. */
            MeoUnitCheck *check = staged->checks;
            if (!g->preprocess || !g->preprocess(path, check->ir, *staged,
                    check->dir_start, check->dir_count, g->unit_mode) ||
                !meo_inspect_unit(check, contracts->imports)) return 0;
            check->prepared = 1;
        }
    }
    if (mixed)
        for (MeoNativeImport *f = contracts->imports; f; f = f->next)
            if (f->unit_import && *f->unit_import) p->omit_native = 0;
    return 1;
}

int package_collect_native_paths(Graph *g, Package *root, NativePaths *paths,
                                 const MeoNativeContract *contracts) {
    size_t total = 0, count = 0;
    int isolate = 0;
    for (Package *p = g->packages; p; p = p->next) {
        total++;
        if (p->manifest.include_dirs.type == TOML_ARRAY) isolate = 1;
    }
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
        size_t first_dir = paths->staged.dir_count;
        if ((!p->omit_native || p->use_units || p->use_settings) &&
            !collect_settings(p, &paths->staged)) { ok = 0; break; }
        if (p->use_units && !append_native_paths(p, g->target, p->manifest.native_units, "units",
                                                  &paths->units.files, &paths->units.count, p->uses_symbol, p)) {
            ok = 0;
            break;
        }
        size_t first_unit = paths->staged.count, headers = paths->header_count, libraries = paths->library_count;
        /* Source-only and typedef-dependent contracts need their headers
           during staging. Re-evaluate mixed header rules in manifest order
           after the selected units have contributed their actual imports. */
        int mixed = p->manifest.native_linked_symbols.type == TOML_ARRAY && first_unit < paths->units.count;
        int early_headers = !mixed;
        for (const MeoNativeContract *c = contracts; mixed && c; c = c->next)
            if (c->owner == p && c->requires_headers) early_headers = 1;
        if (early_headers && !p->omit_native &&
            !append_native_paths(p, g->target, p->manifest.native_headers, "headers", &paths->headers,
                                 &paths->header_count, p->uses_symbol, p)) { ok = 0; break; }
        if (!stage_units(g, p, paths, contracts, headers, first_dir, isolate)) {
            note_provider(p, paths, contracts, g->target, first_unit, headers, libraries);
            fprintf(stderr, "%s: cannot stage checked native.units for %s\n",
                    p->manifest_path, g->target ? g->target : "current target");
            ok = 0;
            break;
        }
        if (mixed)
            while (paths->header_count > headers) free((void *)paths->headers[--paths->header_count]);
        if (!p->omit_native &&
            ((mixed && !append_native_paths(p, g->target, p->manifest.native_headers, "headers",
                                           &paths->headers, &paths->header_count, p->uses_symbol, p)) ||
             !append_native_paths(p, g->target, p->manifest.native_libraries, "libraries",
                                  &paths->libraries, &paths->library_count, p->uses_symbol, p))) {
            ok = 0;
            break;
        }
        if (!note_provider(p, paths, contracts, g->target, first_unit, headers, libraries) ||
            !isolate_adapter(g, p, paths, headers, first_dir)) {
            fprintf(stderr, "%s: cannot stage checked native.units for %s\n",
                    p->manifest_path, g->target ? g->target : "current target");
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

