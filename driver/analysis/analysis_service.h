#ifndef MEO_ANALYSIS_SERVICE_H
#define MEO_ANALYSIS_SERVICE_H

#include "analysis_snapshot.h"
#include "analysis_project.h"

typedef struct MeoAnalysisService MeoAnalysisService;

MeoAnalysisService *meo_analysis_service_create(void);
void meo_analysis_service_destroy(MeoAnalysisService *service);
int meo_analysis_service_override_source(MeoAnalysisService *service,
                                         const char *path, const char *text);
void meo_analysis_service_reset_overrides(MeoAnalysisService *service);
int meo_analysis_service_analyze(MeoAnalysisService *service,
                                 const MeoSource *sources, size_t count,
                                 MeoAnalysisSnapshot **snapshot_out);
MeoAnalysisContext *meo_analysis_service_context(MeoAnalysisService *service);
int meo_analysis_service_analyze_project(MeoAnalysisService *service,
                                         MeoAnalysisProject *project,
                                         MeoAnalysisSnapshot **snapshot_out,
                                         char *error, size_t error_capacity);

#endif
