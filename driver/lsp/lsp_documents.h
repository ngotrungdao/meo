#ifndef MEO_LSP_DOCUMENTS_H
#define MEO_LSP_DOCUMENTS_H

#include <stddef.h>

typedef struct MeoLspDocument MeoLspDocument;
typedef struct MeoLspDocuments MeoLspDocuments;

MeoLspDocuments *meo_lsp_documents_create(void);
void meo_lsp_documents_destroy(MeoLspDocuments *documents);
MeoLspDocument *meo_lsp_documents_find_uri(MeoLspDocuments *documents,
                                           const char *uri);
MeoLspDocument *meo_lsp_documents_find_path(MeoLspDocuments *documents,
                                            const char *path);
MeoLspDocument *meo_lsp_documents_open(MeoLspDocuments *documents,
                                       const char *uri, const char *text,
                                       long long version);
MeoLspDocument *meo_lsp_documents_change(MeoLspDocuments *documents,
                                         const char *uri, const char *text,
                                         long long version);
int meo_lsp_documents_replace_text(MeoLspDocuments *documents, const char *uri,
                                   const char *text);
int meo_lsp_documents_close(MeoLspDocuments *documents, const char *uri,
                            long long *last_version);

const char *meo_lsp_document_uri(const MeoLspDocument *document);
const char *meo_lsp_document_path(const MeoLspDocument *document);
const char *meo_lsp_document_text(const MeoLspDocument *document);
size_t meo_lsp_document_length(const MeoLspDocument *document);
long long meo_lsp_document_version(const MeoLspDocument *document);
MeoLspDocument *meo_lsp_documents_first(MeoLspDocuments *documents);
MeoLspDocument *meo_lsp_document_next(MeoLspDocument *document);

char *meo_lsp_path_from_uri(const char *uri);
char *meo_lsp_uri_from_path(const char *path);
int meo_lsp_path_equal(const char *a, const char *b);
void meo_lsp_utf16_position(const char *text, size_t length, size_t byte_offset,
                            long long *line, long long *character);
int meo_lsp_offset_from_position(const char *text, size_t length,
                                 long long line, long long character,
                                 size_t *byte_offset);

#endif
