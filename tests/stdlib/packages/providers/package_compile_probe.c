#include "common/package_build_internal.h"
#include <stdio.h>
#include <string.h>

_Thread_local NativeUnits meo_link_units;

const char *package_readiness(void *context, const void *owner, const char *module) {
    (void)context;
    (void)owner;
    (void)module;
    return NULL;
}

const void *package_inline_provider(const void *owner, const char *symbol, const char **name) {
    return NULL;
}

int package_load_default_binding(void *context, const char *receiver, const char *method,
                                 MeoSource *source, const void **owner) {
    return 0;
}

static int generate_ok;
static int close_count;
static int fail_close;
static int lifecycle, fail_stage;
static char events[8];
static int event_count;
static const MeoSource entry = {"input.meo", "module input;"};
static int arguments_ok, host_context, native_context;
static Graph *expected_graph;
static Package *expected_package;
static NativePaths *expected_paths;

static void record(char event) {
    if (lifecycle)
        events[event_count++] = event;
}

int package_entry_sources(Graph *graph, Package *package, const MeoSource **files, size_t *count) {
    if (lifecycle && (graph != expected_graph || package != expected_package))
        arguments_ok = 0;
    record('E');
    *files = &entry;
    *count = 1;
    return fail_stage != 1;
}

int package_collect_native_paths(Graph *graph, Package *package, NativePaths *paths, const MeoNativeContract *contracts) {
    if (contracts) return 0;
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

int package_load_source(void *context, const void *owner, const char *module, const char **source,
                        MeoMarkLinked mark_linked, void *binding, MeoUsesSymbol uses) {
    (void)uses;
    return 0;
}

const void *package_resolve_module(void *context, const void *requester, const char *name) {
    (void)context;
    (void)requester;
    (void)name;
    return NULL;
}

int package_load_module(void *context, const void *owner, const char *name,
                        const MeoSource **files, size_t *count) {
    (void)context;
    (void)owner;
    (void)name;
    (void)files;
    (void)count;
    return 0;
}

int compiler_generate_source_build(const MeoSourceBuild *source, MeoResolvePackage resolve,
                                   MeoLoadScopedModule load, void *context) {
    MeoSourceBuild out = *source;
    if (meo_link_units.files || meo_link_units.count ||
        source->sources != &entry || source->count != 1 || source->emit_only ||
        source->entry_package != expected_package || context != expected_graph ||
        resolve != package_resolve_module || load != package_load_module ||
        source->inline_provider != package_inline_provider ||
        source->load_default_binding != package_load_default_binding ||
        source->readiness != package_readiness || source->load_source != package_load_source ||
        source->disabled_features != MEO_DISABLE_WEAK_SETS)
        arguments_ok = 0;
    if (!out.prepare(&out, out.prepare_context))
        return 0;
    if (meo_link_units.count != 1 || meo_link_units.files != expected_paths->staged.files)
        arguments_ok = 0;
    record('G');
    if (out.native_context != &native_context || !out.generated || !out.declarations || !out.symbols)
        arguments_ok = 0;
    return generate_ok;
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
    if (meo_link_units.files != build->paths->staged.files) arguments_ok = 0;
    record('F');
    return fail_stage != 5;
}

static int check_lifecycle(int failure, const char *expected) {
    Graph graph = {0};
    Package package = {0};
    package.manifest.kind = "application";
    const PackagePath *original[] = {NULL}, *checked[] = {NULL};
    NativePaths paths = {.units = {original, 1}, .staged = {checked, 1}};
    PackageBuild build = {0};
    build.graph = &graph;
    build.package = &package;
    build.paths = &paths;
    build.prepare = prepare;
    build.finish = finish;
    build.host = &host_context;
    build.disabled_features = MEO_DISABLE_WEAK_SETS;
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
    const PackagePath *outer[] = {NULL};
    meo_link_units = (NativeUnits){outer, 1};
    int result = package_run_build(&build);
    if (meo_link_units.files != outer || meo_link_units.count != 1) arguments_ok = 0;
    meo_link_units = (NativeUnits){0};
    int expected_closes = failure == 6 ? 1 : failure == 0 || failure == 5 || failure == 7 ? 2 : 0;
    int ok = close_count == expected_closes && (!build.generated == ((failure > 0 && failure <= 3) || expected_closes > 0)) &&
             (!build.declarations == ((failure > 0 && failure <= 3) || failure == 8 || expected_closes == 2)) &&
             result == (failure == 0) && arguments_ok && !strcmp(events, expected);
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

int main(void) {
    if (!check_lifecycle(0, "ENPGF") ||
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
