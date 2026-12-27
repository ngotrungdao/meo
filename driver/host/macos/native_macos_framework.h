#ifndef MEO_NATIVE_MACOS_FRAMEWORK_H
#define MEO_NATIVE_MACOS_FRAMEWORK_H
#include "native_macos_system.h"
#include "../../common/native_units.h"
#include <dirent.h>

/* Documents borrow names and lists from a single file snapshot. A graph
   owns every file and document once, including diamonds and failed parses. */
typedef struct MacSdkFile {
    struct MacSdkFile *next;
    MacSystemTapi tapi;
    char *text;
    char path[PATH_MAX];
} MacSdkFile;

typedef struct MacSdkDocument {
    struct MacSdkDocument *next, *parent;
    MacSdkFile *file;
    char *name, *current, *compat;
    char **edges, **symbols;
    size_t children, count, position;
    int embedded, restricted, reached, state;
} MacSdkDocument;

typedef struct {
    const char *sdk;
    MacSdkFile *files;
    MacSdkDocument *docs;
    /* Borrowed until graph teardown, including on allocation failure. */
    const MacSdkDocument *requester;
    const char *edge, *reason;
    char input[PATH_MAX];
} MacSdkGraph;

static void mac_release_graph(MacSdkGraph *graph) {
    while (graph->docs) {
        MacSdkDocument *doc = graph->docs;
        graph->docs = doc->next;
        free(doc);
    }
    while (graph->files) {
        MacSdkFile *file = graph->files;
        graph->files = file->next;
        free(file->tapi.names);
        free(file->text);
        free(file);
    }
}

static MacSdkDocument *mac_sdk_find(MacSdkGraph *graph, const char *name) {
    for (MacSdkDocument *d = graph->docs; d; d = d->next)
        if (!strcmp(d->name, name)) return d;
    return NULL;
}

