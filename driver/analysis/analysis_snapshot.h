#ifndef MEO_ANALYSIS_SNAPSHOT_H
#define MEO_ANALYSIS_SNAPSHOT_H

#include "../../compiler/include/compiler.h"

/*
 * Immutable read-only analysis result owned by the snapshot.
 * A snapshot remains valid after its service is destroyed and must be
 * released with meo_analysis_snapshot_destroy.
 */
typedef struct MeoAnalysisSnapshot MeoAnalysisSnapshot;

MeoAnalysisSnapshot *meo_analysis_snapshot_adopt(MeoAnalysisResult *result);
const MeoAnalysisResult *meo_analysis_snapshot_result(
    const MeoAnalysisSnapshot *snapshot);
void meo_analysis_snapshot_destroy(MeoAnalysisSnapshot *snapshot);

#endif
