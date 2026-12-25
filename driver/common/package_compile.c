#include "package_build_internal.h"
#include <string.h>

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

static int prepare_output(Vo4SourceBuild *out, void *context) {
    PackageBuild *build = context;
    package_select_native_paths(build->graph, out);
    if (!package_collect_native_paths(build->graph, build->package, build->paths) ||
        !build->prepare(build))
        return 0;
    vo4_link_units = build->paths->units;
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
    Vo4SourceBuild source = {0};
    source.entry_package = build->package;
    source.emit_only = !strcmp(build->package->manifest.kind, "library");
    source.disabled_features = build->disabled_features;
    source.readiness = package_readiness;
    source.inline_provider = package_inline_provider;
    source.load_source = package_load_source;
    source.load_default_binding = package_load_default_binding;
    source.prepare = prepare_output;
    source.prepare_context = build;
    source.debug_map = build->debug_map;
    NativeUnits saved = vo4_link_units;
    vo4_link_units = (NativeUnits){0};
    int ok = package_entry_sources(build->graph, build->package, &source.sources, &source.count) &&
             compiler_generate_source_build(&source, package_resolve_module, package_load_module,
                                            build->graph);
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
    vo4_link_units = saved;
    return ok;
}
