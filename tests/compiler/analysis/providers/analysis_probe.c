/* Check-only analysis API lifetime and override checks. */
#define COMPILER_PROBE
#define MEO_ALLOCATION_PROBE_ENTRY unused_sweep
#include "../../../memory/allocations/providers/allocation_probe.c"

static int clean(void) {
    return !meo_context && !live_count && !live_bytes && total_allocations == total_frees;
}

static int has_symbol(const MeoAnalysisResult *result, const char *kind,
                      const char *name, const char *type) {
    for (size_t i = 0; i < result->symbol_count; ++i) {
        const MeoAnalysisSymbol *symbol = &result->symbols[i];
        if (!strcmp(symbol->kind, kind) && !strcmp(symbol->name, name) &&
            (!type || !strcmp(symbol->type, type)))
            return 1;
    }
    return 0;
}

static int declarations_match_symbols(const MeoAnalysisResult *result) {
    if (result->occurrences_truncated)
        return 0;
    for (size_t i = 0; i < result->occurrence_count; ++i) {
        const MeoAnalysisOccurrence *occurrence = &result->occurrences[i];
        if (occurrence->symbol_index >= result->symbol_count ||
            occurrence->source_id == (size_t)-1 ||
            !occurrence->resolved_type || !occurrence->resolved_type[0])
            return 0;
        if (occurrence->role != MEO_ANALYSIS_OCCURRENCE_DECLARATION &&
            occurrence->role != MEO_ANALYSIS_OCCURRENCE_REFERENCE)
            return 0;
        if (occurrence->role != MEO_ANALYSIS_OCCURRENCE_DECLARATION)
            continue;
        const MeoAnalysisSymbol *symbol = &result->symbols[occurrence->symbol_index];
        if (!symbol->path[0] || strcmp(occurrence->path, symbol->path) ||
            occurrence->begin != symbol->begin || occurrence->end != symbol->end)
            return 0;
    }
    size_t source_symbols = 0;
    size_t declarations = 0;
    for (size_t j = 0; j < result->occurrence_count; ++j)
        if (result->occurrences[j].role == MEO_ANALYSIS_OCCURRENCE_DECLARATION)
            ++declarations;
    for (size_t i = 0; i < result->symbol_count; ++i) {
        if (!result->symbols[i].path[0]) continue;
        ++source_symbols;
        size_t matches = 0;
        for (size_t j = 0; j < result->occurrence_count; ++j)
            if (result->occurrences[j].symbol_index == i &&
                result->occurrences[j].role == MEO_ANALYSIS_OCCURRENCE_DECLARATION)
                ++matches;
        if (matches != 1) return 0;
    }
    return source_symbols == declarations && source_symbols > 0;
}

int main(void) {
    if (atexit(check_cleanup)) return 90;
    report_attempts = 1;
    MeoAnalysisContext *context = meo_analysis_create();
    if (!context) return 1;
    const char *valid =
        "module app; class Box { int64 nValue; string labelValue; } "
        "void main() { own Box bOwner = new Box(); bOwner.nValue = 4; }";
    const char *invalid =
        "module app; void main() { missing(); }";
    const char *override =
        "module app; class OverrideBox { int64 answerValue; } "
        "void main() { own OverrideBox bOwner = new OverrideBox(); bOwner.answerValue = 42; }";
    MeoSource good = {"app/main.meo", valid};
    MeoSource bad = {"app/main.meo", invalid};
    MeoAnalysisResult result = {0};
    for (int repeat = 0; repeat < 3; ++repeat) {
        if (!meo_analysis_analyze(context, &good, 1, &result) || !result.success ||
            !has_symbol(&result, "function", "main", NULL) ||
            !has_symbol(&result, "class", "Box", "Box") ||
            !has_symbol(&result, "field", "nValue", "int64") ||
            !has_symbol(&result, "field", "labelValue", "string") ||
            !declarations_match_symbols(&result) || !clean()) {
            meo_analysis_result_destroy(&result);
            meo_analysis_destroy(context);
            return 2;
        }
        meo_analysis_result_destroy(&result);
    }
    if (!meo_analysis_analyze(context, &bad, 1, &result) || result.success ||
        !result.diagnostic_count || !result.diagnostics[0].message[0] ||
        strcmp(result.diagnostics[0].primary.path, "app/main.meo") || !clean()) {
        meo_analysis_result_destroy(&result);
        meo_analysis_destroy(context);
        return 3;
    }
    char first_error[512];
    memcpy(first_error, result.diagnostics[0].message, sizeof(first_error));
    printf("DIAGNOSTIC %s\n", first_error);
    meo_analysis_result_destroy(&result);
    if (!meo_analysis_override_source(context, "app/main.meo", override) ||
        !meo_analysis_analyze(context, &bad, 1, &result) || !result.success ||
        !has_symbol(&result, "class", "OverrideBox", "OverrideBox") ||
        !has_symbol(&result, "field", "answerValue", "int64") ||
        strcmp(bad.text, invalid) || !clean()) {
        meo_analysis_result_destroy(&result);
        meo_analysis_destroy(context);
        return 4;
    }
    meo_analysis_reset(context);
    if (!meo_analysis_analyze(context, &bad, 1, &result) || result.success ||
        result.diagnostic_count != 1 || strcmp(result.diagnostics[0].message, first_error) ||
        !clean()) {
        meo_analysis_result_destroy(&result);
        meo_analysis_destroy(context);
        return 5;
    }
    meo_analysis_result_destroy(&result);
    if (!meo_analysis_analyze(context, &good, 1, &result) || !result.success) {
        meo_analysis_result_destroy(&result);
        meo_analysis_destroy(context);
        return 6;
    }
    meo_analysis_destroy(context);
    /* A result owns its copied strings and remains readable after context
       closure; only the explicit result destructor releases them. */
    if (!has_symbol(&result, "function", "main", NULL) || !clean()) {
        meo_analysis_result_destroy(&result);
        return 7;
    }
    meo_analysis_result_destroy(&result);
    if (!clean() || live_count || live_bytes || total_allocations != total_frees) return 8;
    puts("PASS reusable analysis context, overrides, diagnostics and symbols");
    return 0;
}
