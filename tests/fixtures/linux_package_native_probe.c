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

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#define realpath probe_realpath
#include "host/linux/package_linux_paths.c"
#include "common/package_native.c"
#undef realpath
#undef free
#undef realloc
#undef calloc
#undef malloc

int main(int argc, char **argv) {
    if (argc != 3)
        return 2;
    wchar_t *root = package_wide(argv[1]);
    if (!root)
        return 2;
    toml_datum_t headers[3] = {0}, libraries[1] = {0};
    headers[0].u.str.ptr = "api.h";
    headers[1].u.str.ptr = "./api.h";
    headers[2].u.str.ptr = "other.h";
    libraries[0].u.str.ptr = "lib.a";
    Package package = {0};
    package.root = root;
    package.manifest_path = "probe";
    package.native_index = SIZE_MAX;
    package.manifest.native_headers.type = TOML_ARRAY;
    package.manifest.native_headers.u.arr.elem = headers;
    package.manifest.native_headers.u.arr.size = 3;
    package.manifest.native_libraries.type = TOML_ARRAY;
    package.manifest.native_libraries.u.arr.elem = libraries;
    package.manifest.native_libraries.u.arr.size = 1;
    Graph graph = {&package};
    NativePaths paths = {0};
    attempts = 0;
    fail_at = (unsigned)strtoul(argv[2], NULL, 10);
    int ok = package_collect_native_paths(&graph, &package, &paths);
    if (ok && (paths.header_count != 2 || paths.library_count != 1))
        return 98;
    const char **converted_headers = NULL, **converted_libraries = NULL;
    if (ok) {
        converted_headers = package_utf8_paths(paths.headers, paths.header_count);
        converted_libraries = package_utf8_paths(paths.libraries, paths.library_count);
        if (!converted_headers || !converted_libraries)
            ok = 0;
    }
    package_free_utf8_paths(converted_headers, paths.header_count);
    package_free_utf8_paths(converted_libraries, paths.library_count);
    package_free_native_paths(&paths);
    probe_free(root);
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i])
            return 98;
    printf("%d %u\n", ok, attempts);
    return 0;
}
