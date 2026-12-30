#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#define _XOPEN_SOURCE 700
#include "../../../../driver/common/native_units.h"
_Thread_local NativeUnits meo_link_units;
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *live[1024];
static unsigned attempts, fail_at;

static size_t free_slot(void) {
    size_t i = 0;
    while (i < sizeof(live) / sizeof(live[0]) && live[i])
        ++i;
    if (i == sizeof(live) / sizeof(live[0])) {
        fputs("allocation tracking exhausted\n", stderr);
        exit(98);
    }
    return i;
}

static void *probe_malloc(size_t size) {
    if (++attempts == fail_at)
        return NULL;
    void *result = malloc(size);
    if (result)
        live[free_slot()] = result;
    return result;
}

static void *probe_calloc(size_t count, size_t size) {
    if (++attempts == fail_at)
        return NULL;
    void *result = calloc(count, size);
    if (result)
        live[free_slot()] = result;
    return result;
}

static void *probe_realloc(void *old, size_t size) {
    size_t slot = 0;
    if (old) {
        while (slot < sizeof(live) / sizeof(live[0]) && live[slot] != old)
            ++slot;
        if (slot == sizeof(live) / sizeof(live[0])) {
            fputs("unknown realloc\n", stderr);
            exit(98);
        }
    } else {
        slot = free_slot();
    }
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
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i] == pointer) {
            live[i] = NULL;
            free(pointer);
            return;
        }
    fputs("unknown or duplicate free\n", stderr);
    exit(98);
}

static char *probe_realpath(const char *path, char *resolved) {
    if (++attempts == fail_at)
        return NULL;
    char *result = realpath(path, resolved);
    if (result && !resolved)
        live[free_slot()] = result;
    return result;
}

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#define realpath probe_realpath
#include "common/native_symbols.c"
#include "native/elf64/native_header_object.c"
#include "host/linux/native_linux_headers.c"
#undef realpath
#undef free
#undef realloc
#undef calloc
#undef malloc

int main(int argc, char **argv) {
    if (argc != 3)
        return 2;
    FILE *generated = tmpfile(), *declarations = tmpfile(), *symbols = tmpfile();
    if (!generated || !declarations || !symbols)
        return 2;
    fputs("#include <stdint.h>\nextern int64_t add(int64_t, int64_t);\n"
          "int main(void) { return 0; }\n", generated);
    fputs("#include <stdint.h>\nextern int64_t add(int64_t, int64_t);\n", declarations);
    fputs("add 2 1\n", symbols);
    const char *headers[] = {argv[1]};
    LinuxNativeHeaders context = {headers, 1};
    fail_at = (unsigned)strtoul(argv[2], NULL, 10);
    int ok = meo_validate_linux_headers(&context, generated, declarations, symbols);
    int close_ok = !fclose(generated);
    if (fclose(declarations))
        close_ok = 0;
    if (fclose(symbols))
        close_ok = 0;
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i]) {
            fputs("native header validation leaked memory\n", stderr);
            return 98;
        }
    if (!close_ok)
        return 2;
    printf("%d %u\n", ok, attempts);
    return 0;
}
