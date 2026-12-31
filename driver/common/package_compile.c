#include "package_build_internal.h"
#include "debug_plan.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int package_test_plan(MeoPackagePlan *plan, const struct MeoPackageBuildOverride *override) {
    if (!override)
        return 1;
    if (plan->library_build || !override->output_name) {
        fputs("meo test requires an application package\n", stderr);
        return 0;
    }
    /* Test basenames use two leading underscores, or one if the locked
       application name already starts with two. This also prevents
       case-folded aliases on Windows and macOS. */
    if ((!strncmp(plan->output_name, "__", 2)) ==
        (!strncmp(override->output_name, "__", 2))) {
        fputs("meo test: runner conflicts with application output\n", stderr);
        return 0;
    }
    if (override->profile != MEO_BUILD_PROFILE_NORMAL && override->profile != MEO_BUILD_PROFILE_DEBUG) {
        fputs("meo test: invalid build profile\n", stderr);
        return 0;
    }
    plan->profile = override->profile;
    plan->output_name = override->output_name;
    return 1;
}

static int validate_library_native(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    PackageBuild *build = context;
    if (fflush(declarations) || fseek(declarations, 0, SEEK_END) || ftell(declarations) < 0) {
        fputs("cannot inspect library C declarations\n", stderr);
        return 0;
    }
    long declaration_size = ftell(declarations);
    if (fflush(symbols) || fseek(symbols, 0, SEEK_END) || ftell(symbols) < 0) {
        fputs("cannot inspect library native declarations\n", stderr);
        return 0;
    }
    if (!declaration_size && !ftell(symbols) && !build->paths->header_count && !build->paths->library_count)
        return 1;
    return build->validate_native(build->native_context, generated, declarations, symbols);
}

static int prepare_output(MeoSourceBuild *out, void *context) {
    PackageBuild *build = context;
    package_select_native_paths(build->graph, out);
    if (!package_collect_native_paths(build->graph, build->package, build->paths, out->contracts))
        return 0;
    if (build->package->manifest.source_artifact) {
        int native = build->paths->header_count || build->paths->library_count || build->paths->units.count ||
                     build->paths->units.dir_count || build->paths->units.framework_count;
        for (Package *package = build->graph->packages; package; package = package->next)
            if (package->native_source && *package->native_source)
                native = 1;
        if (native) {
            fprintf(stderr, "%s: package.artifact=c-source requires self-contained sources; native provider export is unavailable\n",
                    build->package->manifest_path);
            return 0;
        }
    }
    if (!build->prepare(build))
        return 0;
    meo_link_units = package_link_units(build->paths);
    if (!build->generated || !build->declarations || !build->symbols ||
        (out->emit_only && !build->library_header)) {
        fputs("cannot prepare package output\n", stderr);
        return 0;
    }
    out->generated = build->generated;
    out->declarations = build->declarations;
    out->symbols = build->symbols;
    out->library_header = build->library_header;
    out->debug_map = build->debug_map;
    out->generated_source_path = build->generated_source_path;
    out->validate_native = out->emit_only ? validate_library_native : build->validate_native;
    out->native_context = out->emit_only ? build : build->native_context;
    return 1;
}

static int finish_stream(FILE **stream, const char *name) {
    int failed = fclose(*stream);
    *stream = NULL;
    if (failed)
        fprintf(stderr, "cannot finish %s\n", name);
    return !failed;
}

int package_run_build(PackageBuild *build) {
    MeoSourceBuild source = {0};
    source.entry_package = build->package;
    source.emit_only = meo_package_kind_is_dependency(build->package->manifest.kind);
    source.library_mode = source.emit_only;
    source.allow_non_entry_main = build->allow_non_entry_main;
    source.disabled_features = build->disabled_features;
    source.readiness = package_readiness;
    source.inline_provider = package_inline_provider;
    source.load_source = package_load_source;
    source.load_default_binding = package_load_default_binding;
    source.provider_context = build->graph;
    source.prepared_source = package_prepared_source;
    source.has_provider = package_has_provider;
    source.prepare = prepare_output;
    source.prepare_context = build;
    source.debug_map = build->debug_map;
    source.source_debug_locals = build->debug_map && !meo_debug_raw_c_enabled();
    source.debug_tasks = source.source_debug_locals && meo_debug_tasks_enabled();
    NativeUnits saved = meo_link_units;
    meo_link_units = (NativeUnits){0};
    const MeoSource *base_sources = NULL;
    size_t base_count = 0;
    MeoSource *combined = NULL;
    int ok = 0;
    if (!package_entry_sources(build->graph, build->package, &base_sources, &base_count))
        goto done;
    const MeoSource *sources = base_sources;
    size_t count = base_count;
    if (build->extra_source_count) {
        if (base_count > SIZE_MAX - build->extra_source_count ||
            !(combined = calloc(base_count + build->extra_source_count, sizeof(*combined))))
            goto done;
        for (size_t i = 0; i < base_count; ++i)
            combined[i] = base_sources[i];
        for (size_t i = 0; i < build->extra_source_count; ++i)
            combined[base_count + i] = build->extra_sources[i];
        sources = combined;
        count = base_count + build->extra_source_count;
    }
    source.sources = sources;
    source.count = count;
    source.emit_only = meo_package_kind_is_dependency(build->package->manifest.kind);
    ok = compiler_generate_source_build(&source, package_resolve_module, package_load_module,
                                        build->graph);
    free(combined);
    /* Measure the actual package translation unit before the host removes
       its private staging files. Native validation can reposition the stream. */
    const char *measure = getenv("MEO_TRACE_NATIVE_BYTES");
    if (ok && measure && !strcmp(measure, "1")) {
        long bytes;
        if (fseek(build->generated, 0, SEEK_END) || (bytes = ftell(build->generated)) < 0) {
            fputs("cannot measure generated C file\n", stderr);
            ok = 0;
        } else {
            fprintf(stderr, "MEO generated C bytes: %ld\n", bytes);
        }
    }
    if (ok)
        ok = finish_stream(&build->generated, "generated C file") &&
             finish_stream(&build->declarations, "temporary declaration file") &&
             (!source.emit_only || finish_stream(&build->library_header, "generated library header"));
    if (build->debug_map) {
        int closed = fclose(build->debug_map);
        build->debug_map = NULL;
        if (closed) {
            fputs("cannot finish compiler debug map\n", stderr);
            ok = 0;
        }
    }
    if (ok)
        ok = build->finish(build);
done:
    if (!ok && build->paths->trace) fputs(build->paths->trace, stderr);
    meo_link_units = saved;
    return ok;
}
