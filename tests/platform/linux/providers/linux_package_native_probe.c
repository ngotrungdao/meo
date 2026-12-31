#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#define _XOPEN_SOURCE 700
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *live[128];
static unsigned attempts, fail_at;

static size_t slot_for(void *pointer) {
    size_t i = 0;
    while (i < sizeof(live) / sizeof(live[0]) && live[i] != pointer)
        ++i;
    if (i == sizeof(live) / sizeof(live[0]))
        exit(98);
    return i;
}

static void track(void *pointer) {
    if (pointer)
        live[slot_for(NULL)] = pointer;
}

static void *probe_malloc(size_t size) {
    if (++attempts == fail_at)
        return NULL;
    void *result = malloc(size);
    track(result);
    return result;
}

static void *probe_calloc(size_t count, size_t size) {
    if (++attempts == fail_at)
        return NULL;
    void *result = calloc(count, size);
    track(result);
    return result;
}

static void *probe_realloc(void *old, size_t size) {
    size_t slot = slot_for(old);
    if (++attempts == fail_at)
        return NULL;
    void *result = realloc(old, size);
    if (result)
        live[slot] = result;
    return result;
}

static void probe_free(void *pointer) {
    if (!pointer)
        return;
    live[slot_for(pointer)] = NULL;
    free(pointer);
}

#ifdef _WIN32
#include <windows.h>
#include <ntsecapi.h>
#include <sddl.h>
#include <fcntl.h>
#include <io.h>
#include <wchar.h>
#else
static char *probe_realpath(const char *path, char *resolved) {
    if (++attempts == fail_at) {
        errno = ENOMEM;
        return NULL;
    }
    char *result = realpath(path, resolved);
    if (!resolved)
        track(result);
    return result;
}

#endif

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#ifdef _WIN32
#include "host/windows/package_paths.c"
#else
#define realpath probe_realpath
#include "host/linux/package_linux_paths.c"
#endif
/* Simulate a cleanup error after a real removal, without leaving a file. */
static int fail_remove, removed;
static int checked_remove(PackagePath *path) {
    int ok = package_remove_unit(path);
    ++removed;
    return ok && !(fail_remove && removed == 1);
}

#define package_remove_unit checked_remove
#include "common/package_native.c"
#undef package_remove_unit
#undef realpath
#undef free
#undef realloc
#undef calloc
#undef malloc

static int preprocess_stub(const PackagePath *in, const PackagePath *out, NativeUnits units,
                           size_t first, size_t count, NativeMode mode) {
    if (!in || first || count != 1 || units.dir_count != count) return 0;
#ifdef _WIN32
    FILE *f = _wfopen(out, L"wb");
#else
    FILE *f = fopen(out, "wb");
#endif
    if (!f) return 0;
    int ok = fputs(mode == MEO_INLINE_ADAPTER ? "int unit_value(int);\n" ADAPTER_SPLIT "\n" :
                   "target triple = \"probe\"\ndeclare i32 @linked_value(i32)\n", f) >= 0;
    return !fclose(f) && ok;
}

