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
int meo_analysis_project_check_inputs(MeoAnalysisProject *project, MeoAnalysisContext *context,
                                      char *error, size_t error_capacity);
const char *meo_analysis_project_root(const MeoAnalysisProject *project);
const char *meo_analysis_application_name(const MeoAnalysisProject *project);
/* The module name is borrowed until project destruction. Caller frees the runner path. */
char *meo_analysis_test_runner_path(const char *source_path);
const char *meo_analysis_next_test(MeoAnalysisProject *project, const char *previous,
                                   const char *selected,
                                   const MeoSource **files, size_t *count);
const char *meo_analysis_document_module(MeoAnalysisProject *project, const char *path);

int meo_analysis_dependency_roots(MeoAnalysisProject *project,
                                  int (*visit)(void *, const char *), void *context);
int meo_analysis_visit_modules(MeoAnalysisProject *project,
    int (*visit)(void *, const char *), void *context);
struct MeoCursorQuery;
void meo_analysis_cursor(MeoAnalysisContext *context, struct MeoCursorQuery *query);
int meo_analysis_same_sources(MeoAnalysisProject *indexed, MeoAnalysisProject *fresh);
#endif
