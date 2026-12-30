/* Fail each allocation and interrupt the last filesystem operation. */
#ifndef _WIN32
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#define _XOPEN_SOURCE 700
#else
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
static int budget, live, tracking;
static void *probe_malloc(size_t size) {
    if (budget && !--budget) return NULL;
    void *p = malloc(size);
    if (tracking && p) ++live;
    return p;
}
static void probe_free(void *p) {
    if (tracking && p) --live;
    free(p);
}
#define malloc probe_malloc
#define free probe_free
#include "../../../../driver/common/source_format.c"
#ifdef _WIN32
#define MoveFileExW(a,b,c) 0
#include "../../../../driver/host/windows/package_paths.c"
#define SOURCE L"original.meo"
#else
#define rename(a,b) (-1)
#include "../../../../driver/host/linux/package_linux_paths.c"
#define SOURCE "original.meo"
#endif

#undef malloc
#undef free
#include "../../../../driver/lsp/lsp_presentation.h"

static void check_overlaps(const char *uri) {
    MeoLspDocuments *docs = meo_lsp_documents_create();
    MeoLspDocument *doc = meo_lsp_documents_open(docs, uri, "abc bc", 1);
    assert(doc);
    char *path = (char *)meo_lsp_document_path(doc);
    MeoAnalysisSymbol symbols[] = {
        {.name="abc", .kind="local"}, {.name="bc", .kind="parameter"}
    };
    /* Unsorted duplicate, partial overlap and adjacent non-overlapping use. */
    MeoAnalysisOccurrence spans[] = {
        {.path=path, .begin=4, .end=6, .symbol_index=1},
        {.path=path, .begin=1, .end=3, .symbol_index=1},
        {.path=path, .begin=0, .end=3}, {.path=path, .begin=0, .end=3}
    };
    MeoAnalysisResult result = {.success=1, .symbol_count=2, .symbols=symbols,
                                .occurrence_count=4, .occurrences=spans};
    MeoJson *tokens = meo_lsp_present(&result, doc, 0, 0, 6);
    MeoJson *data = meo_json_member(tokens, "data");
    assert(data && data->u.array.count == 10);
    meo_json_free(tokens);
    meo_lsp_documents_destroy(docs);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    check_overlaps(argv[1]);
    tracking = 1;
    budget = 1;
    assert(!meo_format_source("void main() {}") && !live);
    char *out = meo_format_source("  #directive  \r\nvoid main() {\n\treturn; \n}");
    assert(out && !strcmp(out, "  #directive  \r\nvoid main() {\n    return;\n}"));
    probe_free(out);
    FILE *file = fopen("original.meo", "wb");
    assert(file && fputs("before", file) >= 0 && !fclose(file));
    for (int i = 0; i <= 2; ++i) {
        budget = i;
        assert(!package_replace_source(SOURCE, "before", "after"));
        assert(!live && !budget);
        char *current = package_read_file(SOURCE, NULL);
        assert(current && !strcmp(current, "before"));
        probe_free(current);
        assert(!live);
    }
    puts("PASS formatter allocation and interrupted publication, zero live allocations");
}
