/* Small, deterministic context-lifetime checks. No fault sweep. */
#define COMPILER_PROBE
#define MEO_ALLOCATION_PROBE_ENTRY unused_sweep
#include "../../../memory/allocations/providers/allocation_probe.c"

typedef struct {
    MeoSource provider;
    int resolves, loads, nested, invalid;
} Project;

static const MeoSource app = {
    "app/main.meo",
    "module app; import helpers; alias Reader = int64 Function(); "
    "T keep<T : value>(T nValue) { return nValue; } "
    "void main() { own Reader readOwner = () { return helpers.number(); }; "
    "int64 nValue = keep(readOwner()); }"
};

static const void *resolve_project(void *data, const void *owner, const char *name) {
    Project *project = data;
    if (owner != project || strcmp(name, "helpers")) return NULL;
    ++project->resolves;
    return &project->provider;
}

static int load_project(void *data, const void *owner, const char *name,
                        const MeoSource **sources, size_t *count) {
    Project *project = data;
    if (owner == project && !strcmp(name, "app")) {
        *sources = &app;
    } else if (owner == &project->provider && !strcmp(name, "helpers")) {
        ++project->loads;
        if (project->nested) {
            CompilerContext *outer = meo_context;
            size_t blocks = live_count, bytes = live_bytes;
            FILE *sink = tmpfile();
            if (!sink) return 0;
            int rejected = !meo_generate("nested.meo", "void main() { missing(); }", sink, 1);
            if (fclose(sink) || !rejected || meo_context != outer ||
                live_count != blocks || live_bytes != bytes || outer->package_context != project)
                project->invalid = 1;
        }
        *sources = &project->provider;
    } else {
        return 0;
    }
    *count = 1;
    return 1;
}

static int clean(void) {
    return !meo_context && !live_count && !live_bytes && total_allocations == total_frees;
}

static int closure(const char *path) {
    FILE *out = fopen(path, "wb");
    if (!out) return 0;
    int ok = meo_generate("a.meo", "alias TextReader = string Function();\n"
                          "void main() { own TextReader readerOwner = () { return \" 42 \"; }; readerOwner(); }",
                          out, 1);
    return !fclose(out) && ok && clean();
}

static int generate(Project *project, const char *path, int expected) {
    int resolves = project->resolves, loads = project->loads;
    FILE *output = fopen(path, "wb");
    if (!output) return 0;
    int ok = meo_generate_scoped_project(&app, 1, output, 1, project,
                                         resolve_project, load_project, project);
    return !fclose(output) && ok == expected && clean() && !project->invalid &&
           project->resolves > resolves && project->loads == loads + 1;
}

static int reject_native(void *data, FILE *out, FILE *decls, FILE *symbols) {
    if (out && decls && symbols && meo_context->resources->function_output)
        ++*(int *)data;
    return 0;
}

static int failures(void) {
    MeoSource source = {"control.meo", "void main() {}"};
    FILE *out = tmpfile(), *decls = tmpfile(), *symbols = tmpfile();
    int called = 0, ok = out && decls && symbols;
    if (ok) ok = !meo_generate_sources(NULL, 0, out, 1) && clean();
    attempts = 0;
    fail_at = 1;
    if (ok) ok = !meo_generate_sources(&source, 1, out, 1) && attempts == 1 && clean();
    fail_at = 0;
    if (ok) ok = !meo_generate_native_project(&source, 1, out, 1, NULL, NULL,
                                                decls, symbols, reject_native, &called) &&
                 called == 1 && clean();
    if (out && fclose(out)) ok = 0;
    if (decls && fclose(decls)) ok = 0;
    if (symbols && fclose(symbols)) ok = 0;
    return ok;
}

#include "../../../language/diagnostics/providers/source_ranges_probe.h"
#include "../../../language/diagnostics/providers/diagnostic_probe.h"
#include "frontend_probe.h"
#include "capabilities_probe.h"

/* Test-only front end. A failed check must not create C or retain its graph. */
static int check_file(const char *path) {
    char text[8192];
    FILE *file = fopen(path, "rb");
    if (!file) return 90;
    size_t n = fread(text, 1, sizeof text, file);
    int bad = ferror(file) || n == sizeof text;
    if (fclose(file) || bad) return 91;
    text[n] = 0;
    MeoSource input = {path, text};
    DiagnosticReport report;
    int ok = compiler_check_sources(&input, 1, &report);
    if (!clean() || ok != (report.count == 0)) return 92;
    if (!ok) {
        const Diagnostic *first = report.entries;
        if (first->truncated || !first->primary.source_id || first->primary.end > n) return 93;
        printf("%s:%d: %s\n", first->primary.path, first->legacy_line, first->message);
    }
    return ok ? 0 : 1;
}

/* Read-only semantic projection: no C destination is opened. */
static int program_file(const char *path) {
    char text[8192];
    FILE *file = fopen(path, "rb");
    if (!file) return 90;
    size_t n = fread(text, 1, sizeof text, file);
    int bad = ferror(file) || n == sizeof text;
    if (fclose(file) || bad) return 91;
    text[n] = 0;
    MeoSource input = {path, text};
    setvbuf(stdout, NULL, _IONBF, 0);
    return meo_dump_resolved_program(&input, 1, stdout) && clean() ? 0 : 1;
}

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--check")) return check_file(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "--program")) return program_file(argv[2]);
    Project a = {{"helpers/main.meo", "module helpers; public int64 number() { return 42; }"}};
    Project b = {{"helpers/main.meo", "module helpers; public int64 number() { return 17; }"}};
    if (atexit(check_cleanup)) return 90;
    report_attempts = 1;
    if (!check_capabilities()) return 15;
    if (!check_frontend()) return 14;
    if (!check_diagnostics()) return 13;
    if (!check_source_ranges()) return 12;
    if (!closure("closure-first.c")) return 9;
    FILE *out = tmpfile();
    if (!out) return 10;
    int accepted = meo_generate("bad.meo", "void main() { \"abc\".count(); }", out, 1);
    if (fclose(out) || accepted || !clean() || !closure("closure-second.c")) return 11;
    if (!generate(&a, "a.c", 1)) return 1;
    if (!generate(&b, "b.c", 1)) return 2;
    b.provider.text = "module helpers; public int64 number() { return missing(); }";
    if (!generate(&b, "bad.c", 0)) return 3;
    int old_loads = b.loads, old_resolves = b.resolves;
    if (!generate(&a, "repeat.c", 1)) return 4;
    if (!failures()) return 5;
    a.nested = 1;
    if (!generate(&a, "nested.c", 1)) return 6;
    if (b.loads != old_loads || b.resolves != old_resolves) return 7;
    if (!check_arena(0, 0) || !check_arena(0, 1) || !clean()) return 8;
    return 0;
}
