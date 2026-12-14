#include "common/package_build_internal.h"
#include <stdio.h>

static int generate_ok;
static int close_count;
static int fail_close;

static int probe_close(FILE *file) {
    int result = fclose(file);
    ++close_count;
    return close_count == fail_close ? EOF : result;
}

#define fclose probe_close
#include "common/package_compile.c"
#undef fclose

const void *package_resolve_module(void *context, const void *requester, const char *name) {
    (void)context;
    (void)requester;
    (void)name;
    return NULL;
}

int package_load_module(void *context, const void *owner, const char *name,
                        const Vo4Source **files, size_t *count) {
    (void)context;
    (void)owner;
    (void)name;
    (void)files;
    (void)count;
    return 0;
}

int vo4_generate_scoped_native_project_with_options(const Vo4Source *sources, size_t count,
        FILE *output, int require_main, const void *entry_package, Vo4ResolvePackage resolve_package,
        Vo4LoadScopedModule load_module, void *context, FILE *declarations, FILE *symbols,
        Vo4ValidateNative validate, void *validation_context, unsigned disabled_features) {
    (void)sources;
    (void)count;
    (void)output;
    (void)require_main;
    (void)entry_package;
    (void)resolve_package;
    (void)load_module;
    (void)context;
    (void)declarations;
    (void)symbols;
    (void)validate;
    (void)validation_context;
    (void)disabled_features;
    return generate_ok;
}

static int check_case(int generates, int fail_at, int expected_result,
                      int generated_open, int declarations_open, int expected_closes) {
    FILE *generated = fopen("package-generated.tmp", "w+b");
    FILE *declarations = fopen("package-declarations.tmp", "w+b");
    FILE *symbols = fopen("package-symbols.tmp", "w+b");
    int generated_created = generated != NULL;
    int declarations_created = declarations != NULL;
    int symbols_created = symbols != NULL;
    int ok = 0;
    if (!generated || !declarations || !symbols)
        goto cleanup;
    Graph graph = {0};
    Package package = {0};
    generate_ok = generates;
    fail_close = fail_at;
    close_count = 0;
    int result = package_generate_build(&graph, &package, NULL, 0, &generated, &declarations,
                                        symbols, NULL, NULL, 0);
    ok = result == expected_result && (generated != NULL) == generated_open &&
         (declarations != NULL) == declarations_open && close_count == expected_closes;
cleanup:
    if (generated && fclose(generated))
        ok = 0;
    if (declarations && fclose(declarations))
        ok = 0;
    if (symbols && fclose(symbols))
        ok = 0;
    if (generated_created && remove("package-generated.tmp"))
        ok = 0;
    if (declarations_created && remove("package-declarations.tmp"))
        ok = 0;
    if (symbols_created && remove("package-symbols.tmp"))
        ok = 0;
    return ok;
}

int main(void) {
    if (!check_case(0, 0, 0, 1, 1, 0) ||
        !check_case(1, 1, 0, 0, 1, 1) ||
        !check_case(1, 2, 0, 0, 0, 2) ||
        !check_case(1, 0, 1, 0, 0, 2)) {
        fputs("package compilation cleanup probe failed\n", stderr);
        return 1;
    }
    return 0;
}
