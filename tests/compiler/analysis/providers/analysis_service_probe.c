/* Driver analysis service snapshot ownership and override checks. */
#define COMPILER_PROBE
#define MEO_ALLOCATION_PROBE_ENTRY unused_sweep
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "analysis/analysis_service.h"

static int clean(void) {
    return !meo_context && !live_count && !live_bytes &&
           total_allocations == total_frees;
}

static int valid_occurrences(const MeoAnalysisResult *result) {
    if (!result->occurrence_count)
        return 0;
    size_t source_symbols = 0;
    for (size_t i = 0; i < result->occurrence_count; ++i) {
        const MeoAnalysisOccurrence *occurrence = &result->occurrences[i];
        if (occurrence->symbol_index >= result->symbol_count ||
            occurrence->source_id != 0 ||
            !occurrence->resolved_type || !occurrence->resolved_type[0] ||
            (occurrence->role != MEO_ANALYSIS_OCCURRENCE_DECLARATION &&
             occurrence->role != MEO_ANALYSIS_OCCURRENCE_REFERENCE))
            return 0;
        if (occurrence->role == MEO_ANALYSIS_OCCURRENCE_DECLARATION &&
            strcmp(occurrence->path, result->symbols[occurrence->symbol_index].path))
            return 0;
    }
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
    return source_symbols == declarations;
}

int main(void) {
    if (atexit(check_cleanup)) return 90;
    report_attempts = 1;
    const char *valid =
        "module app; class Box { int64 nValue; } "
        "void main() { own Box bOwner = new Box(); bOwner.nValue = 4; }";
    const char *invalid =
        "module app; void main() { missing(); }";
    const char *override =
        "module app; class OverrideBox { int64 answerValue; } "
        "void main() { own OverrideBox bOwner = new OverrideBox(); bOwner.answerValue = 42; }";
    MeoSource good = {"app/main.meo", valid};
    MeoSource bad = {"app/main.meo", invalid};
    MeoSource overridden = {"app/main.meo", override};

    MeoAnalysisService *service = meo_analysis_service_create();
    if (!service) return 1;
    MeoAnalysisSnapshot *snapshot = NULL;
    if (!meo_analysis_service_analyze(service, &good, 1, &snapshot) ||
        !snapshot || !meo_analysis_snapshot_result(snapshot)->success ||
        !valid_occurrences(meo_analysis_snapshot_result(snapshot)) || !clean()) {
        meo_analysis_snapshot_destroy(snapshot);
        meo_analysis_service_destroy(service);
        return 2;
    }
    const MeoAnalysisResult *owned = meo_analysis_snapshot_result(snapshot);
    meo_analysis_service_destroy(service);
    service = NULL;
    if (!owned->success || !valid_occurrences(owned) || !clean()) {
        meo_analysis_snapshot_destroy(snapshot);
        return 3;
    }
    meo_analysis_snapshot_destroy(snapshot);
    snapshot = NULL;
    if (!clean()) return 4;

    service = meo_analysis_service_create();
    if (!service) return 5;
    if (!meo_analysis_service_analyze(service, &bad, 1, &snapshot) ||
        !snapshot || meo_analysis_snapshot_result(snapshot)->success ||
        !meo_analysis_snapshot_result(snapshot)->diagnostic_count) {
        meo_analysis_snapshot_destroy(snapshot);
        meo_analysis_service_destroy(service);
        return 6;
    }
    meo_analysis_snapshot_destroy(snapshot);
    snapshot = NULL;
    if (!meo_analysis_service_override_source(service, "app/main.meo", override) ||
        !meo_analysis_service_analyze(service, &bad, 1, &snapshot) ||
        !snapshot || !meo_analysis_snapshot_result(snapshot)->success ||
        !valid_occurrences(meo_analysis_snapshot_result(snapshot)) || !clean()) {
        meo_analysis_snapshot_destroy(snapshot);
        meo_analysis_service_destroy(service);
        return 7;
    }
    meo_analysis_snapshot_destroy(snapshot);
    snapshot = NULL;
    meo_analysis_service_reset_overrides(service);
    if (!meo_analysis_service_analyze(service, &bad, 1, &snapshot) ||
        !snapshot || meo_analysis_snapshot_result(snapshot)->success) {
        meo_analysis_snapshot_destroy(snapshot);
        meo_analysis_service_destroy(service);
        return 8;
    }
    meo_analysis_snapshot_destroy(snapshot);
    snapshot = NULL;
    meo_analysis_service_destroy(service);
    if (!clean() || live_count || live_bytes || total_allocations != total_frees)
        return 9;
    puts("PASS driver analysis service snapshots and declaration occurrences");
    return 0;
}
