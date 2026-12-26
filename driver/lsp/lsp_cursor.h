#ifndef MEO_LSP_CURSOR_H
#define MEO_LSP_CURSOR_H
#include "lsp_analysis.h"
#include "lsp_protocol.h"

MeoJson *meo_lsp_range(const char *, size_t, size_t, size_t);
MeoJson *meo_lsp_cursor_result(MeoLspAnalysis *, MeoLspDocuments *,
                               MeoLspDocument *, size_t, int);
#endif
