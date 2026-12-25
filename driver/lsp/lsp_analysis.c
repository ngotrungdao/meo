#include "lsp_analysis.h"
#include <stdio.h>
#include <stdlib.h>

struct MeoLspAnalysis {
    MeoAnalysisService *service;
    MeoAnalysisProject *project;
};

MeoLspAnalysis *meo_lsp_analysis_create(void) {
    MeoLspAnalysis *analysis = calloc(1, sizeof(*analysis));
    if (!analysis) return NULL;
    analysis->service = meo_analysis_service_create();
    if (!analysis->service) {
        free(analysis);
        return NULL;
    }
    return analysis;
}

void meo_lsp_analysis_destroy(MeoLspAnalysis *analysis) {
    if (!analysis) return;
    meo_analysis_project_destroy(analysis->project);
    meo_analysis_service_destroy(analysis->service);
    free(analysis);
}

int meo_lsp_analysis_open_project(MeoLspAnalysis *analysis, const char *root_path,
                                  char *error, size_t error_capacity) {
    if (!analysis) return 0;
    if (analysis->project) {
        meo_analysis_project_destroy(analysis->project);
        analysis->project = NULL;
    }
    if (!root_path || !*root_path)
        return 0;
    analysis->project =
        meo_analysis_project_open(root_path, error, error_capacity);
    return analysis->project != NULL;
}

int meo_lsp_analysis_has_project(const MeoLspAnalysis *analysis) {
    return analysis && analysis->project != NULL;
}

void meo_lsp_analysis_reset_overrides(MeoLspAnalysis *analysis) {
    if (analysis)
        meo_analysis_service_reset_overrides(analysis->service);
}

int meo_lsp_analysis_override(MeoLspAnalysis *analysis, const char *path,
                              const char *text) {
    return analysis && analysis->service &&
        meo_analysis_service_override_source(analysis->service, path, text);
}

int meo_lsp_analysis_sync_overrides(MeoLspAnalysis *analysis,
                                    MeoLspDocuments *documents) {
    if (!analysis) return 0;
    meo_lsp_analysis_reset_overrides(analysis);
    for (MeoLspDocument *document = meo_lsp_documents_first(documents);
         document; document = meo_lsp_document_next(document))
        if (!meo_lsp_analysis_override(
                analysis, meo_lsp_document_path(document),
                meo_lsp_document_text(document)))
            return 0;
    return 1;
}

int meo_lsp_analysis_check_project(MeoLspAnalysis *analysis,
                                   MeoAnalysisSnapshot **snapshot_out,
                                   char *error, size_t error_capacity) {
    if (!analysis || !analysis->project)
        return 0;
    return meo_analysis_service_analyze_project(
        analysis->service, analysis->project, snapshot_out,
        error, error_capacity);
}

int meo_lsp_analysis_check_raw(MeoLspAnalysis *analysis,
                               const MeoSource *sources, size_t count,
                               MeoAnalysisSnapshot **snapshot_out,
                               char *error, size_t error_capacity) {
    if (!analysis) return 0;
    if (snapshot_out) *snapshot_out = NULL;
    MeoAnalysisSnapshot *snapshot = NULL;
    int decided = meo_analysis_service_analyze(
        analysis->service, sources, count, &snapshot);
    if (!decided) {
        if (error && error_capacity)
            snprintf(error, error_capacity, "analysis did not produce a decision");
        return 0;
    }
    if (snapshot_out) *snapshot_out = snapshot;
    else meo_analysis_snapshot_destroy(snapshot);
    return 1;
}
