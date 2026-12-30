#include <errno.h>

/* Exercise native semantic analysis without invoking an external C compiler. */
static int probe_native(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    (void)context;
    return !ferror(generated) && !ferror(declarations) && !ferror(symbols);
}

static int run_generation(const char *path, int expected, unsigned failure) {
    char source[4096];
    attempts = 0;
    FILE *input = fopen(path, "rb");
    if (!input) {
        printf("cannot open %s: %s\n", path, strerror(errno));
        return 0;
    }
    size_t size = fread(source, 1, sizeof(source), input);
    int readable = size < sizeof(source) && !ferror(input);
    fclose(input);
    if (!readable) {
        printf("cannot read fixture or source too large: %s\n", path);
        return 0;
    }
    source[size] = '\0';

    FILE *output = fopen("compiler-output.c", "w+b");
    if (!output) {
        printf("cannot open compiler-output.c: %s\n", strerror(errno));
        return 0;
    }
    fail_at = failure;
    int result;
    if (strstr(path, "flow_resource_cleanup.meo") || strstr(path, ".native.meo")) {
        MeoSource unit = {path, source};
        FILE *decls = tmpfile(), *symbols = tmpfile();
        result = decls && symbols && meo_generate_native_project(&unit, 1, output, 1,
            NULL, NULL, decls, symbols, probe_native, NULL);
        if (decls) fclose(decls);
        if (symbols) fclose(symbols);
    } else {
        result = meo_generate(path, source, output, 1);
    }
    int closed = fclose(output);
    if (closed)
        printf("cannot close compiler-output.c: %s\n", strerror(errno));
    if (result != expected || live_count)
        printf("generation result %d, expected %d, live allocations %zu\n", result, expected, live_count);
    return !closed && result == expected && !live_count;
}

/* Exercise the arena independently of the sizes of the current AST nodes.
   A large request must not invalidate partially filled small chunks. */
static int exercise_arena(void *data) {
    int overflow = *(int *)data;
    meo_context->source_path = "<arena>";
    unsigned char *small = allocate(7);
    memset(small, 0x34, 7);
    unsigned char *large = allocate(overflow ? SIZE_MAX : 65537);
    large[65536] = 0x56;
    long double *number = allocate(sizeof(*number));
    *number = 1.25L;
    unsigned char *next = allocate(16384);
    return !overflow && small[6] == 0x34 && large[65536] == 0x56 &&
             *number == 1.25L && !next[0] && !next[16383] && !large[65535];
}

static int check_arena(size_t failure, int overflow) {
    attempts = 0;
    fail_at = failure;
    int ok = compiler_with_context(exercise_arena, &overflow);
    return ok == (!failure && !overflow) && !meo_context && !live_count;
}

static int probe_compiler(int argc, char **argv) {
    if (argc < 3 || !freopen("compiler-diagnostics.txt", "w", stderr))
        return 90;
    if (!check_arena(0, 0)) return 94;
    size_t chunks = attempts;
    for (size_t i = 1; i <= chunks; ++i)
        if (!check_arena(i, 0)) return 95;
    if (!check_arena(0, 1)) return 96;
    fail_at = 0;
    if (!run_generation(argv[1], 1, 0))
        return 91;
    unsigned allocation_count = attempts;
    for (int i = 2; i < argc; ++i)
        if (!run_generation(argv[i], 0, 0) || !run_generation(argv[1], 1, 0))
            return 92;
    for (unsigned failure = 1; failure <= allocation_count; ++failure) {
        for (int persistent = 0; persistent <= 1; ++persistent) {
            fail_continuously = persistent;
            if (!run_generation(argv[1], 0, failure) || attempts != failure) {
                printf("compiler probe failed at allocation %u after %u attempts\n", failure, attempts);
                return 93;
            }
        }
        fail_continuously = 0;
    }
    if (!run_generation(argv[1], 1, 0))
        return 94;
    printf("PASS compiler arena cleanup after diagnostics and %u allocation failures\n", allocation_count);
    return 0;
}
