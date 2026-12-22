/* Track the compiler arena, graph, TOML and native path allocations together. */
#include <stdint.h>
#include <string.h>
#include "common/package_build_internal.h"
#include "package_allocations.h"

static void *tracked_calloc(size_t count, size_t size) {
    if (size && count > SIZE_MAX / size)
        return NULL;
    void *p = tracked_realloc(NULL, count * size);
    return p ? memset(p, 0, count * size) : NULL;
}

#define malloc(size) tracked_realloc(NULL, size)
#define realloc tracked_realloc
#define calloc tracked_calloc
#define free tracked_free
#include "compiler.c"
#include "host/windows/package_paths.c"
#include "host/windows/package_sources.c"
#include "common/package_graph.c"
#include "common/package_native.c"
#include "common/source_build.c"
#undef free
#undef calloc
#undef realloc
#undef malloc

static unsigned root_lookups;
PackagePath *package_stdlib_path(void) {
    ++root_lookups;
    return package_path_from_utf8("stdlib");
}
int package_local_lock(Graph *g, Package *p, int update, int locked) {
    abort(); /* Standard discovery must not touch the consumer lock. */
}

static int check_graph(void) {
    Graph graph = {0};
    root_lookups = 0;
    const Package *p = package_resolve_module(&graph, NULL, "std.console");
    const Package *other = package_resolve_module(&graph, NULL, "std.net");
    const Package *shared = p ? package_resolve_module(&graph, p, "std.process") : NULL;
    int ok = shared && other &&
             package_resolve_module(&graph, p, "console") == &standard_import_redirect &&
             package_resolve_module(&graph, other, "std.process") == shared &&
             package_resolve_module(&graph, p, "std.process") == shared &&
             p->import_count == 1 && other->import_count == 1 &&
             !p->deps && !other->deps && !package_resolve_module(&graph, p, "process");
    package_free_graph(&graph);
    for (size_t i = 0; i < STD_PACKAGE_COUNT; i++)
        if (graph.providers[i])
            return 0;
    return ok && root_lookups == 1 && !graph.stdlib_root &&
           !graph.packages && !live && !invalid_free;
}

static int local(void *context, const char *name, const Vo4Source **files, size_t *count) {
    *files = context;
    *count = 1;
    return !strcmp(name, "app");
}

enum FailureStage { NORMAL, SELECTIVE_IMPORT, NATIVE_VALIDATION };
static int validation_called;

static int validate(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    validation_called = 1;
    return !context && !ferror(generated) && !ferror(declarations) && !ferror(symbols);
}

static int save(void *context, FILE *generated) {
    NativePaths *paths = context;
    return paths->header_count == 2 && paths->library_count == 2 &&
           !wcscmp(paths->headers[0], L"user.h") && !wcscmp(paths->libraries[0], L"user.a") &&
           wcsstr(paths->headers[1], L"answer.h") && wcsstr(paths->libraries[1], L"answer.a");
}

static int discover(int failure, int compatible, enum FailureStage reject) {
    Vo4Source source = {"app/main.vo4",
        reject == SELECTIVE_IMPORT ? "module app; import std.console; import std.process { missing }; void main() {}" :
        "module app; import std.console; import std.net; import std.process as p; "
        "import builtin.process { answer }; void main() { int64 v_sum = p.answer() + answer(); \" abc \".trim().toUpper(); }"};
    const wchar_t *headers[] = {L"user.h"}, *libraries[] = {L"user.a"};
    NativePaths paths = {headers, libraries, 1, 1};
    Vo4SourceBuild build = {
        .sources = &source, .count = 1, .module_context = &source, .load_module = local,
        .generated = tmpfile(), .declarations = tmpfile(), .symbols = tmpfile(),
        .validate_native = validate, .native_context = reject == NATIVE_VALIDATION ? &source : NULL,
        .target = "windows-x86_64", .emit_only = 1, .save_generated = save, .output_context = &paths,
        .headers = &paths.headers, .libraries = &paths.libraries,
        .header_count = &paths.header_count, .library_count = &paths.library_count
    };
    calls = invalid_free = 0;
    fail_at = failure;
    validation_called = 0;
    int ready = build.generated && build.declarations && build.symbols;
    int ok = ready && driver_run_source_build(&build);
    if (build.generated && fclose(build.generated)) ready = 0;
    if (build.declarations && fclose(build.declarations)) ready = 0;
    if (build.symbols && fclose(build.symbols)) ready = 0;
    if (!ready || allocations || entry_module || functions || classes || structs || function_output)
        return 0;
    if (!failure && validation_called != (compatible && reject != SELECTIVE_IMPORT))
        return 0;
    if (paths.headers != headers || paths.libraries != libraries ||
        paths.header_count != 1 || paths.library_count != 1)
        return 0;
    if (live || invalid_free || ok != (compatible && !failure && !reject)) {
        printf("failure=%d live=%d invalid=%d ok=%d\n", failure, live, invalid_free, ok);
        return 0;
    }
    return 1;
}

int main(int argc, char **argv) {
    int compatible = argc == 1;
    toml_option_t options = toml_default_option();
    options.mem_realloc = tracked_realloc;
    options.mem_free = tracked_free;
    toml_set_option(options);
    if (!discover(0, compatible, NORMAL) || !calls)
        return 1;
    int total = calls;
    DWORD before, after;
    if (!GetProcessHandleCount(GetCurrentProcess(), &before))
        return 1;
    for (int i = 1; i <= total; ++i)
        if (!discover(i, compatible, NORMAL))
            return 1;
    if (!discover(0, compatible, NORMAL))
        return 1;
    if (compatible && (!check_graph() || !discover(0, 1, SELECTIVE_IMPORT) ||
                       !discover(0, 1, NORMAL) || !discover(0, 1, NATIVE_VALIDATION) ||
                       !discover(0, 1, NORMAL)))
        return 1;
    toml_set_option(toml_default_option());
    if (!GetProcessHandleCount(GetCurrentProcess(), &after))
        return 1;
    if (after != before) {
        fprintf(stderr, "process handles changed from %lu to %lu\n", before, after);
        return 1;
    }
    printf("PASS %s cleanup at %d allocation failures, stable handle count %lu\n",
           compatible ? "compiler and package" : "revision mismatch", total, after);
    return 0;
}
