/* Shared project loader + in-memory override regression for the analysis service. */
#define COMPILER_PROBE
#define MEO_ALLOCATION_PROBE_ENTRY unused_sweep
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "analysis/analysis_project.h"
#include "analysis/analysis_service.h"
#include <stdio.h>
#include <string.h>

/* Count the project, copied source arrays, service and snapshot envelopes
   alongside the compiler arena. Path conversions are owned by host units. */
static void project_free(void *pointer) {
    for (size_t i = 0; i < live_count; ++i) {
        if (live[i] == pointer) { probe_free(pointer); return; }
    }
    free(pointer);
}

#define malloc probe_malloc
#define calloc probe_calloc
#define free project_free
#include "analysis/analysis_project.c"
#include "analysis/analysis_service.c"
#include "analysis/analysis_snapshot.c"
#undef free
#undef calloc
#undef malloc

static int analyze_ok(MeoAnalysisService *service, MeoAnalysisProject *project,
                      int expect_success, const char *label) {
    char error[256] = {0};
    MeoAnalysisSnapshot *snapshot = NULL;
    if (!meo_analysis_service_analyze_project(service, project, &snapshot,
                                              error, sizeof(error))) {
        fprintf(stderr, "%s: no decision: %s\n", label, error);
        return 0;
    }
    const MeoAnalysisResult *result = meo_analysis_snapshot_result(snapshot);
    int good = result->success == expect_success &&
        (!expect_success || result->occurrence_count > 0) &&
        (expect_success || result->diagnostic_count > 0);
    if (!good)
        fprintf(stderr, "%s: unexpected success=%d diagnostics=%zu occurrences=%zu\n",
                label, result->success, result->diagnostic_count,
                result->occurrence_count);
    meo_analysis_snapshot_destroy(snapshot);
    return good;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fputs("expected analysis project path\n", stderr);
        return 90;
    }
    if (atexit(check_cleanup)) return 91;
    char error[256] = {0};
    MeoAnalysisService *service = meo_analysis_service_create();
    MeoAnalysisProject *project =
        meo_analysis_project_open(argv[1], error, sizeof(error));
    if (!service || !project) {
        fprintf(stderr, "project open failed: %s\n", error);
        meo_analysis_project_destroy(project);
        meo_analysis_service_destroy(service);
        return 1;
    }
    for (int repeat = 0; repeat < 12; ++repeat) {
        if (!analyze_ok(service, project, 1, "repeated project")) {
            meo_analysis_project_destroy(project);
            meo_analysis_service_destroy(service);
            return 2;
        }
    }
    char path[512] = {0};
    MeoAnalysisSnapshot *snapshot = NULL;
    if (!meo_analysis_service_analyze_project(service, project, &snapshot,
                                              error, sizeof(error))) {
        meo_analysis_project_destroy(project);
        meo_analysis_service_destroy(service);
        return 3;
    }
    const MeoAnalysisResult *result = meo_analysis_snapshot_result(snapshot);
    for (size_t i = 0; i < result->symbol_count; ++i)
        if (!strcmp(result->symbols[i].kind, "function") &&
            !strcmp(result->symbols[i].name, "main") &&
            result->symbols[i].path[0]) {
            snprintf(path, sizeof(path), "%s", result->symbols[i].path);
            break;
        }
    size_t declarations = 0, references = 0, binding = result->symbol_count;
    for (size_t i = 0; i < result->occurrence_count; ++i) {
        const MeoAnalysisOccurrence *use = &result->occurrences[i];
        if (use->symbol_index >= result->symbol_count) continue;
        const MeoAnalysisSymbol *symbol = &result->symbols[use->symbol_index];
        if (strcmp(symbol->kind, "module_alias") || strcmp(symbol->name, "util")) continue;
        if (binding == result->symbol_count) binding = use->symbol_index;
        if (binding != use->symbol_index || strcmp(path, use->path)) continue;
        declarations += use->role == MEO_ANALYSIS_OCCURRENCE_DECLARATION;
        references += use->role == MEO_ANALYSIS_OCCURRENCE_REFERENCE;
    }
    meo_analysis_snapshot_destroy(snapshot);
    if (!path[0] || declarations != 1 || references != 1 ||
        !meo_analysis_service_override_source(
            service, path, "module analysisprobe;\nvoid main() { missing(); }\n") ||
        !analyze_ok(service, project, 0, "overridden project")) {
        meo_analysis_project_destroy(project);
        meo_analysis_service_destroy(service);
        return 4;
    }
    meo_analysis_service_reset_overrides(service);
    if (!analyze_ok(service, project, 1, "reset project")) {
        meo_analysis_project_destroy(project);
        meo_analysis_service_destroy(service);
        return 5;
    }
    meo_analysis_project_destroy(project);
    meo_analysis_service_destroy(service);
    if (meo_context || !peak_live_bytes || !total_allocations || total_allocations != total_frees) return 6;
    fprintf(stderr, "project allocations %zu frees %zu\n", total_allocations, total_frees);
    puts("PASS analysis project loader shares in-memory overrides");
    return 0;
}
