/* The same package graph is valid for analysis and invalid for an emitting
   host that cannot validate C. Track analysis snapshots as well as the arena. */
#define COMPILER_PROBE
#define MEO_ALLOCATION_PROBE_ENTRY unused_sweep
#include "../../../memory/allocations/providers/allocation_probe.c"

static void *analysis_realloc(void *old, size_t size) {
    if (!old) return probe_malloc(size);
    size_t i = 0;
    while (i < live_count && live[i] != old) ++i;
    if (i == live_count || !size) abort();
    if (fail_allocation()) return NULL;
    void *next = realloc(old, size);
    if (next) {
        live_bytes = live_bytes - live_sizes[i] + size;
        live_sizes[i] = size;
        live[i] = next;
        if (peak_live_bytes < live_bytes) peak_live_bytes = live_bytes;
    }
    return next;
}

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc analysis_realloc
#define free probe_free
#include "core/analysis.c"
#undef free
#undef realloc
#undef calloc
#undef malloc

static const MeoSource app = {
    "app/main.meo", "module app; import helpers; void main() { helpers.add(); }"
};
#define ALIASES "extern \"C\" struct Point as \"VendorPoint\" { c_int xValue as \"x\"; }\n" \
                "extern \"C\" c_int readPoint(Point p) as \"vendor_read\";\n"
#define PROVIDER "module helpers;\nextern \"C\" c_int simple_add(c_int aValue, c_int bValue);\n"
static const MeoSource valid = {
    "helpers/add.meo", PROVIDER ALIASES "public void add() { unsafe { simple_add(4, 5); readPoint(Point(2)); } }"
};
static const MeoSource invalid = {
    "helpers/add.meo", PROVIDER "public void add() { simple_add(4, 5); }"
};

/* Reuse the same context across a verified helper graph, a cycle and a
   subsequent successful reply. No declaration or verification state survives. */
#define REPLY PROVIDER "extern \"C\" int64 query(int64 seedValue, c_reply_int64 policyValue);\n" \
    "public void add() { unsafe { query(2, policy); } }\n" \
    "int64 policy(int64 xValue) { return helper(xValue); }\n"
static const MeoSource valid_reply = {
    "helpers/add.meo", REPLY "int64 helper(int64 xValue) { return xValue + 1; }\n"
    "extern \"C\" bool checkLetter(char4 seedValue, c_reply<char4, bool> policyValue);\n"
    "bool matches(char4 xValue) { return xValue == 'A'; }\n"
    "bool selected() { unsafe { return checkLetter('A', matches); } }"
};
static const MeoSource invalid_reply = {
    "helpers/add.meo", REPLY "int64 helper(int64 xValue) { return policy(xValue); }"
};

typedef struct {
    const MeoSource *provider;
    int loads;
} Project;

static const void *resolve(void *data, const void *owner, const char *name) {
    Project *project = data;
    return owner == project && !strcmp(name, "helpers") ? project->provider : NULL;
}

static int load(void *data, const void *owner, const char *name,
                const MeoSource **sources, size_t *count) {
    Project *project = data;
    if (owner == project && !strcmp(name, "app")) {
        *sources = &app;
    } else if (owner == project->provider && !strcmp(name, "helpers")) {
        *sources = project->provider;
        ++project->loads;
    } else {
        return 0;
    }
    *count = 1;
    return 1;
}

static int unsupported_build(void) {
    Project project = {&valid};
    FILE *output = tmpfile();
    if (!output) return 0;
    int accepted = meo_generate_scoped_project(&app, 1, output, 1, &project,
                                               resolve, load, &project);
    int empty = ftell(output) == 0 && !ferror(output);
    return !fclose(output) && !accepted && empty && project.loads == 1 &&
           !meo_context && !live_count && !live_bytes;
}

static int has_binding(const MeoAnalysisResult *result) {
    for (size_t i = 0; i < result->symbol_count; ++i) {
        const MeoAnalysisSymbol *s = &result->symbols[i];
        if (!strcmp(s->kind, "external") && !strcmp(s->name, "simple_add") &&
            !strcmp(s->path, valid.path) && s->line == 2)
            return 1;
    }
    return 0;
}

static int analyze(MeoAnalysisContext *context, const MeoSource *provider, unsigned failure) {
    Project project = {provider};
    MeoAnalysisQuery query = {
        .sources = &app, .count = 1, .entry_package = &project,
        .resolve_package = resolve, .load_module = load, .package_context = &project,
    };
    MeoAnalysisResult result = {0};
    size_t blocks = live_count, bytes = live_bytes;
    fail_at = failure ? attempts + failure : 0;
    int decision = meo_analysis_analyze_query(context, &query, &result);
    int ok;
    if (failure) {
        ok = attempts >= fail_at && !result.success && !result.symbol_count &&
             !result.occurrence_count && (!decision ||
             (result.diagnostic_count && strstr(result.diagnostics[0].message, "out of memory")));
    } else if (provider == &valid || provider == &valid_reply) {
        ok = decision && project.loads == 1 && result.success &&
             !result.diagnostic_count && has_binding(&result);
    } else {
        MeoAnalysisDiagnostic *d = &result.diagnostics[0];
        ok = decision && project.loads == 1 && !result.success &&
             result.diagnostic_count && !strcmp(d->primary.path, invalid.path) &&
             (provider == &invalid_reply ?
              d->legacy_line == 6 && strstr(d->message, "forbids recursive") :
              d->legacy_line == 3 && strstr(d->message, "requires an unsafe block"));
    }
    fail_at = 0;
    if (!ok)
        fprintf(stderr, "analysis failure=%u decision=%d success=%d loads=%d diagnostic=%s\n",
                failure, decision, result.success, project.loads, result.diagnostics[0].message);
    meo_analysis_result_destroy(&result);
    return ok && !meo_context && live_count == blocks && live_bytes == bytes;
}

int main(void) {
    if (atexit(check_cleanup)) return 90;
    report_attempts = 1;
    if (!unsupported_build()) return 1;
    MeoAnalysisContext *context = meo_analysis_create();
    if (!context) return 2;
    unsigned start = attempts;
    int ok = analyze(context, &valid, 0);
    unsigned success_cost = attempts - start;
    start = attempts;
    ok = ok && analyze(context, &invalid, 0);
    unsigned rejection_cost = attempts - start;
    /* Four selected failures: merge, arena, final symbol table, diagnostic copy. */
    ok = ok && success_cost > 2 && rejection_cost > 2 &&
         analyze(context, &valid, 1) && analyze(context, &valid, 2) &&
         analyze(context, &valid, success_cost) && analyze(context, &invalid, rejection_cost) &&
         analyze(context, &valid, 0);
    start = attempts;
    ok = ok && analyze(context, &valid_reply, 0);
    unsigned reply_cost = attempts - start;
    start = attempts;
    ok = ok && analyze(context, &invalid_reply, 0);
    unsigned cycle_cost = attempts - start;
    ok = ok && reply_cost > 2 && cycle_cost > 2 &&
         analyze(context, &valid_reply, 2) && analyze(context, &valid_reply, reply_cost) &&
         analyze(context, &invalid_reply, cycle_cost) && analyze(context, &valid_reply, 0);
    meo_analysis_destroy(context);
    if (!ok || live_count || live_bytes || total_allocations != total_frees) return 3;
    puts("PASS scoped build guard, native analysis reuse and four allocation failures");
    puts("PASS reply analysis reuse, recursive rejection and three allocation failures");
    return 0;
}
