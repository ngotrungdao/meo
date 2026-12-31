#ifndef MEO_LSP_ANALYSIS_H
#define MEO_LSP_ANALYSIS_H

#include "lsp_documents.h"
#include "../analysis/analysis_project.h"
#include "../analysis/analysis_service.h"

typedef struct MeoLspAnalysis MeoLspAnalysis;

MeoLspAnalysis *meo_lsp_analysis_create(void);
void meo_lsp_analysis_destroy(MeoLspAnalysis *analysis);
int meo_lsp_analysis_open_project(MeoLspAnalysis *analysis, const char *root_path,
                                  char *error, size_t error_capacity);
int meo_lsp_analysis_has_project(const MeoLspAnalysis *analysis);
int meo_lsp_analysis_verify_inputs(MeoLspAnalysis *analysis, char *error, size_t error_capacity);
const char *meo_lsp_document_module(MeoLspAnalysis *analysis, const char *path);
void meo_lsp_analysis_reset_overrides(MeoLspAnalysis *analysis);
int meo_lsp_analysis_override(MeoLspAnalysis *analysis, const char *path,
                              const char *text);
int meo_lsp_analysis_sync_overrides(MeoLspAnalysis *analysis,
                                    MeoLspDocuments *documents);
int meo_lsp_analysis_check_project(MeoLspAnalysis *analysis, const char *path,
                                   MeoAnalysisSnapshot **snapshot_out,
                                   char *error, size_t error_capacity);
int meo_lsp_analysis_check_raw(MeoLspAnalysis *analysis,
                               const MeoSource *sources, size_t count,
                               MeoAnalysisSnapshot **snapshot_out,
                               char *error, size_t error_capacity);

int meo_lsp_dependency_roots(MeoLspAnalysis *analysis,
                             int (*visit)(void *, const char *), void *context);
int meo_lsp_visit_modules(MeoLspAnalysis *analysis,
    int (*visit)(void *, const char *), void *context);
int meo_lsp_module_snapshot(MeoLspAnalysis *analysis, const char *module,
                            MeoAnalysisSnapshot **snapshot);
void meo_lsp_cursor(MeoLspAnalysis *analysis, struct MeoCursorQuery *query);
int meo_lsp_same_sources(MeoLspAnalysis *indexed, MeoLspAnalysis *fresh);
#endif
