#include "common/package_build_internal.h"
#include "common/source_build.h"
#include <stdio.h>
#include <string.h>

static char events[5];
static int event_count, generate_ok, save_ok, link_ok, expect_main, arguments_ok;
static int module_context, native_context, output_context;
static const Vo4Source input = {"input.vo4", "void main() {}"};

static int load_module(void *context, const char *name, const Vo4Source **sources, size_t *count) {
    (void)context;
    (void)name;
    (void)sources;
    (void)count;
    return 0;
}

static int validate_native(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    (void)context;
    (void)generated;
    (void)declarations;
    (void)symbols;
    return 1;
}

_Thread_local NativeUnits vo4_link_units;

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
                                 Vo4Source *source, const void **owner) {
    return 0;
}

static Graph *active;

int package_load_source(void *context, const void *owner, const char *module, const char **source,
                        Vo4MarkLinked mark_linked, void *binding, Vo4UsesSymbol uses) {
    (void)uses;
    return 0;
}

const void *package_resolve_module(void *context, const void *requester, const char *name) {
    return NULL;
}

int package_load_module(void *context, const void *owner, const char *name,
                        const Vo4Source **files, size_t *count) {
    return 0;
}

int package_collect_native_paths(Graph *graph, Package *root, NativePaths *paths) {
    return graph == active && !root && !paths->header_count && !paths->library_count;
}

void package_free_native_paths(NativePaths *paths) {
    arguments_ok = arguments_ok && !paths->headers && !paths->libraries;
}

void package_free_graph(Graph *graph) {
    arguments_ok = arguments_ok && graph == active;
    events[event_count++] = 'F';
}

int compiler_generate_source_build(const Vo4SourceBuild *b, Vo4ResolvePackage resolve,
                                   Vo4LoadScopedModule load, void *graph) {
    active = graph;
    events[event_count++] = 'G';
    arguments_ok = !vo4_link_units.files && !vo4_link_units.count &&
                   active && !active->packages && resolve == package_resolve_module &&
                   load == package_load_module && b->sources == &input && b->count == 1 &&
                   b->generated == stdout && (!b->emit_only) == expect_main &&
                   b->readiness == package_readiness && b->inline_provider == package_inline_provider &&
                   b->load_default_binding == package_load_default_binding &&
                   b->load_module == load_module && b->module_context == &module_context &&
                   b->declarations == stdout && b->symbols == stdout && b->validate_native == validate_native &&
                   b->native_context == &native_context && b->disabled_features == VO4_DISABLE_WEAK_SETS;
    Vo4SourceBuild out = *b;
    return out.prepare(&out, out.prepare_context) && generate_ok;
}

static int save_generated(void *context, FILE *generated) {
    events[event_count++] = 'S';
    arguments_ok = arguments_ok && context == &output_context && generated == stdout;
    return save_ok;
}

static int build_executable(void *context) {
    events[event_count++] = 'L';
    arguments_ok = arguments_ok && context == &output_context;
    return link_ok;
}

static int check_case(int generates, int saves, int links, int emit_only,
                      int expected_result, const char *expected_events) {
    generate_ok = generates;
    save_ok = saves;
    link_ok = links;
    expect_main = !emit_only;
    arguments_ok = 0;
    event_count = 0;
    memset(events, 0, sizeof(events));
    Vo4SourceBuild build = {&input, 1, stdout, stdout, stdout, emit_only, VO4_DISABLE_WEAK_SETS,
                            load_module, &module_context, validate_native, &native_context,
                            save_generated, build_executable, &output_context};
    const PackagePath *outer[] = {NULL};
    vo4_link_units = (NativeUnits){outer, 1};
    int result = driver_run_source_build(&build);
    if (vo4_link_units.files != outer || vo4_link_units.count != 1) arguments_ok = 0;
    vo4_link_units = (NativeUnits){0};
    return result == expected_result && arguments_ok && !strcmp(events, expected_events);
}

int main(void) {
    if (!check_case(0, 1, 1, 0, 0, "GF") ||
        !check_case(1, 0, 1, 0, 0, "GFS") ||
        !check_case(1, 1, 0, 0, 0, "GFSL") ||
        !check_case(1, 1, 1, 1, 1, "GFS") ||
        !check_case(1, 1, 1, 0, 1, "GFSL")) {
        fputs("source build coordination probe failed\n", stderr);
        return 1;
    }
    return 0;
}
