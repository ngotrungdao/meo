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
    if (!strcmp(build->package->manifest.kind, "library")) {
        if (!build->library_header) {
            fputs("cannot prepare library header output\n", stderr);
            return 0;
        }
        if (!vo4_generate_scoped_native_library_with_options(entry, entry_count, build->generated,
                build->package, package_resolve_module, package_load_module, build->graph,
                build->declarations, build->symbols, build->library_header,
                validate_library_native, build, build->disabled_features))
            return 0;
        int closed = fclose(build->generated);
        build->generated = NULL;
        if (closed) {
            fputs("cannot finish generated C file\n", stderr);
            return 0;
        }
        closed = fclose(build->declarations);
        build->declarations = NULL;
        if (closed) {
            fputs("cannot finish temporary declaration file\n", stderr);
            return 0;
        }
        closed = fclose(build->library_header);
        build->library_header = NULL;
        if (closed) {
            fputs("cannot finish generated library header\n", stderr);
            return 0;
        }
    } else if (!package_generate_build(build->graph, build->package, entry, entry_count,
                                       &build->generated, &build->declarations, build->symbols,
                                       build->validate_native, build->native_context, build->disabled_features)) {
        return 0;
    }
    return build->finish(build);
}
