#include "analysis_service.h"
#include <stdlib.h>

struct MeoAnalysisService {
    MeoAnalysisContext *context;
};

MeoAnalysisService *meo_analysis_service_create(void) {
    MeoAnalysisService *service = calloc(1, sizeof(*service));
    if (!service)
        return NULL;
    service->context = meo_analysis_create();
    if (!service->context) {
        free(service);
        return NULL;
    }
    return service;
}

void meo_analysis_service_destroy(MeoAnalysisService *service) {
    if (!service)
        return;
    meo_analysis_destroy(service->context);
    free(service);
}

int meo_analysis_service_override_source(MeoAnalysisService *service,
                                         const char *path, const char *text) {
    return service ? meo_analysis_override_source(service->context, path, text) : 0;
}

void meo_analysis_service_reset_overrides(MeoAnalysisService *service) {
    if (service)
        meo_analysis_reset(service->context);
}

MeoAnalysisContext *meo_analysis_service_context(MeoAnalysisService *service) {
    return service ? service->context : NULL;
}

int meo_analysis_service_analyze(MeoAnalysisService *service,
                                 const MeoSource *sources, size_t count,
                                 MeoAnalysisSnapshot **snapshot_out) {
    if (!snapshot_out)
        return 0;
    *snapshot_out = NULL;
    if (!service)
        return 0;
    MeoAnalysisResult result = {0};
    int decided = meo_analysis_analyze(service->context, sources, count, &result);
    if (!decided) {
        meo_analysis_result_destroy(&result);
        return 0;
    }
    MeoAnalysisSnapshot *snapshot = meo_analysis_snapshot_adopt(&result);
    if (!snapshot) {
        meo_analysis_result_destroy(&result);
        return 0;
    }
    *snapshot_out = snapshot;
    return 1;
}
