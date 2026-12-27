#include "package_build_internal.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    Graph graph;
    NativePaths adapters, merged;
} SourceInputs;

/* Only the pointer array is owned here. CLI paths and resolved package
   paths remain owned by their respective callers through linking. */
static int merge_paths(const PackagePath **explicit_paths, size_t n,
                       const PackagePath **extra, size_t count,
                       const PackagePath ***merged, size_t *total) {
    if (count > SIZE_MAX / sizeof(**merged) || n > SIZE_MAX / sizeof(**merged) - count)
        return 0;
    *merged = malloc((n + count) * sizeof(**merged));
    if (!*merged)
        return 0;
    if (n)
        memcpy(*merged, explicit_paths, n * sizeof(**merged));
    if (count)
        memcpy(*merged + n, extra, count * sizeof(**merged));
    *total = n + count;
    return 1;
}

static int prepare_source(MeoSourceBuild *build, void *context) {
    SourceInputs *inputs = context;
    NativePaths *a = &inputs->adapters, *m = &inputs->merged;
    package_select_native_paths(&inputs->graph, build);
    if (!package_collect_native_paths(&inputs->graph, NULL, a, build->contracts))
        return 0;
    meo_link_units = package_link_units(a);
    if (!a->header_count && !a->library_count)
        return 1;
    if (a->library_count && build->target && !strcmp(build->target, "ios-arm64-simulator")) {
        fputs("native libraries are not supported on the iOS simulator target\n", stderr);
        return 0;
    }
    if (!build->headers || !build->libraries)
        return 0;
    if (a->header_count) {
        if (!merge_paths(*build->headers, *build->header_count, a->headers, a->header_count,
                         &m->headers, &m->header_count))
            return 0;
        *build->headers = m->headers;
        *build->header_count = m->header_count;
    }
    if (a->library_count) {
        if (!merge_paths(*build->libraries, *build->library_count, a->libraries, a->library_count,
                         &m->libraries, &m->library_count))
            return 0;
        *build->libraries = m->libraries;
        *build->library_count = m->library_count;
    }
    if (build->adapter_validator)
        build->validate_native = build->adapter_validator;
    return 1;
}

int driver_run_source_build(const MeoSourceBuild *build) {
    SourceInputs inputs = {0};
    inputs.graph.target = build->target;
    inputs.graph.preprocess = package_preprocess_native;
    inputs.graph.unit_mode = MEO_UNIT_IR;
    MeoSourceBuild source = *build;
    source.readiness = package_readiness;
    source.inline_provider = package_inline_provider;
    source.load_source = package_load_source;
    source.load_default_binding = package_load_default_binding;
    source.provider_context = &inputs.graph;
    source.has_provider = package_has_provider;
    source.prepared_source = package_prepared_source;
    source.prepare = prepare_source;
    source.prepare_context = &inputs;
    NativePaths saved = {0};
    if (build->headers && build->libraries)
        saved = (NativePaths){*build->headers, *build->libraries, *build->header_count, *build->library_count};
    NativeUnits previous = meo_link_units;
    meo_link_units = (NativeUnits){0};
    int ok = compiler_generate_source_build(&source, package_resolve_module, package_load_module, &inputs.graph);
    package_free_graph(&inputs.graph);
    ok = ok && build->save_generated(build->output_context, build->generated) &&
         (build->emit_only || build->build_executable(build->output_context));
    if (inputs.merged.headers) {
        *build->headers = saved.headers;
        *build->header_count = saved.header_count;
        free(inputs.merged.headers);
    }
    if (inputs.merged.libraries) {
        *build->libraries = saved.libraries;
        *build->library_count = saved.library_count;
        free(inputs.merged.libraries);
    }
    if (!ok && inputs.adapters.trace) fputs(inputs.adapters.trace, stderr);
    meo_link_units = previous;
    if (!package_free_native_paths(&inputs.adapters)) ok = 0;
    return ok;
}
