#include "common/package_build_internal.h"
#include <stdio.h>
#include <string.h>

static int generate_ok;
static int close_count;
static int fail_close;
static int lifecycle, fail_stage;
static char events[8];
static int event_count;
static const Vo4Source entry = {"input.vo4", "module input;"};
static int arguments_ok, host_context, native_context;
static Graph *expected_graph;
static Package *expected_package;
static NativePaths *expected_paths;

static void record(char event) {
    if (lifecycle)
        events[event_count++] = event;
}

int package_entry_sources(Graph *graph, Package *package, const Vo4Source **files, size_t *count) {
    if (lifecycle && (graph != expected_graph || package != expected_package))
        arguments_ok = 0;
    record('E');
    *files = &entry;
    *count = 1;
    return fail_stage != 1;
}

int package_collect_native_paths(Graph *graph, Package *package, NativePaths *paths) {
    if (lifecycle && (graph != expected_graph || package != expected_package || paths != expected_paths))
        arguments_ok = 0;
    record('N');
    return fail_stage != 2;
}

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
    record('G');
    if (lifecycle && (sources != &entry || count != 1 || require_main != 1 ||
                      entry_package != expected_package || context != expected_graph ||
                      validation_context != &native_context || disabled_features != VO4_DISABLE_WEAK_SETS))
        arguments_ok = 0;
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

int vo4_generate_scoped_native_library_with_options(const Vo4Source *sources, size_t count,
        FILE *output, const void *entry_package, Vo4ResolvePackage resolve_package,
        Vo4LoadScopedModule load_module, void *context, FILE *declarations, FILE *symbols,
        FILE *header, Vo4ValidateNative validate, void *validation_context, unsigned disabled_features) {
    (void)sources; (void)count; (void)output; (void)entry_package; (void)resolve_package;
    (void)load_module; (void)context; (void)declarations; (void)symbols; (void)header;
    (void)validate; (void)validation_context; (void)disabled_features;
    return 0;
}

static int prepare(PackageBuild *build) {
    record('P');
    if (build->host != &host_context)
        arguments_ok = 0;
    if (fail_stage == 3)
        return 0;
    build->generated = fopen("package-generated.tmp", "w+b");
    if (fail_stage == 8)
        return 0;
    build->declarations = fopen("package-declarations.tmp", "w+b");
    if (fail_stage == 9)
        return 0;
    build->symbols = fopen("package-symbols.tmp", "w+b");
    build->native_context = &native_context;
    return build->generated && build->declarations && build->symbols;
}

static int finish(PackageBuild *build) {
    (void)build;
    record('F');
    return fail_stage != 5;
}

static int check_lifecycle(int failure, const char *expected) {
    Graph graph = {0};
    Package package = {0};
    package.manifest.kind = "application";
    NativePaths paths = {0};
    PackageBuild build = {0};
    build.graph = &graph;
    build.package = &package;
    build.paths = &paths;
    build.prepare = prepare;
    build.finish = finish;
    build.host = &host_context;
    build.disabled_features = VO4_DISABLE_WEAK_SETS;
    lifecycle = 1;
    expected_graph = &graph;
    expected_package = &package;
    expected_paths = &paths;
    arguments_ok = 1;
    fail_stage = failure;
    generate_ok = failure != 4;
    close_count = event_count = 0;
    fail_close = failure == 6 ? 1 : failure == 7 ? 2 : 0;
    memset(events, 0, sizeof(events));
    int result = package_run_build(&build);
    int ok = result == (failure == 0) && arguments_ok && !strcmp(events, expected);
    if (build.generated && fclose(build.generated)) ok = 0;
    if (build.declarations && fclose(build.declarations)) ok = 0;
    if (build.symbols && fclose(build.symbols)) ok = 0;
    if (failure != 1 && failure != 2 && failure != 3 && remove("package-generated.tmp")) ok = 0;
    if (failure != 1 && failure != 2 && failure != 3 && failure != 8 &&
        remove("package-declarations.tmp")) ok = 0;
    if (failure != 1 && failure != 2 && failure != 3 && failure != 8 && failure != 9 &&
        remove("package-symbols.tmp")) ok = 0;
    lifecycle = 0;
    return ok;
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
        !check_case(1, 0, 1, 0, 0, 2) ||
        !check_lifecycle(0, "ENPGF") ||
        !check_lifecycle(1, "E") || !check_lifecycle(2, "EN") ||
        !check_lifecycle(3, "ENP") || !check_lifecycle(4, "ENPG") ||
        !check_lifecycle(5, "ENPGF") || !check_lifecycle(6, "ENPG") ||
        !check_lifecycle(7, "ENPG") || !check_lifecycle(8, "ENP") ||
        !check_lifecycle(9, "ENP")) {
        fputs("package compilation cleanup probe failed\n", stderr);
        return 1;
    }
    return 0;
}