int main(int argc, char **argv) {
    if (argc != 3 && argc != 4)
        return 2;
    PackagePath *root = argc == 4 ?
#ifdef _WIN32
        package_canonical(L".", 1) :
#else
        package_canonical(".", 1) :
#endif
        package_path_from_utf8(argv[1]);
    if (!root)
        return 2;
    toml_datum_t headers[3] = {0}, libraries[1] = {0};
    headers[0].u.str.ptr = "api.h";
    headers[1].u.str.ptr = "./api.h";
    headers[2].u.str.ptr = "other.h";
    libraries[0].u.str.ptr = "lib.a";
    Package package = {0};
    package.root = root;
    package.native_root = root;
    char manifest[] = "probe";
    package.manifest_path = manifest;
    package.native_index = SIZE_MAX;
    package.manifest.native_headers.type = TOML_ARRAY;
    package.manifest.native_headers.u.arr.elem = headers;
    package.manifest.native_headers.u.arr.size = 3;
    package.manifest.native_libraries.type = TOML_ARRAY;
    package.manifest.native_libraries.u.arr.elem = libraries;
    package.manifest.native_libraries.u.arr.size = 1;
    toml_datum_t units[2] = {0};
    units[0].u.str.ptr = "unit.c";
    units[1].u.str.ptr = "peer.c";
    toml_datum_t dir = {0}, value = {0}, framework = {0};
    char sdk[] = "CoreFoundation";
    framework.u.str.ptr = sdk;
    framework.u.str.line = 17;
    dir.u.str.ptr = "inc";
    const char *key = "FEATURE";
    value.u.int64 = 7;
    if (argc == 4) {
        package.manifest.include_dirs.type = TOML_ARRAY;
        package.manifest.include_dirs.u.arr.elem = &dir;
        package.manifest.include_dirs.u.arr.size = 1;
        package.manifest.frameworks.type = TOML_ARRAY;
        package.manifest.frameworks.u.arr.elem = &framework;
        package.manifest.frameworks.u.arr.size = 1;
        package.manifest.defines.type = TOML_TABLE;
        package.manifest.defines.u.tab.size = 1;
        package.manifest.defines.u.tab.value = &value;
        package.manifest.defines.u.tab.key = &key;
        package.use_units = 1;
        package.manifest.native_units.type = TOML_ARRAY;
        package.manifest.native_units.u.arr.elem = units;
        package.manifest.native_units.u.arr.size = 2;
    }
    int used = 0;
    MeoNativeImport linked = {"src/pkg/main.meo", "linked_value", 2, 1, 18, NULL, &used};
    MeoNativeImport entry = {"src/pkg/main.meo", "unit_value", 3, 0, 18, &linked};
    MeoNativeContract contract = {&package, "extern int unit_value(int);\n", &entry};
    MeoNativeImport other = {"other.meo", "foreign_call", 1, 0, 1};
    MeoNativeContract foreign = {&other, "extern int foreign_call(void);\n", &other};
    if (argc == 4) contract.next = &foreign;
    Graph graph = {&package};
    graph.preprocess = preprocess_stub;
    graph.unit_mode = MEO_UNIT_IR;
    if (argc == 4) {
        package.manifest.native_linked_symbols.type = TOML_ARRAY;
        package.omit_native = 1;
    }
    NativePaths paths = {0};
    attempts = 0;
    fail_at = (unsigned)strtoul(argv[2], NULL, 10);
    int ok = package_collect_native_paths(&graph, &package, &paths, argc == 4 ? &contract : NULL);
    manifest[0] = sdk[0] = 0; /* Invalidate the manifest storage before the link phase. */
    if (ok && (paths.header_count != (argc == 4 ? 1 : 2) || paths.library_count != 1))
        return 98;
    if (ok && argc == 4 &&
        (paths.staged.framework_count != 1 || strcmp(paths.staged.frameworks[0].name, "CoreFoundation") ||
         strcmp(paths.staged.frameworks[0].manifest, "probe") || paths.staged.frameworks[0].line != 17 ||
         !used || !paths.staged.checks || !paths.staged.checks->prepared ||
         paths.staged.count != 2 || paths.staged.files[1] == paths.units.files[1] ||
         !paths.trace || !strstr(paths.trace, "main.meo:3:18"))) return 98;
    probe_free(package.prepared_source);
    removed = 0;
    fail_remove = argc == 4 && !strcmp(argv[3], "cleanup");
    size_t expected = paths.staged.count + paths.wrapped_headers.count;
    for (MeoUnitCheck *c = paths.staged.checks; c; c = c->next)
        expected += c->ir != NULL;
    if (package_free_native_paths(&paths) == fail_remove || (size_t)removed != expected)
        return 98;
    probe_free(root);
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i])
            return 98;
    printf("%d %u\n", ok, attempts);
    return 0;
}
