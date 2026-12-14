#include "package_build_internal.h"

int package_generate_build(Graph *graph, Package *package, const Vo4Source *entry, size_t entry_count,
                           FILE **generated, FILE **declarations, FILE *symbols,
                           Vo4ValidateNative validate_native, void *native_context,
                           unsigned disabled_features) {
    if (!vo4_generate_scoped_native_project_with_options(entry, entry_count, *generated, 1, package,
            package_resolve_module, package_load_module, graph, *declarations, symbols,
            validate_native, native_context, disabled_features))
        return 0;
    int result = fclose(*generated);
    *generated = NULL;
    if (result) {
        fputs("cannot finish generated C file\n", stderr);
        return 0;
    }
    result = fclose(*declarations);
    *declarations = NULL;
    if (result) {
        fputs("cannot finish temporary declaration file\n", stderr);
        return 0;
    }
    return 1;
}

int package_run_build(PackageBuild *build) {
    const Vo4Source *entry = NULL;
    size_t entry_count = 0;
    if (!package_entry_sources(build->graph, build->package, &entry, &entry_count) ||
        !package_collect_native_paths(build->graph, build->package, build->paths) ||
        !build->prepare(build))
        return 0;
    if (!package_generate_build(build->graph, build->package, entry, entry_count,
                                &build->generated, &build->declarations, build->symbols,
                                build->validate_native, build->native_context, build->disabled_features))
        return 0;
    return build->finish(build);
}
