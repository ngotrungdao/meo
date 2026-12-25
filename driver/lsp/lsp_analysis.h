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
void meo_lsp_analysis_reset_overrides(MeoLspAnalysis *analysis);
int meo_lsp_analysis_override(MeoLspAnalysis *analysis, const char *path,
                              const char *text);
int meo_lsp_analysis_sync_overrides(MeoLspAnalysis *analysis,
                                    MeoLspDocuments *documents);
int meo_lsp_analysis_check_project(MeoLspAnalysis *analysis,
                                   MeoAnalysisSnapshot **snapshot_out,
                                   char *error, size_t error_capacity);
int meo_lsp_analysis_check_raw(MeoLspAnalysis *analysis,
                               const MeoSource *sources, size_t count,
                               MeoAnalysisSnapshot **snapshot_out,
                               char *error, size_t error_capacity);

#endif
