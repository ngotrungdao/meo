#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#define _XOPEN_SOURCE 700
#include "common/package_build_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *live[16];
static unsigned allocations, fail_at;

static void *probe_malloc(size_t size) {
    if (++allocations == fail_at)
        return NULL;
    void *result = malloc(size);
    if (result) {
        size_t i = 0;
        while (i < sizeof(live) / sizeof(*live) && live[i])
            ++i;
        if (i == sizeof(live) / sizeof(*live))
            exit(98);
        live[i] = result;
    }
    return result;
}

static void probe_free(void *pointer) {
    if (!pointer)
        return;
    size_t i = 0;
    while (i < sizeof(live) / sizeof(*live) && live[i] != pointer)
        ++i;
    if (i == sizeof(live) / sizeof(*live))
        exit(98);
    live[i] = NULL;
    free(pointer);
}

#define malloc probe_malloc
#define free probe_free
#ifdef _WIN32
#include "host/windows/package_paths.c"
#else
#include "host/linux/package_linux_paths.c"
#endif
#undef free
#undef malloc

static int run_case(unsigned failure) {
    const char *component = "path-\xf0\x9f\x8c\x8d";
#ifdef _WIN32
    const char *expected = "base\\path-\xf0\x9f\x8c\x8d";
#else
    const char *expected = "base/path-\xf0\x9f\x8c\x8d";
#endif
    fail_at = 0;
    PackagePath *base = package_path_from_utf8("base");
    if (!base)
        return 0;
    allocations = 0;
    fail_at = failure;
    PackagePath *joined = package_join_utf8(base, component);
    char *utf8 = joined ? package_path_to_utf8(joined) : NULL;
    int ok = failure ? !utf8 : utf8 && !strcmp(utf8, expected) &&
             package_relative_path(joined) && package_path_equal(joined, joined);
    probe_free(utf8);
    probe_free(joined);
    probe_free(base);
    for (size_t i = 0; i < sizeof(live) / sizeof(*live); ++i)
        if (live[i])
            ok = 0;
    return ok;
}

int main(void) {
    if (!run_case(0))
        return 1;
    unsigned count = allocations;
    if (!count)
        return 1;
    for (unsigned i = 1; i <= count; ++i)
        if (!run_case(i)) {
            fprintf(stderr, "package path allocation failure %u leaked or succeeded\n", i);
            return 1;
        }
    fail_at = 0;
    PackagePath *invalid = package_path_from_utf8("bad-\xed\xa0\x80");
    if (invalid) {
        probe_free(invalid);
        fputs("invalid UTF-8 package path was accepted\n", stderr);
        return 1;
    }
    return 0;
}
