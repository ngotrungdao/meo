#ifndef MEO_ANALYSIS_PROJECT_H
#define MEO_ANALYSIS_PROJECT_H

#include "analysis_snapshot.h"

/* Shared project/source-loading state for meo check and the future LSP.
   The project owns its package graph and loaded source cache for its whole
   lifetime; callers can replace source text in the attached service. */
typedef struct MeoAnalysisProject MeoAnalysisProject;

MeoAnalysisProject *meo_analysis_project_open(const char *root_utf8,
                                              char *error, size_t error_capacity);
void meo_analysis_project_destroy(MeoAnalysisProject *project);
const char *meo_analysis_project_root(const MeoAnalysisProject *project);

#endif
