/* Semantic occurrence capture probe: locals, parameters, members and types. */
#define COMPILER_PROBE
#define MEO_ALLOCATION_PROBE_ENTRY unused_sweep
#include "../../../memory/allocations/providers/allocation_probe.c"

static int clean(void) {
    return !meo_context && !live_count && !live_bytes &&
           total_allocations == total_frees;
}

static size_t text_offset(const char *text, const char *needle) {
    const char *found = strstr(text, needle);
    return found ? (size_t)(found - text) : (size_t)-1;
}

static size_t find_symbol(const MeoAnalysisResult *result, const char *kind,
                          const char *name, const char *path,
                          const char *owner_text, const char *type) {
    for (size_t i = 0; i < result->symbol_count; ++i) {
        const MeoAnalysisSymbol *symbol = &result->symbols[i];
        if (!strcmp(symbol->kind, kind) && !strcmp(symbol->name, name) &&
            (!path || !strcmp(symbol->path, path)) &&
            (!owner_text || !strcmp(symbol->owner, owner_text)) &&
            (!type || !strcmp(symbol->type, type)))
            return i;
    }
    return (size_t)-1;
}

static int reference_at(const MeoAnalysisResult *result, size_t symbol_index,
                        const char *path, size_t begin, const char *type) {
    for (size_t i = 0; i < result->occurrence_count; ++i) {
        const MeoAnalysisOccurrence *occurrence = &result->occurrences[i];
        if (occurrence->role == MEO_ANALYSIS_OCCURRENCE_REFERENCE &&
            occurrence->symbol_index == symbol_index &&
            !strcmp(occurrence->path, path) &&
            occurrence->begin == begin &&
            occurrence->end == begin + strlen(result->symbols[symbol_index].name) &&
            (!type || !strcmp(occurrence->resolved_type, type)))
            return 1;
    }
    return 0;
}

static int declaration_coverage(const MeoAnalysisResult *result) {
    if (result->occurrences_truncated)
        return 0;
    for (size_t i = 0; i < result->occurrence_count; ++i) {
        const MeoAnalysisOccurrence *occurrence = &result->occurrences[i];
        if (occurrence->symbol_index >= result->symbol_count ||
            occurrence->source_id >= 2 ||
            occurrence->begin >= occurrence->end ||
            !occurrence->resolved_type || !occurrence->resolved_type[0])
            return 0;
        if (occurrence->role != MEO_ANALYSIS_OCCURRENCE_DECLARATION &&
            occurrence->role != MEO_ANALYSIS_OCCURRENCE_REFERENCE)
            return 0;
    }
    size_t source_symbols = 0;
    for (size_t i = 0; i < result->symbol_count; ++i) {
        const MeoAnalysisSymbol *symbol = &result->symbols[i];
        if (!symbol->path[0]) continue;
        ++source_symbols;
        size_t declarations = 0;
        for (size_t j = 0; j < result->occurrence_count; ++j) {
            const MeoAnalysisOccurrence *occurrence = &result->occurrences[j];
            if (occurrence->role != MEO_ANALYSIS_OCCURRENCE_DECLARATION ||
                occurrence->symbol_index != i)
                continue;
            if (strcmp(occurrence->path, symbol->path) ||
                occurrence->begin != symbol->begin ||
                occurrence->end != symbol->end ||
                strcmp(occurrence->resolved_type, symbol->type))
                return 0;
            ++declarations;
        }
        if (declarations != 1)
            return 0;
    }
    return source_symbols > 0;
}