static int mac_sdk_token(const char *start, size_t len) {
    return len && strspn(start, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == len;
}

/* Only a public top-level framework is a manifest root. Nested frameworks
   or usr/lib dylibs may be explicit reexports. Private documents may only
   be read from the requesting umbrella's own in-memory snapshot. */
static int mac_sdk_install_name(const char *path, const char *root) {
    const char pub[] = "/System/Library/Frameworks/";
    const char priv[] = "/System/Library/PrivateFrameworks/";
    if (!strncmp(path, pub, sizeof pub - 1)) path += sizeof pub - 1;
    else if (root) return 0;
    else if (!strncmp(path, priv, sizeof priv - 1)) path += sizeof priv - 1;
    else if (!strncmp(path, "/usr/lib/lib", 12)) {
        const char *s = path + 12;
        while (*s) {
            size_t n = strcspn(s, ".");
            if (!mac_sdk_token(s, n) || !s[n]) return 0;
            s += n;
            if (!strcmp(s, ".dylib")) return 1;
            ++s;
        }
        return 0;
    } else return 0;
    for (;;) {
        const char *start = path;
        size_t n = strcspn(path, ".");
        if (!mac_sdk_token(path, n) || strncmp(path + n, ".framework/", 11)) return 0;
        path += n + 11;
        if (!strncmp(path, "Versions/", 9)) {
            path += 9;
            size_t v = strcspn(path, "/");
            if (!mac_sdk_token(path, v) || !path[v]) return 0;
            path += v + 1;
        }
        if (!root && !strncmp(path, "Frameworks/", 11)) {
            path += 11;
            continue;
        }
        /* An umbrella may embed library documents directly in the
           version directory or in Libraries/. Never open these by path. */
        if (!root) {
            const char *lib = !strncmp(path, "Libraries/", 10) ? path + 10 : path;
            if (!strncmp(lib, "lib", 3)) {
                size_t stem = strcspn(lib + 3, ".");
                if (mac_sdk_token(lib + 3, stem) && !strcmp(lib + 3 + stem, ".dylib")) return 1;
            }
        }
        return strlen(path) == n && !memcmp(start, path, n) && (!root || !strcmp(path, root));
    }
}

static char *mac_sdk_unquote(char *value) {
    if (!value || !*value) return NULL;
    if (*value != '\'') return value;
    size_t n = strlen(value);
    if (n < 3 || value[n-1] != '\'') return NULL;
    value[n-1] = 0;
    return value + 1;
}

enum MacSdkList { SDK_EDGES, SDK_STRONG, SDK_METADATA };

static int mac_sdk_list(MacSystemTapi *t, char *field, enum MacSdkList kind, unsigned targets) {
    if (!field || *field++ != '[') return 0;
    for (;;) {
        while (*field == ' ') ++field;
        char *end = field + strcspn(field, ",]");
        int last = *end == ']';
        if (!*end || (last && end[1])) return 0;
        char *next = end + 1;
        while (end > field && end[-1] == ' ') --end;
        *end = 0;
        int quoted = *field == '\'';
        char *item = mac_sdk_unquote(field);
        if (!item) return 0;
        int keep = 0;
        if (kind == SDK_EDGES) {
            if (!mac_sdk_install_name(item, NULL)) return 0;
            keep = 1;
        } else if (kind == SDK_STRONG && item[0] == '_' && mac_tapi_identifier(item + 1)) {
            keep = 1;
        } else {
            /* Skip Swift, Darwin aliases, deployment directives, ObjC and
               weak metadata. None is emitted as a strong C definition. */
            if (kind == SDK_STRONG && (!quoted || !strchr(item, '$'))) return 0;
            if (item[strspn(item, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_.$/@")])
                return 0;
        }
        if (keep && (targets & MAC_TAPI_ARM)) {
            if (t->count == t->capacity) return 0;
            t->names[t->count++] = item;
        }
        if (last) return 1;
        field = next;
    }
}

static int mac_sdk_groups(MacSystemTapi *t, unsigned targets, const char *section) {
    if (!mac_tapi_exact(t, section, "")) return 0;
    do {
        unsigned mask = mac_tapi_group(t, targets);
        if (!mask) return 0;
        mask &= mac_tapi_arm_slice(targets);
        if (!strcmp(section, "parent-umbrella:")) {
            char *item = mac_tapi_field(t, "    umbrella:");
            if (!item || !mac_tapi_identifier(item)) return 0;
        } else if (!strcmp(section, "allowable-clients:")) {
            if (!mac_sdk_list(t, mac_tapi_field(t, "    clients:"), SDK_METADATA, mask)) return 0;
        } else if (!strcmp(section, "reexported-libraries:")) {
            if (!mac_sdk_list(t, mac_tapi_field(t, "    libraries:"), SDK_EDGES, mask)) return 0;
        } else {
            static const char *const fields[] = {
                "    symbols:", "    objc-classes:", "    objc-eh-types:", "    objc-ivars:", "    weak-symbols:"
            };
            int any = 0;
            for (size_t i = 0; i < sizeof fields / sizeof *fields; ++i) {
                char *field = mac_tapi_field(t, fields[i]);
                if (!field) continue;
                if (!mac_sdk_list(t, field, i ? SDK_METADATA : SDK_STRONG, mask)) return 0;
                any = 1;
            }
            if (!any) return 0;
        }
    } while (!strncmp(t->cursor, "  - targets:", 12));
    return 1;
}

static int mac_sdk_section(MacSystemTapi *t, const char *key) {
    return !strncmp(t->cursor, key, strlen(key));
}

static int mac_sdk_parse_document(MacSdkGraph *graph, MacSdkFile *file, MacSdkDocument *doc) {
    MacSystemTapi *t = &file->tapi;
    if (!mac_tapi_exact(t, "--- !tapi-tbd", "") || !mac_tapi_exact(t, "tbd-version:", "4")) return 0;
    unsigned targets = (unsigned)mac_tapi_list(t, mac_tapi_field(t, "targets:"), MAC_TAPI_TARGET, 0);
    if (!(targets & MAC_TAPI_ARM)) {
        graph->reason = "no compatible arm64 macOS target";
        return 0;
    }
    doc->name = mac_sdk_unquote(mac_tapi_field(t, "install-name:"));
    if (!doc->name || !mac_sdk_install_name(doc->name, NULL) ||
        mac_sdk_find(graph, doc->name)) return 0;
    doc->current = mac_tapi_field(t, "current-version:");
    doc->compat = mac_tapi_field(t, "compatibility-version:");
    char *swift = mac_tapi_field(t, "swift-abi-version:");
    if ((doc->current && !mac_tapi_version(doc->current)) ||
        (doc->compat && !mac_tapi_version(doc->compat)) ||
        (swift && !mac_tapi_version(swift))) return 0;
    if (mac_sdk_section(t, "parent-umbrella:") && !mac_sdk_groups(t, targets, "parent-umbrella:")) return 0;
    if (mac_sdk_section(t, "allowable-clients:")) {
        if (!mac_sdk_groups(t, targets, "allowable-clients:")) return 0;
        doc->restricted = 1;
    }
    size_t first = t->count;
    doc->edges = t->names + first;
    if (mac_sdk_section(t, "reexported-libraries:") &&
        !mac_sdk_groups(t, targets, "reexported-libraries:")) return 0;
    doc->children = t->count - first;
    for (size_t i = 0; i < doc->children; ++i)
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(doc->edges[i], doc->edges[j])) return 0;
    first = t->count;
    doc->symbols = t->names + first;
    if (mac_sdk_section(t, "exports:") && !mac_sdk_groups(t, targets, "exports:")) return 0;
    if (mac_sdk_section(t, "reexports:") && !mac_sdk_groups(t, targets, "reexports:")) return 0;
    doc->count = t->count - first;
    doc->file = file;
    return 1;
}

/* Prefer the public SDK alias. A missing alias can be replaced by one
   unambiguous version directory. Never retry a malformed file. */
static int mac_sdk_root_path(const char *sdk, const char *name, char path[PATH_MAX]) {
    char base[PATH_MAX], resolved[PATH_MAX], root[PATH_MAX];
    struct stat info;
    if (!mac_tapi_identifier(name) || *name == '_') return 0;
    int n = snprintf(base, sizeof base, "%s/System/Library/Frameworks/%s.framework", sdk, name);
    if (n < 0 || (size_t)n >= sizeof base) return 0;
    n = snprintf(path, PATH_MAX, "%s/%s.tbd", base, name);
    if (n < 0 || n >= PATH_MAX) return 0;
    if (!lstat(path, &info)) return 1;
    if (errno != ENOENT) return 0;
    n = snprintf(path, PATH_MAX, "%s/Versions", base);
    if (n < 0 || n >= PATH_MAX || !realpath(path, resolved) || !realpath(sdk, root) ||
        strncmp(resolved, root, strlen(root)) || resolved[strlen(root)] != '/') return 0;
    n = snprintf(path, PATH_MAX, "%s/Current/%s.tbd", resolved, name);
    if (n < 0 || n >= PATH_MAX) return 0;
    if (!lstat(path, &info)) return 1;
    if (errno != ENOENT) return 0;
    DIR *dir = opendir(resolved);
    if (!dir) return 0;
    int found = 0;
    for (;;) {
        errno = 0;
        struct dirent *item = readdir(dir);
        if (!item) { if (errno) found = 0; break; }
        if (item->d_name[0] == '.') continue;
        if (found || !mac_tapi_identifier(item->d_name)) { found = 0; break; }
        n = snprintf(path, PATH_MAX, "%s/%s/%s.tbd", resolved, item->d_name, name);
        if (n < 0 || n >= PATH_MAX) break;
        found = 1;
    }
    return !closedir(dir) && found;
}

static MacSdkDocument *mac_sdk_load(MacSdkGraph *graph, const char *name, int root) {
    char *path = graph->input;
    char resolved[PATH_MAX];
    const char *leaf = name;
    *path = 0;
    graph->reason = "missing, ambiguous or unsafe SDK stub";
    if (root) {
        if (!mac_sdk_root_path(graph->sdk, name, path)) {
            snprintf(path, PATH_MAX, "%s/System/Library/Frameworks/%s.framework/%s.tbd",
                     graph->sdk, name, name);
            return NULL;
        }
    } else {
        /* The grammar above validates each component before any lookup. */
        if (!strncmp(name, "/System/Library/PrivateFrameworks/", 34)) return NULL;
        int dylib = !strncmp(name, "/usr/lib/", 9);
        if (!dylib && strstr(name, ".dylib")) {
            graph->reason = "missing embedded framework library";
            return NULL;
        }
        size_t len = strlen(name) - (dylib ? 6 : 0);
        if (len >= PATH_MAX) return NULL;
        int n = snprintf(path, PATH_MAX, "%s%.*s.tbd", graph->sdk, (int)len, name);
        if (n < 0 || n >= PATH_MAX) return NULL;
        struct stat info;
        if (lstat(path, &info)) {
            if (errno != ENOENT || dylib) return NULL;
            leaf = strrchr(name, '/') + 1;
            if (!mac_sdk_install_name(name, leaf) || !mac_sdk_root_path(graph->sdk, leaf, path)) {
                snprintf(path, PATH_MAX, "%s%s.tbd", graph->sdk, name);
                return NULL;
            }
        }
    }
    if (!mac_tapi_path(graph->sdk, path, resolved)) return NULL;
    /* A prior reexport can satisfy a direct request only when the SDK's
       public alias resolves to the same version of that framework. */
    if (root) {
        for (MacSdkDocument *d = graph->docs; d; d = d->next) {
            if (!d->embedded && mac_sdk_install_name(d->name, name))
                return !strcmp(d->file->path, resolved) ? d : NULL;
        }
    }
    graph->reason = "cannot allocate SDK file snapshot";
    MacSdkFile *file = calloc(1, sizeof *file);
    if (!file) return NULL;
    file->next = graph->files;
    graph->files = file;
    strcpy(file->path, resolved);
    graph->reason = "cannot read SDK stub";
    if (!mac_read_tapi(resolved, &file->tapi, &file->text)) return NULL;
    graph->reason = "invalid or unsupported TAPI v4 metadata";
    MacSdkDocument *first = NULL;
    do {
        MacSdkDocument *doc = calloc(1, sizeof *doc);
        if (!doc) {
            graph->reason = "cannot allocate SDK document";
            return NULL;
        }
        if (!mac_sdk_parse_document(graph, file, doc)) {
            free(doc);
            return NULL;
        }
        if (first && strncmp(doc->name, "/usr/lib/", 9) && strstr(doc->name, ".dylib") &&
            strncmp(first->name, doc->name, (size_t)(strrchr(first->name, '/') + 1 - first->name))) {
            graph->reason = "embedded library outside its framework";
            free(doc);
            return NULL;
        }
        doc->next = graph->docs;
        graph->docs = doc;
        doc->embedded = first != NULL;
        if (!first) first = doc;
    } while (mac_sdk_section(&file->tapi, "--- !tapi-tbd"));
    if (!mac_tapi_exact(&file->tapi, "...", "") || *file->tapi.cursor ||
        (root ? (!mac_sdk_install_name(first->name, leaf) || first->restricted) :
                strcmp(first->name, name))) return NULL;
    return first;
}

/* Walk iteratively. Each file may embed private reexports, but a different
   file cannot resolve an edge through one of those private documents. */
static int mac_sdk_walk(MacSdkGraph *graph, MacSdkDocument *doc) {
    doc->state = 1;
    while (doc) {
        if (doc->position == doc->children) {
            doc->state = 2;
            doc->reached = 1;
            doc = doc->parent;
            continue;
        }
        const char *name = doc->edges[doc->position++];
        graph->requester = doc;
        graph->edge = name;
        MacSdkDocument *child = mac_sdk_find(graph, name);
        if (!child) child = mac_sdk_load(graph, name, 0);
        if (!child) return 0;
        if (child->state == 1 || (child->embedded && child->file != doc->file) ||
            (!child->embedded && child->restricted)) {
            strcpy(graph->input, child->file->path);
            graph->reason = "invalid or cyclic SDK reexport";
            return 0;
        }
        if (child->state == 2) continue;
        child->parent = doc;
        child->state = 1;
        doc = child;
    }
    return 1;
}

static int mac_sdk_project_root(MacSdkGraph *graph, const char *name, MacSdkStub *out) {
    for (MacSdkDocument *doc = graph->docs; doc; doc = doc->next) {
        doc->position = 0;
        doc->state = 0;
        doc->parent = NULL;
    }
    graph->requester = NULL;
    graph->edge = name;
    MacSdkDocument *root = mac_sdk_load(graph, name, 1);
    if (!root) return 0;
    graph->reason = "restricted SDK framework";
    if (root->restricted || !mac_sdk_walk(graph, root)) return 0;
    graph->requester = NULL;
    graph->edge = name;
    strcpy(graph->input, root->file->path);
    graph->reason = "cannot project verified C exports";
    size_t total = 0;
    for (MacSdkDocument *d = graph->docs; d; d = d->next) {
        if (!d->reached) return 0;
        if (d->state != 2) continue;
        if (d->count > SIZE_MAX / sizeof(char *) - total) return 0;
        total += d->count;
    }
    if (!total) return 0;
    char **symbols = malloc(total * sizeof *symbols);
    if (!symbols) return 0;
    size_t n = 0;
    for (MacSdkDocument *d = graph->docs; d; d = d->next) {
        if (d->state != 2) continue;
        memcpy(symbols + n, d->symbols, d->count * sizeof *symbols);
        n += d->count;
    }
    qsort(symbols, total, sizeof *symbols, mac_tapi_compare);
    n = 0;
    for (size_t i = 0; i < total; ++i)
        if (!n || strcmp(symbols[n-1], symbols[i])) symbols[n++] = symbols[i];
    int ok = mac_tapi_emit(root->name, root->current ? root->current : "1",
                           root->compat ? root->compat : "1", symbols, n, out);
    free(symbols);
    return ok;
}

static int mac_project_frameworks(const char *sdk, const MeoFramework *names, size_t count, MacSdkStub *out) {
    MacSdkGraph graph = {.sdk = sdk};
    int ok = 1;
    for (size_t i = 0; i < count; ++i) {
        if (!mac_sdk_project_root(&graph, names[i].name, &out[i])) {
            fprintf(stderr, "%s:%d: native.platform.macos.frameworks: cannot verify SDK framework '%s': "
                            "%s in '%s' (SDK '%s')\n", names[i].manifest, names[i].line, names[i].name,
                    graph.reason, *graph.input ? graph.input : graph.edge, sdk);
            if (graph.requester) {
                fprintf(stderr, "  SDK reexport: %s", graph.edge);
                for (const MacSdkDocument *d = graph.requester; d; d = d->parent)
                    fprintf(stderr, " required by %s", d->name);
                fputc('\n', stderr);
            }
            ok = 0;
            break;
        }
    }
    mac_release_graph(&graph);
    return ok;
}
#endif
