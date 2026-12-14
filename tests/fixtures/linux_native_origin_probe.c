#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *live[8];
static unsigned attempts, fail_at;

static void *probe_calloc(size_t count, size_t size) {
    if (++attempts == fail_at)
        return NULL;
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (!live[i]) {
            live[i] = calloc(count, size);
            return live[i];
        }
    exit(98);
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
    exit(98);
}

#define calloc probe_calloc
#define free probe_free
#include "native/elf-x64/native_linux_origin.c"
#undef free
#undef calloc

int main(int argc, char **argv) {
    int verify = argc == 4 && !strcmp(argv[1], "--verify");
    int needed = argc >= 3 && argc <= 6 && !strcmp(argv[1], "--needed");
    if (!verify && !needed && argc != 6)
        return 2;
    FILE *input = fopen(argv[verify || needed ? 2 : 1], "rb");
    long length;
    if (!input)
        return 2;
    if (fseek(input, 0, SEEK_END) || (length = ftell(input)) < 0 || fseek(input, 0, SEEK_SET)) {
        fclose(input);
        return 2;
    }
    unsigned char *data = malloc(length ? (size_t)length : 1);
    int read_ok = data && fread(data, 1, (size_t)length, input) == (size_t)length;
    if (fclose(input))
        read_ok = 0;
    if (!read_ok) {
        free(data);
        return 2;
    }
    if (needed) {
        const char *names[3] = {NULL, NULL, NULL};
        for (int i = 3; i < argc; ++i)
            names[i - 3] = argv[i];
        int ok = native_verify_linux_needed(data, (size_t)length, names, (size_t)(argc - 3));
        free(data);
        printf("%d\n", ok);
        return 0;
    }
    if (verify) {
        if (strlen(argv[3]) != 32)
            return 2;
        int ok = native_verify_linux_origins(data, (size_t)length, (const unsigned char *)argv[3], 1);
        free(data);
        printf("%d\n", ok);
        return 0;
    }
    fail_at = (unsigned)strtoul(argv[5], NULL, 10);
    NativeSymbol symbol = {0};
    symbol.name = argv[3];
    unsigned char *marked = NULL;
    size_t marked_size = 0;
    int ok = native_mark_linux_origins(data, (size_t)length, &symbol, argv[4], &marked, &marked_size);
    free(data);
    if (ok) {
        FILE *output = fopen(argv[2], "wb");
        int written = output && fwrite(marked, 1, marked_size, output) == marked_size;
        if (output && fclose(output))
            written = 0;
        if (!written)
            ok = 0;
    }
    probe_free(marked);
    for (size_t i = 0; i < sizeof(live) / sizeof(live[0]); ++i)
        if (live[i])
            return 98;
    printf("%d %u\n", ok, attempts);
    return 0;
}
