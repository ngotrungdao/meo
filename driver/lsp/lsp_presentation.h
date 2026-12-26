#ifndef MEO_LSP_PRESENTATION_H
#define MEO_LSP_PRESENTATION_H
#include "lsp_analysis.h"
#include "../common/json.h"

MeoJson *meo_lsp_token_options(void);
MeoJson *meo_lsp_present(const MeoAnalysisResult *result, MeoLspDocument *doc,
                         int hints, size_t first, size_t limit);
#endif
