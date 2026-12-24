/* Check-only analysis API lifetime and override checks. */
#define COMPILER_PROBE
#define VO4_ALLOCATION_PROBE_ENTRY unused_sweep
#include "allocation_probe.c"

static int clean(void) {
    return !vo4_context && !live_count && !live_bytes && total_allocations == total_frees;
}

static int has_symbol(const Vo4AnalysisResult *result, const char *kind,
                      const char *name, const char *type) {
    for (size_t i = 0; i < result->symbol_count; ++i) {
        const Vo4AnalysisSymbol *symbol = &result->symbols[i];
        if (!strcmp(symbol->kind, kind) && !strcmp(symbol->name, name) &&
            (!type || !strcmp(symbol->type, type)))
            return 1;
    }
    return 0;
}

int main(void) {
    if (atexit(check_cleanup)) return 90;
    report_attempts = 1;
    Vo4AnalysisContext *context = vo4_analysis_create();
    if (!context) return 1;
    const char *valid =
        "module app; class Box { int64 v_n; string v_label; } "
        "void main() { Box s_b = new Box(); s_b.v_n = 4; }";
    const char *invalid =
        "module app; void main() { missing(); }";
    const char *override =
        "module app; class OverrideBox { int64 v_answer; } "
        "void main() { OverrideBox s_b = new OverrideBox(); s_b.v_answer = 42; }";
    Vo4Source good = {"app/main.vo4", valid};
    Vo4Source bad = {"app/main.vo4", invalid};
    Vo4AnalysisResult result = {0};
    for (int repeat = 0; repeat < 3; ++repeat) {
        if (!vo4_analysis_analyze(context, &good, 1, &result) || !result.success ||
            !has_symbol(&result, "function", "main", NULL) ||
            !has_symbol(&result, "class", "Box", "Box") ||
            !has_symbol(&result, "field", "v_n", "int64") ||
            !has_symbol(&result, "field", "v_label", "string") || !clean()) {
            vo4_analysis_result_destroy(&result);
            vo4_analysis_destroy(context);
            return 2;
        }
        vo4_analysis_result_destroy(&result);
    }
    if (!vo4_analysis_analyze(context, &bad, 1, &result) || result.success ||
        !result.diagnostic_count || !result.diagnostics[0].message[0] ||
        strcmp(result.diagnostics[0].primary.path, "app/main.vo4") || !clean()) {
        vo4_analysis_result_destroy(&result);
        vo4_analysis_destroy(context);
        return 3;
    }
    char first_error[512];
    memcpy(first_error, result.diagnostics[0].message, sizeof(first_error));
    printf("DIAGNOSTIC %s\n", first_error);
    vo4_analysis_result_destroy(&result);
    if (!vo4_analysis_override_source(context, "app/main.vo4", override) ||
        !vo4_analysis_analyze(context, &bad, 1, &result) || !result.success ||
        !has_symbol(&result, "class", "OverrideBox", "OverrideBox") ||
        !has_symbol(&result, "field", "v_answer", "int64") ||
        strcmp(bad.text, invalid) || !clean()) {
        vo4_analysis_result_destroy(&result);
        vo4_analysis_destroy(context);
        return 4;
    }
    vo4_analysis_reset(context);
    if (!vo4_analysis_analyze(context, &bad, 1, &result) || result.success ||
        result.diagnostic_count != 1 || strcmp(result.diagnostics[0].message, first_error) ||
        !clean()) {
        vo4_analysis_result_destroy(&result);
        vo4_analysis_destroy(context);
        return 5;
    }
    vo4_analysis_result_destroy(&result);
    if (!vo4_analysis_analyze(context, &good, 1, &result) || !result.success) {
        vo4_analysis_result_destroy(&result);
        vo4_analysis_destroy(context);
        return 6;
    }
    vo4_analysis_destroy(context);
    /* A result owns its copied strings and remains readable after context
       closure; only the explicit result destructor releases them. */
    if (!has_symbol(&result, "function", "main", NULL) || !clean()) {
        vo4_analysis_result_destroy(&result);
        return 7;
    }
    vo4_analysis_result_destroy(&result);
    if (!clean() || live_count || live_bytes || total_allocations != total_frees) return 8;
    puts("PASS reusable analysis context, overrides, diagnostics and symbols");
    return 0;
}