int main(void) {
    if (atexit(check_cleanup)) return 90;
    report_attempts = 1;
    static const char *geometry_source =
        "module app;\n"
        "public class Point {\n"
        "    int64 xValue;\n"
        "    int64 yValue;\n"
        "    constructor(int64 xValue, int64 yValue) { this.xValue = xValue; this.yValue = yValue; }\n"
        "}\n"
        "public class Counter {\n"
        "    int64 valueData;\n"
        "    constructor(int64 startValue) {\n"
        "        this.valueData = startValue;\n"
        "    }\n"
        "    int64 bump(int64 by) {\n"
        "        int64 total = this?.valueData + by;\n"
        "        return total;\n"
        "    }\n"
        "}\n"
        "public int64 add(int64 aValue, int64 bValue) {\n"
        "    int64 sumValue = aValue + bValue;\n"
        "    return sumValue;\n"
        "}\n"
        "public enum Mode { Low = 0, High = 1 }\n";
    static const char *app_source =
        "module app;\n"
        "int64 shadowName() { return 5; }\n"
        "int64 local_shadow() {\n"
        "    int64 shadowName = shadowName();\n"
        "    return shadowName;\n"
        "}\n"
        "int64 use_shadow({int64 sumValue}) {\n"
        "    int64 outerValue = sumValue;\n"
        "    return outerValue + sumValue;\n"
        "}\n"
        "void main() {\n"
        "    outer: while (true) { while (true) { break outer; } }\n"
        "    own Point pointOwner = new Point(4, 5);\n"
        "    own Counter counterOwner = new Counter(10);\n"
        "    int64 valueData = add(pointOwner.xValue, pointOwner.yValue);\n"
        "    int64 bumped = counterOwner.bump(valueData);\n"
        "    int64 checkedValue = use_shadow(sumValue = 3);\n"
        "    int64 localValue = local_shadow();\n"
        "    Mode modeValue = Mode.High;\n"
        "    if (bumped + checkedValue + localValue == 0) { return; }\n"
        "    if (modeValue == Mode.Low) { return; }\n"
        "}\n";
    MeoSource sources[2] = {
        {"app/main.meo", app_source},
        {"app/geometry.meo", geometry_source},
    };
    MeoAnalysisContext *context = meo_analysis_create();
    if (!context) return 1;
    MeoAnalysisResult result = {0};
    if (!meo_analysis_analyze(context, sources, 2, &result) ||
        !result.success || !clean() ||
        !declaration_coverage(&result)) {
        if (result.diagnostic_count)
            fprintf(stderr, "unexpected diagnostic: %s\n",
                    result.diagnostics[0].message);
        meo_analysis_result_destroy(&result);
        meo_analysis_destroy(context);
        return 2;
    }
    const char *AP = "app/main.meo";
    const char *GP = "app/geometry.meo";
    size_t add = find_symbol(&result, "function", "add", GP, NULL, "int64");
    size_t use_shadow = find_symbol(&result, "function", "use_shadow", AP, NULL, "int64");
    size_t shadowName = find_symbol(&result, "function", "shadowName", AP, NULL, "int64");
    size_t bump = find_symbol(&result, "method", "bump", GP, "Counter", "int64");
    size_t field_x = find_symbol(&result, "field", "xValue", GP, "Point", "int64");
    size_t point = find_symbol(&result, "class", "Point", GP, NULL, "Point");
    size_t counter = find_symbol(&result, "class", "Counter", GP, NULL, "Counter");
    size_t mode = find_symbol(&result, "enum", "Mode", GP, NULL, "Mode");
    size_t high = find_symbol(&result, "enum_member", "High", GP, "Mode", "Mode");
    size_t outer_param = find_symbol(&result, "parameter", "sumValue", AP, "use_shadow", "int64");
    size_t shadow_local = find_symbol(&result, "local", "shadowName", AP, "local_shadow", "int64");
    size_t main_value = find_symbol(&result, "local", "valueData", AP, "main", "int64");
    if (add == (size_t)-1 || use_shadow == (size_t)-1 ||
        shadowName == (size_t)-1 || bump == (size_t)-1 ||
        field_x == (size_t)-1 || point == (size_t)-1 || counter == (size_t)-1 ||
        mode == (size_t)-1 || high == (size_t)-1 ||
        outer_param == (size_t)-1 || shadow_local == (size_t)-1 ||
        main_value == (size_t)-1) {
        fprintf(stderr,
                "missing semantic symbols: add=%lld use_shadow=%lld shadowName=%lld bump=%lld field=%lld point=%lld counter=%lld mode=%lld high=%lld param=%lld local=%lld main_value=%lld\n",
                (long long)add, (long long)use_shadow, (long long)shadowName,
                (long long)bump, (long long)field_x, (long long)point,
                (long long)counter, (long long)mode, (long long)high,
                (long long)outer_param, (long long)shadow_local,
                (long long)main_value);
        for (size_t i = 0; i < result.symbol_count; ++i)
            if (!strcmp(result.symbols[i].name, "bump"))
                fprintf(stderr, "bump symbol kind=%s path=%s type=%s owner=%s %zu..%zu\n",
                        result.symbols[i].kind, result.symbols[i].path,
                        result.symbols[i].type, result.symbols[i].owner,
                        result.symbols[i].begin, result.symbols[i].end);
        meo_analysis_result_destroy(&result);
        meo_analysis_destroy(context);
        return 3;
    }
    size_t loop = find_symbol(&result, "loop_label", "outer", AP, "", "loop label");
    if (loop == (size_t)-1 ||
        !reference_at(&result, loop, AP, text_offset(app_source, "outer;"), NULL) ||
        !reference_at(&result, add, AP, text_offset(app_source, "add(pointOwner.xValue"), "int64") ||
        !reference_at(&result, bump, AP, text_offset(app_source, "bump(valueData"), "int64") ||
        !reference_at(&result, field_x, AP,
                      text_offset(app_source, "pointOwner.xValue") + strlen("pointOwner."), "int64") ||
        !reference_at(&result, point, AP, text_offset(app_source, "Point pointOwner"), "Point") ||
        !reference_at(&result, counter, AP,
                      text_offset(app_source, "Counter(10)"), "Counter") ||
        !reference_at(&result, use_shadow, AP, text_offset(app_source, "use_shadow(sumValue = 3)"), "int64") ||
        !reference_at(&result, outer_param, AP, text_offset(app_source, "sumValue = 3)"), "int64") ||
        !reference_at(&result, high, AP,
                      text_offset(app_source, "Mode.High") + strlen("Mode."), "Mode") ||
        !reference_at(&result, main_value, AP,
                      text_offset(app_source, "bump(valueData)") + strlen("bump("), "int64") ||
        !reference_at(&result, outer_param, AP,
                      text_offset(app_source, "int64 outerValue = sumValue;") +
                      strlen("int64 outerValue = "), "int64") ||
        !reference_at(&result, outer_param, AP,
                      text_offset(app_source, "return outerValue + sumValue;") +
                      strlen("return outerValue + "), "int64") ||
        !reference_at(&result, shadowName, AP,
                      text_offset(app_source, "int64 shadowName = shadowName();") +
                      strlen("int64 shadowName = "), "int64") ||
        !reference_at(&result, shadow_local, AP,
                      text_offset(app_source, "return shadowName;") +
                      strlen("return "), "int64") ||
        !reference_at(&result, mode, AP,
                      text_offset(app_source, "Mode modeValue"), "Mode")) {
        fprintf(stderr, "missing resolved semantic reference\n");
        for (size_t i = 0; i < result.occurrence_count; ++i) {
            const MeoAnalysisOccurrence *occurrence = &result.occurrences[i];
            if (occurrence->role != MEO_ANALYSIS_OCCURRENCE_REFERENCE)
                continue;
            const MeoAnalysisSymbol *symbol = &result.symbols[occurrence->symbol_index];
            fprintf(stderr, "ref %zu..%zu %s %s %s -> %s\n",
                    occurrence->begin, occurrence->end, occurrence->path,
                    symbol->kind, symbol->name, occurrence->resolved_type);
        }
        meo_analysis_result_destroy(&result);
        meo_analysis_destroy(context);
        return 4;
    }
    meo_analysis_result_destroy(&result);
    meo_analysis_destroy(context);
    if (!clean() || live_count || live_bytes || total_allocations != total_frees)
        return 5;
    puts("PASS semantic locals, parameters, fields, members, types and shadowing");
    return 0;
}
