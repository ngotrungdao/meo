#include "analysis_snapshot.h"
#include <stdlib.h>

struct MeoAnalysisSnapshot {
    MeoAnalysisResult result;
};

MeoAnalysisSnapshot *meo_analysis_snapshot_adopt(MeoAnalysisResult *result) {
    if (!result)
        return NULL;
    MeoAnalysisSnapshot *snapshot = malloc(sizeof(*snapshot));
    if (!snapshot)
        return NULL;
    snapshot->result = *result;
    *result = (MeoAnalysisResult){0};
    return snapshot;
}

const MeoAnalysisResult *meo_analysis_snapshot_result(
    const MeoAnalysisSnapshot *snapshot) {
    return snapshot ? &snapshot->result : NULL;
}

void meo_analysis_snapshot_destroy(MeoAnalysisSnapshot *snapshot) {
    if (!snapshot)
        return;
    meo_analysis_result_destroy(&snapshot->result);
    free(snapshot);
}
