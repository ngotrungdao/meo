#ifndef MEO_LSP_RENAME_H
#define MEO_LSP_RENAME_H

#include "lsp_analysis.h"
#include "lsp_protocol.h"

enum { INDEX_ROWS = 16384, INDEX_BYTES = 4 * 1024 * 1024, SEARCH_LIMIT = 1024 };

typedef struct {
    const char *path, *target, *kind, *name, *owner;
    size_t begin, end, target_begin, target_end;
    int declaration;
} SearchRow;

/* One allocation per queried revision. No borrowed analysis pointers. */
typedef struct {
    SearchRow rows[INDEX_ROWS];
    char strings[INDEX_BYTES];
    size_t count, used;
    int partial, full;
} WorkspaceIndex;

char *meo_lsp_read_text(MeoLspDocuments *docs, const char *path, size_t *length);
int meo_lsp_same_target(const SearchRow *a, const SearchRow *b);
typedef int (*ValidateRename)(void *, MeoLspAnalysis *, WorkspaceIndex *);
MeoJson *meo_lsp_rename(WorkspaceIndex *index, MeoLspAnalysis *trial,
                        MeoLspDocuments *docs, MeoLspDocument *doc,
                        size_t offset, const char *replacement,
                        ValidateRename validate, void *context, const char **error);
#endif
