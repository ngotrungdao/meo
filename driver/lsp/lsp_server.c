#ifndef _WIN32
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE
#endif
#endif
#include "lsp_server.h"
#include "lsp_protocol.h"
#include "lsp_documents.h"
#include "lsp_analysis.h"
#include "lsp_cursor.h"
#include "lsp_rename.h"
#include "lsp_presentation.h"
#include "../common/source_format.h"
#include "../common/package_build_internal.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

enum { CACHE_LIMIT = 8, QUEUE_LIMIT = 32 };

typedef struct {
    char *key;
    int module;
    MeoAnalysisSnapshot *snapshot;
} CachedAnalysis;

typedef struct {
    MeoJson *message;
    size_t bytes;
} PendingMessage;

typedef struct {
    WorkspaceIndex *index;
    int prepared;
    CachedAnalysis cache[CACHE_LIMIT];
    size_t next_slot;
    PendingMessage pending[QUEUE_LIMIT];
    size_t count, bytes;
    int input_done;

    MeoLspTransport transport;
    MeoLspDocuments *documents;
    MeoLspAnalysis *analysis;
    char *root_path;
    int project_mode;
    int watch_dependencies;
    char project_error[256];
    int initialized;
    int shutdown_requested;
    int exit_requested;
    int exit_code;
} MeoLspServer;

static const char *json_string(const MeoJson *object, const char *key) {
    MeoJson *value = meo_json_member(object, key);
    return value && value->kind == MEO_JSON_STRING ? value->u.text : NULL;
}

static int json_integer(const MeoJson *value, long long *number) {
    if (!value || value->kind != MEO_JSON_NUMBER || !number)
        return 0;
    errno = 0;
    char *end = NULL;
    long long parsed = strtoll(value->u.text, &end, 10);
    if (errno || !end || *end)
        return 0;
    *number = parsed;
    return 1;
}

static int json_integer_member(const MeoJson *object, const char *key,
                               long long *number) {
    return json_integer(meo_json_member(object, key), number);
}

static int put_field(MeoJson *object, const char *key, MeoJson *value) {
    if (value && meo_json_set(object, key, value)) return 1;
    meo_json_free(value);
    return 0;
}

static MeoJson *make_position(const char *text, size_t length, size_t offset) {
    long long line = 0, character = 0;
    meo_lsp_utf16_position(text, length, offset, &line, &character);
    MeoJson *position = meo_json_new_object();
    if (!position)
        return NULL;
    if (!put_field(position, "line", meo_json_new_number_signed(line)) ||
        !put_field(position, "character", meo_json_new_number_signed(character))) {
        meo_json_free(position);
        return NULL;
    }
    return position;
}

MeoJson *meo_lsp_range(const char *text, size_t length, size_t begin,
                           size_t end) {
    if (begin > length) begin = length;
    if (end > length) end = length;
    if (end < begin) end = begin;
    MeoJson *range = meo_json_new_object();
    if (!range)
        return NULL;
    if (!put_field(range, "start", make_position(text, length, begin)) ||
        !put_field(range, "end", make_position(text, length, end))) {
        meo_json_free(range);
        return NULL;
    }
    return range;
}

char *meo_lsp_read_text(MeoLspDocuments *docs, const char *path,
                              size_t *length) {
    MeoLspDocument *document =
        meo_lsp_documents_find_path(docs, path);
    if (document) {
        size_t document_length = meo_lsp_document_length(document);
        char *copy = malloc(document_length + 1);
        if (!copy)
            return NULL;
        memcpy(copy, meo_lsp_document_text(document), document_length);
        copy[document_length] = '\0';
        *length = document_length;
        return copy;
    }
    PackagePath *package_path = package_path_from_utf8(path);
    int file_length = 0;
    char *text = package_path ?
        package_read_file(package_path, &file_length) : NULL;
    free(package_path);
    if (!text)
        return NULL;
    *length = (size_t)file_length;
    return text;
}

static MeoJson *related_location(MeoLspServer *server, const MeoAnalysisSpan *span,
                                 const char *message) {
    if (!span->path[0])
        return NULL;
    size_t text_length = 0;
    char *text = meo_lsp_read_text(server->documents, span->path, &text_length);
    if (!text)
        return NULL;
    MeoJson *location = meo_json_new_object();
    char *uri = NULL;
    MeoLspDocument *open =
        meo_lsp_documents_find_path(server->documents, span->path);
    if (open)
        uri = strdup(meo_lsp_document_uri(open));
    else
        uri = meo_lsp_uri_from_path(span->path);
    MeoJson *related = meo_json_new_object();
    if (!location || !related || !uri) {
        free(uri);
        free(text);
        meo_json_free(location);
        meo_json_free(related);
        return NULL;
    }
    meo_json_set(location, "uri", meo_json_new_string(uri));
    meo_json_set(location, "range",
                 meo_lsp_range(text, text_length, span->begin, span->end));
    meo_json_set(related, "location", location);
    meo_json_set(related, "message", meo_json_new_string(message));
    free(uri);
    free(text);
    return related;
}

static MeoJson *build_diagnostics(MeoLspServer *server,
                                  MeoLspDocument *document,
                                  const MeoAnalysisResult *result) {
    MeoJson *diagnostics = meo_json_new_array();
    if (!diagnostics)
        return NULL;
    const char *text = meo_lsp_document_text(document);
    size_t length = meo_lsp_document_length(document);
    for (size_t i = 0; i < result->diagnostic_count && i < 16; ++i) {
        const MeoAnalysisDiagnostic *source = &result->diagnostics[i];
        MeoLspDocument *owner = meo_lsp_documents_find_path(
            server->documents, source->primary.path);
        if (owner && owner != document)
            continue;
        /* A failure in a closed import or a project-level error must remain
           visible without applying foreign byte offsets to this buffer. */
        MeoJson *diagnostic = meo_json_new_object();
        if (!diagnostic) {
            meo_json_free(diagnostics);
            return NULL;
        }
        meo_json_set(diagnostic, "range",
                     meo_lsp_range(text, length, owner ? source->primary.begin : 0,
                                owner ? source->primary.end : 0));
        meo_json_set(diagnostic, "severity", meo_json_new_number_signed(1));
        meo_json_set(diagnostic, "code",
                     meo_json_new_number_unsigned(source->id));
        meo_json_set(diagnostic, "source", meo_json_new_string("meo"));
        meo_json_set(diagnostic, "message", meo_json_new_string(source->message));
        MeoJson *related = meo_json_new_array();
        if (related) {
            if (!owner) {
                MeoJson *primary = related_location(server, &source->primary, "reported here");
                if (primary && !meo_json_append(related, primary))
                    meo_json_free(primary);
            }
            MeoJson *declaration = related_location(
                server, &source->declaration, "declaration");
            if (declaration && !meo_json_append(related, declaration))
                meo_json_free(declaration);
            MeoJson *origin = related_location(server, &source->origin, "origin");
            if (origin && !meo_json_append(related, origin))
                meo_json_free(origin);
            if (related->u.array.count)
                meo_json_set(diagnostic, "relatedInformation", related);
            else
                meo_json_free(related);
        }
        if (!meo_json_append(diagnostics, diagnostic)) {
            meo_json_free(diagnostic);
            meo_json_free(diagnostics);
            return NULL;
        }
    }
    if (result->diagnostics_truncated) {
        MeoJson *warning = meo_json_new_object();
        if (warning) {
            meo_json_set(warning, "range",
                         meo_lsp_range(text, length, 0, 0));
            meo_json_set(warning, "severity", meo_json_new_number_signed(2));
            meo_json_set(warning, "source", meo_json_new_string("meo"));
            meo_json_set(warning, "message", meo_json_new_string(
                "Meo analysis truncated the diagnostic list after 16 entries."));
            if (!meo_json_append(diagnostics, warning))
                meo_json_free(warning);
        }
    }
    return diagnostics;
}

static int send_publish(MeoLspServer *server, const char *uri, long long version,
                        MeoJson *diagnostics) {
    MeoJson *params = meo_json_new_object();
    if (!params) {
        meo_json_free(diagnostics);
        return 0;
    }
    meo_json_set(params, "uri", meo_json_new_string(uri));
    meo_json_set(params, "version", meo_json_new_number_signed(version));
    meo_json_set(params, "diagnostics",
                 diagnostics ? diagnostics : meo_json_new_array());
    MeoJson *message = meo_lsp_rpc_notification(
        "textDocument/publishDiagnostics", params);
    int ok = message && meo_lsp_send(&server->transport, message);
    meo_json_free(message);
    return ok;
}

static void publish_empty(MeoLspServer *server, const char *uri,
                          long long version) {
    send_publish(server, uri, version, meo_json_new_array());
}

static void fill_queue(MeoLspServer *server, int wait);

#ifdef MEO_LSP_TEST
/* Deterministic in-flight tests without sleeps or concurrent compiler calls. */
static void checkpoint(MeoLspServer *server, const char *stage) {
    if (!getenv("MEO_LSP_CHECKPOINTS")) return;
    MeoJson *message = meo_lsp_rpc_notification(stage, meo_json_new_object());
    if (message) meo_lsp_send(&server->transport, message);
    meo_json_free(message);
    fill_queue(server, 1);
}
#endif

static int build_snapshot(MeoLspServer *server,
                                     MeoLspDocument *document,
                                     MeoAnalysisSnapshot **snapshot_out,
                                     char *error, size_t error_capacity) {
    if (!server || !document || !snapshot_out)
        return 0;
    *snapshot_out = NULL;
    if (server->project_error[0]) {
        snprintf(error, error_capacity, "%s", server->project_error);
        return 0;
    }
    if (!meo_lsp_analysis_sync_overrides(server->analysis, server->documents)) {
        if (error && error_capacity)
            snprintf(error, error_capacity, "cannot install document overrides");
        return 0;
    }
#ifdef MEO_LSP_TEST
    checkpoint(server, "test/analysis");
#endif
    if (getenv("MEO_LSP_TRACE_ANALYSIS"))
        fputs("meo lsp: analysis call\n", stderr);
    if (meo_lsp_analysis_has_project(server->analysis))
        return meo_lsp_analysis_check_project(
            server->analysis, meo_lsp_document_path(document), snapshot_out, error, error_capacity);
    MeoSource source = {meo_lsp_document_path(document),
                        meo_lsp_document_text(document)};
    return meo_lsp_analysis_check_raw(
        server->analysis, &source, 1, snapshot_out, error, error_capacity);
}

static int append_root(void *roots, const char *path) {
    MeoJson *value = meo_json_new_string(path);
    if (value && meo_json_append(roots, value))
        return 1;
    meo_json_free(value);
    return 0;
}

static void refresh_project(MeoLspServer *server) {
    if (!server->root_path)
        return;
    if (!server->project_mode) {
        PackagePath *root = package_path_from_utf8(server->root_path);
        PackagePath *file = root ? package_join_utf8(root, "meo.toml") : NULL;
        PackagePath *manifest = file ? package_canonical(file, 0) : NULL;
        free(file);
        free(root);
        if (!manifest)
            return;
        free(manifest);
        server->project_mode = 1;
    }
    char error[160] = {0};
    if (meo_lsp_analysis_open_project(server->analysis, server->root_path,
                                      error, sizeof(error))) {
        server->project_error[0] = 0;
        if (server->initialized && server->watch_dependencies) {
            MeoJson *roots = meo_json_new_array();
            if (!roots || !meo_lsp_dependency_roots(server->analysis, append_root, roots)) {
                meo_json_free(roots);
                return;
            }
            MeoJson *event = meo_lsp_rpc_notification("meo/dependencyRoots", roots);
            if (event)
                meo_lsp_send(&server->transport, event);
            meo_json_free(event);
        }
    } else {
        snprintf(server->project_error, sizeof(server->project_error),
                 "Cannot refresh meo.toml or dependencies: %s", error);
    }
}

/* Each server owns one root. Clearing every slot advances its project
   revision. Dispatch never reenters, so readers finish before eviction. */
static void release_entry(CachedAnalysis *entry) {
    free(entry->key);
    meo_analysis_snapshot_destroy(entry->snapshot);
    *entry = (CachedAnalysis){0};
}

static void invalidate(MeoLspServer *server) {
    if (server->prepared) server->prepared = -1;
    free(server->index);
    server->index = NULL;
    for (size_t i = 0; i < CACHE_LIMIT; ++i)
        release_entry(&server->cache[i]);
    server->next_slot = 0;
}

static int verify_current_inputs(MeoLspServer *server, char *error, size_t capacity) {
    if (!meo_lsp_analysis_has_project(server->analysis)) return 1;
    if (*server->project_error) {
        snprintf(error, capacity, "%s", server->project_error);
        return 0;
    }
    if (!meo_lsp_analysis_sync_overrides(server->analysis, server->documents) ||
        !meo_lsp_analysis_verify_inputs(server->analysis, error, capacity)) {
        invalidate(server);
        return 0;
    }
    return 1;
}

static int analyze_document_snapshot(MeoLspServer *server, MeoLspDocument *doc,
                                     MeoAnalysisSnapshot **out, char *error, size_t capacity) {
    if (!verify_current_inputs(server, error, capacity)) return 0;
    const char *module = meo_lsp_document_module(server->analysis, meo_lsp_document_path(doc));
    const char *key = module ? module : meo_lsp_document_uri(doc);
    for (size_t i = 0; i < CACHE_LIMIT; ++i) {
        CachedAnalysis *entry = &server->cache[i];
        if (entry->module == !!module && entry->key && !strcmp(entry->key, key)) {
            *out = entry->snapshot;
            return 1;
        }
    }
    if (!build_snapshot(server, doc, out, error, capacity))
        return 0;
    char *copy = NULL;
#ifdef MEO_LSP_TEST
    if (!getenv("MEO_LSP_FAIL_KEY"))
#endif
        copy = malloc(strlen(key) + 1);
    if (!copy) {
        meo_analysis_snapshot_destroy(*out);
        *out = NULL;
        snprintf(error, capacity, "out of memory caching analysis");
        return 0;
    }
    strcpy(copy, key);
    CachedAnalysis *slot = &server->cache[server->next_slot++ % CACHE_LIMIT];
    release_entry(slot);
    *slot = (CachedAnalysis){copy, !!module, *out};
    return 1;
}

static int superseded(MeoLspServer *server, const MeoJson *id) {
    fill_queue(server, 0);
    for (size_t i = 0; i < server->count; ++i) {
        MeoJson *msg = server->pending[i].message;
        const char *method = json_string(msg, "method");
        MeoJson *params = meo_json_member(msg, "params");
        if (!method || meo_json_member(msg, "id"))
            continue;
        if (!strcmp(method, "$/cancelRequest")) {
            MeoJson *target = meo_json_member(params, "id");
            if (id && target && target->kind == id->kind &&
                (id->kind == MEO_JSON_STRING || id->kind == MEO_JSON_NUMBER) &&
                !strcmp(id->u.text, target->u.text))
                return -32800;
        }
        if (!strcmp(method, "workspace/didChangeWatchedFiles") ||
            !strcmp(method, "textDocument/didSave"))
            return -32801;
        MeoJson *td = meo_json_member(params, "textDocument");
        const char *uri = json_string(td, "uri");
        if (!uri) continue;
        MeoLspDocument *doc = meo_lsp_documents_find_uri(server->documents, uri);
        long long version;
        if ((doc && !strcmp(method, "textDocument/didClose")) ||
            (!strcmp(method, "textDocument/didOpen") && !doc) ||
            (doc && !strcmp(method, "textDocument/didChange") &&
             json_integer_member(td, "version", &version) &&
             version > meo_lsp_document_version(doc)))
            return -32801;
    }
    return 0;
}

static void analyze_and_publish(MeoLspServer *server, MeoLspDocument *document) {
    if (!server || !document)
        return;
    const char *uri = meo_lsp_document_uri(document);
    long long version = meo_lsp_document_version(document);
    MeoAnalysisSnapshot *snapshot = NULL;
    char error[256] = {0};
    int decided = analyze_document_snapshot(
        server, document, &snapshot, error, sizeof(error));
    MeoAnalysisResult failure = {0};
    if (!decided) {
        fprintf(stderr, "meo lsp: analysis failed: %s\n", error);
        failure.diagnostic_count = 1;
        MeoAnalysisDiagnostic *d = &failure.diagnostics[0];
        d->declaration.path = d->origin.path = "";
        snprintf(d->message, sizeof(d->message), "Analysis unavailable: %s", error);
    }
    MeoLspDocument *current = meo_lsp_documents_find_uri(server->documents, uri);
    if (superseded(server, NULL) || !current || current != document ||
        meo_lsp_document_version(current) != version) {
        return;
    }
    const MeoAnalysisResult *result = decided ? meo_analysis_snapshot_result(snapshot) : &failure;
    const char *module = meo_lsp_document_module(server->analysis, meo_lsp_document_path(document));
    int published = 1;
    for (MeoLspDocument *open = meo_lsp_documents_first(server->documents);
         open; open = meo_lsp_document_next(open)) {
        if (open != document && (!module ||
            meo_lsp_document_module(server->analysis, meo_lsp_document_path(open)) != module))
            continue;
        if (!decided)
            failure.diagnostics[0].primary.path = (char *)meo_lsp_document_path(open);
        MeoJson *diagnostics = build_diagnostics(server, open, result);
        if (!diagnostics || !send_publish(server,
                meo_lsp_document_uri(open), meo_lsp_document_version(open), diagnostics)) {
            published = 0;
            break;
        }
    }
    if (!published)
        fputs("meo lsp: cannot publish diagnostics\n", stderr);
}

/* Analyze each open module once per update. Module names are interned
   by the current package graph and are never held across refreshes. */
static void publish_workspace(MeoLspServer *server, int reload) {
    invalidate(server);
    if (reload)
        refresh_project(server);
    MeoLspDocument *first = meo_lsp_documents_first(server->documents);
    if (!first)
        meo_lsp_analysis_reset_overrides(server->analysis);
    if (superseded(server, NULL)) return;
    for (MeoLspDocument *doc = first; doc; doc = meo_lsp_document_next(doc)) {
        const char *module = meo_lsp_document_module(server->analysis, meo_lsp_document_path(doc));
        MeoLspDocument *prior = first;
        for (; prior != doc; prior = meo_lsp_document_next(prior))
            if (module &&
                meo_lsp_document_module(server->analysis, meo_lsp_document_path(prior)) == module)
                break;
        if (prior == doc)
            analyze_and_publish(server, doc);
    }
}

static int send_response(MeoLspServer *server, const MeoJson *id,
                         MeoJson *result) {
    MeoJson *response = meo_lsp_rpc_response(id, result);
    int ok = response && meo_lsp_send(&server->transport, response);
    meo_json_free(response);
    return ok;
}

static int send_error(MeoLspServer *server, const MeoJson *id, int code,
                      const char *message) {
    MeoJson *response = meo_lsp_rpc_error(id, code, message);
    int ok = response && meo_lsp_send(&server->transport, response);
    meo_json_free(response);
    return ok;
}

static int navigation_response(MeoLspServer *server, const MeoJson *id, MeoJson *result) {
#ifdef MEO_LSP_TEST
    if (result) checkpoint(server, "test/navigation");
#endif
    int code = superseded(server, id);
    if (!code)
        return send_response(server, id, result);
    meo_json_free(result);
    return send_error(server, id, code, code == -32800 ? "Request cancelled" : "Content modified");
}

static char *path_from_root(const MeoJson *params) {
    const char *uri = json_string(params, "rootUri");
    if (uri && *uri)
        return meo_lsp_path_from_uri(uri);
    const char *root_path = json_string(params, "rootPath");
    if (root_path && *root_path) {
        size_t length = strlen(root_path) + 1;
        char *copy = malloc(length);
        if (copy) memcpy(copy, root_path, length);
        return copy;
    }
    MeoJson *folders = meo_json_member(params, "workspaceFolders");
    if (folders && folders->kind == MEO_JSON_ARRAY) {
        for (size_t i = 0; i < folders->u.array.count; ++i) {
            const char *folder_uri = json_string(folders->u.array.items[i], "uri");
            if (folder_uri && *folder_uri)
                return meo_lsp_path_from_uri(folder_uri);
        }
    }
    return NULL;
}

static const MeoAnalysisOccurrence *occurrence_at(
    const MeoAnalysisResult *result, const char *path, size_t offset) {
    const MeoAnalysisOccurrence *fallback = NULL;
    for (size_t i = 0; i < result->occurrence_count; ++i) {
        const MeoAnalysisOccurrence *occurrence = &result->occurrences[i];
        if (!meo_lsp_path_equal(occurrence->path, path))
            continue;
        if (offset >= occurrence->begin && offset < occurrence->end)
            return occurrence;
        if (offset == occurrence->end && !fallback)
            fallback = occurrence;
    }
    return fallback;
}

static MeoJson *location_for_symbol(MeoLspServer *server,
                                    const MeoAnalysisSymbol *symbol) {
    if (!symbol || !symbol->path[0])
        return NULL;
    size_t text_length = 0;
    char *text = meo_lsp_read_text(server->documents, symbol->path, &text_length);
    if (!text)
        return NULL;
    MeoLspDocument *open =
        meo_lsp_documents_find_path(server->documents, symbol->path);
    char *uri = open ? strdup(meo_lsp_document_uri(open)) :
        meo_lsp_uri_from_path(symbol->path);
    MeoJson *location = meo_json_new_object();
    if (!location || !uri) {
        free(uri);
        free(text);
        meo_json_free(location);
        return NULL;
    }
    meo_json_set(location, "uri", meo_json_new_string(uri));
    meo_json_set(location, "range",
                 meo_lsp_range(text, text_length, symbol->begin, symbol->end));
    free(uri);
    free(text);
    return location;
}

static int navigation_position(MeoLspServer *server, const MeoJson *params,
                               MeoLspDocument **document_out,
                               size_t *offset_out) {
    MeoJson *text_document = meo_json_member(params, "textDocument");
    const char *uri = json_string(text_document, "uri");
    MeoJson *position = meo_json_member(params, "position");
    long long line = 0, character = 0;
    if (!uri || !json_integer_member(position, "line", &line) ||
        !json_integer_member(position, "character", &character))
        return 0;
    MeoLspDocument *document = meo_lsp_documents_find_uri(server->documents, uri);
    if (!document ||
        !meo_lsp_offset_from_position(meo_lsp_document_text(document),
                                      meo_lsp_document_length(document),
                                      line, character, offset_out))
        return 0;
    *document_out = document;
    return 1;
}

static int handle_definition(MeoLspServer *server, const MeoJson *id,
                             const MeoJson *params) {
    MeoLspDocument *document = NULL;
    size_t offset = 0;
    if (!navigation_position(server, params, &document, &offset))
        return send_error(server, id, -32602, "invalid document position");
    MeoAnalysisSnapshot *snapshot = NULL;
    char error[256] = {0};
    if (!analyze_document_snapshot(server, document, &snapshot,
                                   error, sizeof(error))) {
        fprintf(stderr, "meo lsp: definition analysis failed: %s\n", error);
        return send_error(server, id, -32603, "analysis unavailable");
    }
    const MeoAnalysisResult *result = meo_analysis_snapshot_result(snapshot);
    const MeoAnalysisOccurrence *occurrence =
        occurrence_at(result, meo_lsp_document_path(document), offset);
    MeoJson *location = NULL;
    if (occurrence && occurrence->symbol_index < result->symbol_count)
        location = location_for_symbol(
            server, &result->symbols[occurrence->symbol_index]);
    return navigation_response(server, id, location ? location : meo_json_new_null());
}

static int handle_hover(MeoLspServer *server, const MeoJson *id,
                        const MeoJson *params) {
    MeoLspDocument *document = NULL;
    size_t offset = 0;
    if (!navigation_position(server, params, &document, &offset))
        return send_error(server, id, -32602, "invalid document position");
    MeoAnalysisSnapshot *snapshot = NULL;
    char error[256] = {0};
    if (!analyze_document_snapshot(server, document, &snapshot,
                                   error, sizeof(error))) {
        fprintf(stderr, "meo lsp: hover analysis failed: %s\n", error);
        return send_error(server, id, -32603, "analysis unavailable");
    }
    const MeoAnalysisResult *result = meo_analysis_snapshot_result(snapshot);
    const MeoAnalysisOccurrence *occurrence =
        occurrence_at(result, meo_lsp_document_path(document), offset);
    MeoJson *response = NULL;
    if (occurrence && occurrence->symbol_index < result->symbol_count) {
        const MeoAnalysisSymbol *symbol =
            &result->symbols[occurrence->symbol_index];
        const char *type = occurrence->resolved_type &&
            occurrence->resolved_type[0] ? occurrence->resolved_type : symbol->type;
        size_t target_length = 0;
        char *target_text = meo_lsp_read_text(server->documents, symbol->path, &target_length);
        long long line = 0, character = 0;
        if (target_text)
            meo_lsp_utf16_position(target_text, target_length, symbol->begin,
                                   &line, &character);
        char markdown[2048];
        if (!type) type = "";
        const char *value = !strcmp(symbol->kind, "constant") ? strstr(type, " = ") : NULL;
        int length = snprintf(markdown, sizeof(markdown),
                              "```meo\n%.*s %s%s\n```\n\nkind: %s\n",
                              value ? (int)(value - type) : -1, type,
                              symbol->name, value ? value : "", symbol->kind);
        if (length < 0) length = 0;
        size_t used = (size_t)length < sizeof(markdown) ? (size_t)length : sizeof(markdown) - 1;
        if (symbol->owner[0]) {
            int added = snprintf(markdown + used, sizeof(markdown) - used,
                                 "owner: %s\n", symbol->owner);
            if (added > 0)
                used += (size_t)added < sizeof(markdown) - used ?
                    (size_t)added : sizeof(markdown) - used - 1;
        }
        snprintf(markdown + used, sizeof(markdown) - used,
                 "declaration: %s:%lld:%lld\n", symbol->path,
                 line + 1, character + 1);
        MeoJson *contents = meo_json_new_object();
        MeoJson *hover = meo_json_new_object();
        if (contents && hover) {
            meo_json_set(contents, "kind", meo_json_new_string("markdown"));
            meo_json_set(contents, "value", meo_json_new_string(markdown));
            meo_json_set(hover, "contents", contents);
            meo_json_set(hover, "range",
                         meo_lsp_range(meo_lsp_document_text(document),
                                    meo_lsp_document_length(document),
                                    occurrence->begin, occurrence->end));
            response = hover;
            hover = NULL;
        }
        meo_json_free(hover);
        if (!response)
            meo_json_free(contents);
        free(target_text);
    }
    return navigation_response(server, id, response ? response : meo_json_new_null());
}

static long long symbol_kind_number(const char *kind) {
    if (!strcmp(kind, "module_alias")) return 2;
    if (!strcmp(kind, "constant")) return 14;
    if (!strcmp(kind, "function") || !strcmp(kind, "alias") || !strcmp(kind, "task") ||
        !strcmp(kind, "isolate") || !strcmp(kind, "external"))
        return 12;
    if (!strcmp(kind, "method")) return 6;
    if (!strcmp(kind, "class") || !strcmp(kind, "exception")) return 5;
    if (!strcmp(kind, "interface")) return 11;
    if (!strcmp(kind, "struct") || !strcmp(kind, "record")) return 23;
    if (!strcmp(kind, "enum") || !strcmp(kind, "flags")) return 10;
    if (!strcmp(kind, "field")) return 8;
    if (!strcmp(kind, "enum_member")) return 22;
    if (!strcmp(kind, "loop_label") || !strcmp(kind, "local") || !strcmp(kind, "parameter")) return 13;
    return 13;
}

typedef struct {
    MeoLspServer *server;
    const MeoJson *id;
    WorkspaceIndex *index;
    MeoLspAnalysis *trial;
} IndexBuild;

static const char *index_string(WorkspaceIndex *index, const char *value) {
    size_t n = strlen(value) + 1;
    if (n > INDEX_BYTES - index->used) {
        index->full = 1;
        return NULL;
    }
    char *dest = index->strings + index->used;
    index->used += n;
    return memcpy(dest, value, n);
}

static void index_snapshot(IndexBuild *build, const char *module,
                           const MeoAnalysisSnapshot *snapshot) {
    WorkspaceIndex *index = build->index;
    const MeoAnalysisResult *result = meo_analysis_snapshot_result(snapshot);
    if (!result->success || result->occurrences_truncated) index->partial = 1;
    const char *last = NULL;
    int belongs = 1;
    for (size_t i = 0; i < result->occurrence_count; ++i) {
        const MeoAnalysisOccurrence *o = &result->occurrences[i];
        if (module && (!last || strcmp(last, o->path))) {
            last = o->path;
            const char *owner = meo_lsp_document_module(build->server->analysis, last);
            belongs = owner && !strcmp(owner, module);
        }
        if (!belongs || o->symbol_index >= result->symbol_count || o->begin >= o->end)
            continue;
        const MeoAnalysisSymbol *s = &result->symbols[o->symbol_index];
        if (!*s->path || s->begin >= s->end) continue;
        if (index->count == INDEX_ROWS) {
            index->full = 1;
            break;
        }
        SearchRow *row = &index->rows[index->count];
        row->path = index_string(index, o->path);
        row->target = index_string(index, s->path);
        row->kind = index_string(index, s->kind);
        row->name = index_string(index, s->name);
        row->owner = index_string(index, s->owner);
        if (index->full) break;
        row->begin = o->begin;
        row->end = o->end;
        row->target_begin = s->begin;
        row->target_end = s->end;
        row->declaration = o->role == MEO_ANALYSIS_OCCURRENCE_DECLARATION;
        ++index->count;
    }
}

static int index_module(void *context, const char *module) {
    IndexBuild *build = context;
    MeoLspServer *server = build->server;
    if (superseded(server, build->id)) return 0;
    for (size_t i = 0; !build->trial && i < CACHE_LIMIT; ++i) {
        CachedAnalysis *entry = &server->cache[i];
        if (entry->module && !strcmp(entry->key, module)) {
            index_snapshot(build, module, entry->snapshot);
            return !build->index->full;
        }
    }
    MeoAnalysisSnapshot *snapshot = NULL;
    if (meo_lsp_module_snapshot(build->trial ? build->trial : server->analysis, module, &snapshot))
        index_snapshot(build, module, snapshot);
    else
        build->index->partial = 1;
    meo_analysis_snapshot_destroy(snapshot);
    return !build->index->full;
}

static int row_order(const void *left, const void *right) {
    const SearchRow *a = left, *b = right;
    int path = strcmp(a->path, b->path);
    if (path) return path;
    if (a->begin != b->begin) return a->begin < b->begin ? -1 : 1;
    if (a->end != b->end) return a->end < b->end ? -1 : 1;
    return b->declaration - a->declaration;
}

static int ensure_index(MeoLspServer *server, const MeoJson *id) {
    char input_error[512] = {0};
    if (!verify_current_inputs(server, input_error, sizeof(input_error))) return 0;
    if (server->index) return 1;
    if (*server->project_error ||
        !meo_lsp_analysis_sync_overrides(server->analysis, server->documents)) return 0;
    WorkspaceIndex *index = calloc(1, sizeof(*index));
    if (!index) return 0;
    IndexBuild build = {server, id, index, NULL};
    if (meo_lsp_analysis_has_project(server->analysis)) {
        meo_lsp_visit_modules(server->analysis, index_module, &build);
    } else {
        for (MeoLspDocument *doc = meo_lsp_documents_first(server->documents);
             doc && !index->full; doc = meo_lsp_document_next(doc)) {
            if (superseded(server, id)) break;
            char error[256] = {0};
            MeoAnalysisSnapshot *snapshot = NULL;
            if (analyze_document_snapshot(server, doc, &snapshot, error, sizeof(error)))
                index_snapshot(&build, NULL, snapshot);
            else index->partial = 1;
        }
    }
    if (superseded(server, id)) {
        free(index);
        return 0;
    }
#ifdef MEO_LSP_TEST
    if (getenv("MEO_LSP_TRUNCATE_INDEX")) index->full = 1;
#endif
    qsort(index->rows, index->count, sizeof(SearchRow), row_order);
    server->index = index;
    return 1;
}

int meo_lsp_same_target(const SearchRow *a, const SearchRow *b) {
    return a->target_begin == b->target_begin && a->target_end == b->target_end &&
        !strcmp(a->kind, b->kind) && !strcmp(a->name, b->name) &&
        meo_lsp_path_equal(a->target, b->target);
}

static MeoJson *search_item(const SearchRow *row, const char *uri,
                            const char *text, size_t length, int workspace, int highlight) {
    MeoJson *location = meo_json_new_object();
    if (!location || !put_field(location, "range", meo_lsp_range(text, length, row->begin, row->end)) ||
        (!highlight && !put_field(location, "uri", meo_json_new_string(uri)))) {
        meo_json_free(location);
        return NULL;
    }
    if (!workspace) return location;
    MeoJson *item = meo_json_new_object();
    if (!put_field(item, "location", location) ||
        !put_field(item, "name", meo_json_new_string(row->name)) ||
        !put_field(item, "kind", meo_json_new_number_signed(symbol_kind_number(row->kind))) ||
        (*row->owner && !put_field(item, "containerName", meo_json_new_string(row->owner)))) {
        meo_json_free(item);
        return NULL;
    }
    return item;
}

static int validate_rename(void *context, MeoLspAnalysis *trial, WorkspaceIndex *after) {
    IndexBuild *build = context;
    build->index = after;
    build->trial = trial;
    if (!meo_lsp_visit_modules(trial, index_module, build) || after->full || after->partial)
        return 0;
    qsort(after->rows, after->count, sizeof(SearchRow), row_order);
    return !superseded(build->server, build->id);
}

static MeoLspAnalysis *rename_project(MeoLspServer *server) {
    char error[256] = {0};
    MeoLspAnalysis *fresh = meo_lsp_analysis_create();
    if (fresh && meo_lsp_analysis_open_project(fresh, server->root_path, error, sizeof(error)) &&
        meo_lsp_same_sources(server->analysis, fresh)) return fresh;
    meo_lsp_analysis_destroy(fresh);
    return NULL;
}

static int handle_rename(MeoLspServer *server, const MeoJson *id, const MeoJson *params,
                         int prepare) {
    MeoLspDocument *doc = NULL;
    size_t offset = 0;
    const char *name = prepare ? NULL : json_string(params, "newName");
    if ((!prepare && !name) || !navigation_position(server, params, &doc, &offset))
        return send_error(server, id, -32602, "Invalid rename request.");
    int stale = server->prepared < 0;
    server->prepared = 0;
    if (!prepare && stale)
        return send_error(server, id, -32801, "Project changed since prepareRename. Retry rename.");
    if (superseded(server, id)) return navigation_response(server, id, NULL);
    if (!meo_lsp_analysis_has_project(server->analysis) || !server->root_path)
        return send_error(server, id, -32803, "Rename requires an indexed Meo project.");
    if (!ensure_index(server, id) || server->index->partial || server->index->full) {
        if (superseded(server, id)) return navigation_response(server, id, NULL);
        return send_error(server, id, -32803, "Rename requires complete, error-free project analysis.");
    }
    MeoLspAnalysis *trial = rename_project(server);
    if (!trial) return send_error(server, id, -32801, "Project sources changed or cannot be read.");
    IndexBuild build = {server, id, NULL, trial};
    const char *error = "Cannot install unsaved documents for rename.";
    MeoJson *result = NULL;
    if (meo_lsp_analysis_sync_overrides(trial, server->documents))
        result = meo_lsp_rename(server->index, trial, server->documents, doc, offset,
                                name, validate_rename, &build, &error);
    meo_lsp_analysis_destroy(trial);
    if (superseded(server, id)) return navigation_response(server, id, result);
    if (!result) return send_error(server, id, -32803, error);
    MeoLspAnalysis *current = rename_project(server);
    if (!current) {
        meo_json_free(result);
        return send_error(server, id, -32801, "Project sources changed during rename.");
    }
    meo_lsp_analysis_destroy(current);
    server->prepared = prepare;
    return navigation_response(server, id, result);
}

static int byte_position(MeoLspDocument *doc, const MeoJson *position, size_t *offset) {
    long long line, column;
    return json_integer_member(position, "line", &line) &&
        json_integer_member(position, "character", &column) &&
        meo_lsp_offset_from_position(meo_lsp_document_text(doc), meo_lsp_document_length(doc),
                                     line, column, offset);
}

static int byte_range(MeoLspDocument *doc, const MeoJson *range, size_t *begin, size_t *end) {
    return byte_position(doc, meo_json_member(range, "start"), begin) &&
           byte_position(doc, meo_json_member(range, "end"), end) && *begin <= *end;
}

static int edit_text(MeoJson *edits, MeoLspDocument *doc, size_t begin, size_t end,
                     const char *replacement) {
    MeoJson *edit = meo_json_new_object();
    if (!meo_json_append(edits, edit)) { meo_json_free(edit); return 0; }
    return put_field(edit, "range", meo_lsp_range(meo_lsp_document_text(doc),
                     meo_lsp_document_length(doc), begin, end)) &&
           put_field(edit, "newText", meo_json_new_string(replacement));
}

/* Each trial is isolated from the cached analysis, including all open buffers. */
static int check_edit(MeoLspServer *server, MeoLspDocument *doc, const char *text) {
    MeoLspAnalysis *trial = meo_lsp_analysis_create();
    MeoAnalysisSnapshot *snapshot = NULL;
    char error[256] = {0};
    const char *path = meo_lsp_document_path(doc);
    MeoSource source = {path, text};
    int ok = 0;
    if (!trial) return -1;
    if (meo_lsp_analysis_has_project(server->analysis)) {
        ok = meo_lsp_analysis_open_project(trial, server->root_path, error, sizeof(error)) &&
             meo_lsp_document_module(trial, path) &&
             meo_lsp_analysis_sync_overrides(trial, server->documents) &&
             meo_lsp_analysis_override(trial, path, text) &&
             meo_lsp_analysis_check_project(trial, path, &snapshot, error, sizeof(error));
    } else {
        ok = meo_lsp_analysis_check_raw(trial, &source, 1, &snapshot, error, sizeof(error));
    }
    const MeoAnalysisResult *result = ok && snapshot ? meo_analysis_snapshot_result(snapshot) : NULL;
    int accepted = result ? result->success : -1;
    meo_analysis_snapshot_destroy(snapshot);
    meo_lsp_analysis_destroy(trial);
    return accepted;
}

typedef struct {
    MeoLspServer *server;
    MeoLspDocument *doc;
    const MeoJson *id;
    const char *module;
    size_t offset;
    unsigned tried, matches;
    char name[128], insertion[512];
} ImportSearch;

static int try_import(void *context, const char *module) {
    ImportSearch *search = context;
    if (!strcmp(module, search->module)) return 1;
    if (++search->tried > 32 || superseded(search->server, search->id)) return 0;
    const char *text = meo_lsp_document_text(search->doc);
    size_t length = meo_lsp_document_length(search->doc);
    char line[512];
    int n = snprintf(line, sizeof(line), "import %s { %s };%s", module, search->name,
                     search->offset > 1 && text[search->offset-2] == '\r' ? "\r\n" : "\n");
    if (n < 0 || (size_t)n >= sizeof(line)) return 0;
    char *candidate = malloc(length+(size_t)n+1);
    if (!candidate) return 0;
    memcpy(candidate, text, search->offset);
    memcpy(candidate+search->offset, line, (size_t)n);
    memcpy(candidate+search->offset+n, text+search->offset, length-search->offset+1);
    int ok = check_edit(search->server, search->doc, candidate);
    free(candidate);
    if (ok < 0) return 0;
    if (ok) {
        strcpy(search->insertion, line);
        ++search->matches;
    }
    return search->matches < 2;
}

static MeoJson *import_action(MeoLspServer *server, MeoLspDocument *doc, const MeoJson *params,
                              const MeoJson *id, const MeoAnalysisResult *result) {
    MeoJson *out = meo_json_new_array();
    /* Stable compiler ID for "unknown callable function '%s'". */
    if (!out || !result || result->diagnostic_count != 1 || result->diagnostics_truncated ||
        result->diagnostics[0].id != 2771956789u || !server->root_path) return out;
    const MeoAnalysisDiagnostic *d = &result->diagnostics[0];
    const char *path = meo_lsp_document_path(doc), *text = meo_lsp_document_text(doc);
    size_t a = d->primary.begin, b = d->primary.end, first, last;
    ImportSearch search = {server, doc, id, meo_lsp_document_module(server->analysis, path)};
    if (!search.module || !d->primary.path || !meo_lsp_path_equal(path, d->primary.path) ||
        a >= b || b > meo_lsp_document_length(doc) || b-a >= sizeof(search.name) ||
        !byte_range(doc, meo_json_member(params, "range"), &first, &last) ||
        last < a || first > b) return out;
    MeoJson *diagnostics = meo_json_member(meo_json_member(params, "context"), "diagnostics");
    int matches = 0;
    if (diagnostics && diagnostics->kind == MEO_JSON_ARRAY)
        for (size_t i = 0; i < diagnostics->u.array.count; ++i) {
            MeoJson *item = diagnostics->u.array.items[i];
            long long code;
            if (json_integer_member(item, "code", &code) && code == d->id &&
                byte_range(doc, meo_json_member(item, "range"), &first, &last) &&
                first == a && last == b) matches = 1;
        }
    const char *end = strchr(text, '\n');
    if (!matches || !end || strncmp(text, "module ", 7) || !memchr(text, ';', end-text)) return out;
    search.offset = (size_t)(end-text)+1;
    if (a < search.offset) return out;
    memcpy(search.name, text+a, b-a);
    if ((!strcmp(search.name, "print") && !try_import(&search, "std.console")) ||
        !meo_lsp_visit_modules(server->analysis, try_import, &search) || search.matches != 1)
        return out;
    MeoJson *item = meo_json_new_object();
    if (!meo_json_append(out, item)) { meo_json_free(item); goto fail; }
    char title[540];
    snprintf(title, sizeof(title), "Add %s", search.insertion);
    title[strcspn(title, "\r\n")] = 0;
    if (!put_field(item, "title", meo_json_new_string(title)) ||
        !put_field(item, "kind", meo_json_new_string("quickfix"))) goto fail;
    MeoJson *edit = meo_json_new_object();
    if (!put_field(item, "edit", edit)) goto fail;
    MeoJson *changes = meo_json_new_array();
    if (!put_field(edit, "documentChanges", changes)) goto fail;
    MeoJson *change = meo_json_new_object();
    if (!meo_json_append(changes, change)) { meo_json_free(change); goto fail; }
    MeoJson *target = meo_json_new_object();
    if (!put_field(change, "textDocument", target) ||
        !put_field(target, "uri", meo_json_new_string(meo_lsp_document_uri(doc))) ||
        !put_field(target, "version", meo_json_new_number_signed(meo_lsp_document_version(doc)))) goto fail;
    MeoJson *edits = meo_json_new_array();
    if (!put_field(change, "edits", edits) ||
        !edit_text(edits, doc, search.offset, search.offset, search.insertion)) goto fail;
    return out;
fail:
    meo_json_free(out);
    return NULL;
}

static int handle_presentation(MeoLspServer *server, const MeoJson *id,
                               const MeoJson *params, const char *method) {
    MeoJson *target = meo_json_member(params, "textDocument");
    const char *uri = json_string(target, "uri");
    MeoLspDocument *doc = uri ? meo_lsp_documents_find_uri(server->documents, uri) : NULL;
    if (!doc) return send_error(server, id, -32602, "Expected an open document.");
    long long version;
    if (meo_json_member(target, "version") && (!json_integer_member(target, "version", &version) ||
        version != meo_lsp_document_version(doc)))
        return send_error(server, id, -32801, "Document version changed.");
    if (superseded(server, id)) return navigation_response(server, id, NULL);
    MeoAnalysisSnapshot *snapshot = NULL;
    char error[256] = {0};
    int ok = analyze_document_snapshot(server, doc, &snapshot, error, sizeof(error));
    const MeoAnalysisResult *result = ok && snapshot ? meo_analysis_snapshot_result(snapshot) : NULL;
    MeoJson *out = NULL;
    if (!strcmp(method, "textDocument/codeAction")) {
        out = import_action(server, doc, params, id, result);
    } else if (!strcmp(method, "textDocument/formatting")) {
        if (!result || !result->success)
            return send_error(server, id, -32803, "Resolve compiler errors before formatting.");
        const char *text = meo_lsp_document_text(doc);
        char *formatted = meo_format_source(text);
        if (!formatted) return send_error(server, id, -32603, "Cannot format source.");
        out = meo_json_new_array();
        if (strcmp(text, formatted) && (check_edit(server, doc, formatted) != 1 ||
            !edit_text(out, doc, 0, meo_lsp_document_length(doc), formatted))) {
            meo_json_free(out);
            out = NULL;
        }
        free(formatted);
    } else {
        int hints = !strcmp(method, "textDocument/inlayHint");
        size_t first = 0, last = meo_lsp_document_length(doc);
        if (hints && !byte_range(doc, meo_json_member(params, "range"), &first, &last))
            return send_error(server, id, -32602, "Invalid hint range.");
        out = meo_lsp_present(result, doc, hints, first, last);
    }
    if (!out) return send_error(server, id, -32603, "Cannot prepare editor response.");
    return navigation_response(server, id, out);
}

static int handle_search(MeoLspServer *server, const MeoJson *id,
                         const char *method, const MeoJson *params) {
    int workspace = !strcmp(method, "workspace/symbol");
    int highlight = !strcmp(method, "textDocument/documentHighlight");
    const char *query = json_string(params, "query");
    MeoJson *include = meo_json_member(meo_json_member(params, "context"), "includeDeclaration");
    MeoLspDocument *doc = NULL;
    size_t offset = 0;
    if (workspace ? !query : (!navigation_position(server, params, &doc, &offset) ||
        (!highlight && (!include || include->kind != MEO_JSON_BOOL))))
        return send_error(server, id, -32602, "invalid search parameters");
    if (superseded(server, id)) return navigation_response(server, id, NULL);
    if (!ensure_index(server, id)) {
        if (superseded(server, id)) return navigation_response(server, id, NULL);
        return send_error(server, id, -32603, "workspace analysis unavailable");
    }
    WorkspaceIndex *index = server->index;
    const char *path = doc ? meo_lsp_document_path(doc) : NULL;
    const SearchRow *target = NULL, *previous = NULL;
    for (size_t i = 0; doc && i < index->count; ++i) {
        const SearchRow *row = &index->rows[i];
        if (!meo_lsp_path_equal(path, row->path)) continue;
        if (offset >= row->begin && offset < row->end) {
            target = row;
            break;
        }
        if (!target && offset == row->end) target = row;
    }
    MeoJson *items = meo_json_new_array();
    if (!items) return send_error(server, id, -32603, "out of memory");
    int partial = index->partial || index->full;
    char *text = NULL, *uri = NULL;
    const char *loaded = NULL;
    size_t length = 0;
    for (size_t i = 0; (workspace || target) && i < index->count; ++i) {
        if (!(i % 64) && superseded(server, id)) break;
        const SearchRow *row = &index->rows[i];
        if (workspace) {
            if (!row->declaration || !strcmp(row->kind, "module_alias") ||
                !strcmp(row->kind, "loop_label") ||
                !strcmp(row->kind, "local") ||
                !strcmp(row->kind, "parameter") || !strstr(row->name, query)) continue;
        } else if (!meo_lsp_same_target(target, row) ||
                   (highlight ? !meo_lsp_path_equal(path, row->path) :
                    (row->declaration && !include->u.boolean))) continue;
        if (previous && previous->begin == row->begin && previous->end == row->end &&
            meo_lsp_path_equal(previous->path, row->path)) continue;
        if (items->u.array.count >= SEARCH_LIMIT) {
            partial = 1;
            break;
        }
        if (!loaded || strcmp(loaded, row->path)) {
            loaded = row->path;
            free(text);
            free(uri);
            text = meo_lsp_read_text(server->documents, loaded, &length);
            MeoLspDocument *open = meo_lsp_documents_find_path(server->documents, loaded);
            uri = open ? strdup(meo_lsp_document_uri(open)) : meo_lsp_uri_from_path(loaded);
        }
        if (!text || !uri || row->end > length) {
            partial = 1;
            continue;
        }
        MeoJson *item = search_item(row, uri, text, length, workspace, highlight);
        if (!meo_json_append(items, item)) {
            meo_json_free(item);
            meo_json_free(items);
            free(text);
            free(uri);
            return send_error(server, id, -32603, "out of memory");
        }
        previous = row;
    }
    free(text);
    free(uri);
    if (partial && !superseded(server, id)) {
        MeoJson *warning = meo_json_new_object();
        if (put_field(warning, "type", meo_json_new_number_signed(2)) &&
            put_field(warning, "message", meo_json_new_string(
                "Meo search results are partial (analysis incomplete or index/result limit reached)."))) {
            MeoJson *event = meo_lsp_rpc_notification("window/logMessage", warning);
            if (event) meo_lsp_send(&server->transport, event);
            meo_json_free(event);
        } else meo_json_free(warning);
    }
    return navigation_response(server, id, items);
}

static int handle_document_symbols(MeoLspServer *server, const MeoJson *id,
                                   const MeoJson *params) {
    MeoJson *text_document = meo_json_member(params, "textDocument");
    const char *uri = json_string(text_document, "uri");
    MeoLspDocument *document =
        uri ? meo_lsp_documents_find_uri(server->documents, uri) : NULL;
    if (!document)
        return send_error(server, id, -32602, "unknown document");
    MeoAnalysisSnapshot *snapshot = NULL;
    char error[256] = {0};
    if (!analyze_document_snapshot(server, document, &snapshot,
                                   error, sizeof(error))) {
        fprintf(stderr, "meo lsp: document-symbol analysis failed: %s\n", error);
        return send_error(server, id, -32603, "analysis unavailable");
    }
    const MeoAnalysisResult *result = meo_analysis_snapshot_result(snapshot);
    MeoJson *symbols = meo_json_new_array();
    if (!symbols) {
        return send_error(server, id, -32603, "out of memory");
    }
    for (size_t i = 0; i < result->symbol_count; ++i) {
        const MeoAnalysisSymbol *symbol = &result->symbols[i];
        if (!symbol->path[0] ||
            !meo_lsp_path_equal(symbol->path, meo_lsp_document_path(document)))
            continue;
        MeoJson *entry = meo_json_new_object();
        MeoJson *location = meo_json_new_object();
        if (!entry || !location) {
            meo_json_free(entry);
            meo_json_free(location);
            meo_json_free(symbols);
            return send_error(server, id, -32603, "out of memory");
        }
        meo_json_set(entry, "name", meo_json_new_string(symbol->name));
        meo_json_set(entry, "kind",
                     meo_json_new_number_signed(symbol_kind_number(symbol->kind)));
        if (symbol->owner[0])
            meo_json_set(entry, "containerName",
                         meo_json_new_string(symbol->owner));
        meo_json_set(location, "uri", meo_json_new_string(uri));
        meo_json_set(location, "range",
                     meo_lsp_range(meo_lsp_document_text(document),
                                meo_lsp_document_length(document),
                                symbol->begin, symbol->end));
        meo_json_set(entry, "location", location);
        if (!meo_json_append(symbols, entry)) {
            meo_json_free(entry);
            meo_json_free(symbols);
            return send_error(server, id, -32603, "out of memory");
        }
    }
    return navigation_response(server, id, symbols);
}

static MeoJson *trigger_options(const char *characters) {
    MeoJson *options = meo_json_new_object(), *triggers = meo_json_new_array();
    if (!put_field(options, "triggerCharacters", triggers)) {
        meo_json_free(options);
        return NULL;
    }
    for (; *characters; ++characters) {
        char key[] = {*characters, 0};
        MeoJson *value = meo_json_new_string(key);
        if (!meo_json_append(triggers, value)) {
            meo_json_free(value);
            meo_json_free(options);
            return NULL;
        }
    }
    return options;
}

static int handle_initialize(MeoLspServer *server, const MeoJson *id,
                             const MeoJson *params) {
    if (server->initialized) {
        return send_error(server, id, -32600, "server is already initialized");
    }
    const char *watch = json_string(meo_json_member(params, "initializationOptions"),
                                    "dependencyRoots");
    server->watch_dependencies = watch && !strcmp(watch, "watch");
    server->root_path = path_from_root(params);
    refresh_project(server);
    server->initialized = 1;
    MeoJson *result = meo_json_new_object();
    MeoJson *capabilities = meo_json_new_object();
    MeoJson *sync = meo_json_new_object();
    MeoJson *save = meo_json_new_object();
    if (!result || !capabilities || !sync || !save) {
        meo_json_free(result);
        meo_json_free(capabilities);
        meo_json_free(sync);
        meo_json_free(save);
        return send_error(server, id, -32603, "cannot allocate initialize response");
    }
    meo_json_set(sync, "openClose", meo_json_new_bool(1));
    meo_json_set(sync, "change", meo_json_new_number_signed(1));
    meo_json_set(save, "includeText", meo_json_new_bool(1));
    meo_json_set(sync, "save", save);
    meo_json_set(capabilities, "textDocumentSync", sync);
    meo_json_set(capabilities, "positionEncoding", meo_json_new_string("utf-16"));
    MeoJson *rename = meo_json_new_object();
    if (put_field(rename, "prepareProvider", meo_json_new_bool(1)))
        put_field(capabilities, "renameProvider", rename);
    else meo_json_free(rename);
    put_field(capabilities, "semanticTokensProvider", meo_lsp_token_options());
    put_field(capabilities, "inlayHintProvider", meo_json_new_bool(1));
    put_field(capabilities, "documentFormattingProvider", meo_json_new_bool(1));
    put_field(capabilities, "codeActionProvider", meo_json_new_bool(1));
    put_field(capabilities, "completionProvider", trigger_options("."));
    put_field(capabilities, "signatureHelpProvider", trigger_options("(,="));
    meo_json_set(capabilities, "referencesProvider", meo_json_new_bool(1));
    meo_json_set(capabilities, "documentHighlightProvider", meo_json_new_bool(1));
    meo_json_set(capabilities, "workspaceSymbolProvider", meo_json_new_bool(1));
    meo_json_set(capabilities, "definitionProvider", meo_json_new_bool(1));
    meo_json_set(capabilities, "hoverProvider", meo_json_new_bool(1));
    meo_json_set(capabilities, "documentSymbolProvider", meo_json_new_bool(1));
    meo_json_set(result, "capabilities", capabilities);
    MeoJson *server_info = meo_json_new_object();
    if (server_info) {
        meo_json_set(server_info, "name", meo_json_new_string("meo-lsp"));
        meo_json_set(server_info, "version", meo_json_new_string("0.1.0"));
        meo_json_set(result, "serverInfo", server_info);
    }
    return send_response(server, id, result);
}

static int handle_did_open(MeoLspServer *server, const MeoJson *params) {
    MeoJson *text_document = meo_json_member(params, "textDocument");
    const char *uri = json_string(text_document, "uri");
    const char *text = json_string(text_document, "text");
    long long version = 0;
    if (!uri || !text ||
        !json_integer_member(text_document, "version", &version)) {
        fputs("meo lsp: invalid textDocument/didOpen payload\n", stderr);
        return 0;
    }
    MeoLspDocument *prior = meo_lsp_documents_find_uri(server->documents, uri);
    if (prior && version <= meo_lsp_document_version(prior))
        return 1;
    MeoLspDocument *document =
        meo_lsp_documents_open(server->documents, uri, text, version);
    if (!document) {
        fputs("meo lsp: cannot store opened document\n", stderr);
        return 0;
    }
    publish_workspace(server, 1);
    return 1;
}

static int handle_did_change(MeoLspServer *server, const MeoJson *params) {
    MeoJson *text_document = meo_json_member(params, "textDocument");
    const char *uri = json_string(text_document, "uri");
    long long version = 0;
    MeoJson *changes = meo_json_member(params, "contentChanges");
    if (!uri || !json_integer_member(text_document, "version", &version) ||
        !changes || changes->kind != MEO_JSON_ARRAY || !changes->u.array.count) {
        fputs("meo lsp: invalid textDocument/didChange payload\n", stderr);
        return 0;
    }
    const char *text = NULL;
    for (size_t i = 0; i < changes->u.array.count; ++i) {
        MeoJson *change = changes->u.array.items[i];
        if (meo_json_member(change, "range")) {
            fputs("meo lsp: incremental changes are not supported\n", stderr);
            return 0;
        }
        text = json_string(change, "text");
        if (!text) {
            fputs("meo lsp: didChange entry has no full text\n", stderr);
            return 0;
        }
    }
    MeoLspDocument *prior = meo_lsp_documents_find_uri(server->documents, uri);
    if (prior && version <= meo_lsp_document_version(prior))
        return 1;
    MeoLspDocument *document =
        meo_lsp_documents_change(server->documents, uri, text, version);
    if (!document) {
        fputs("meo lsp: didChange for an unopened document\n", stderr);
        return 0;
    }
    publish_workspace(server, 0);
    return 1;
}

static int handle_did_save(MeoLspServer *server, const MeoJson *params) {
    MeoJson *text_document = meo_json_member(params, "textDocument");
    const char *uri = json_string(text_document, "uri");
    if (!uri) return 0;
    MeoLspDocument *document = meo_lsp_documents_find_uri(server->documents, uri);
    if (!document) return 0;
    const char *text = json_string(params, "text");
    if (text)
        meo_lsp_documents_replace_text(server->documents, uri, text);
    publish_workspace(server, 1);
    return 1;
}

static int handle_did_close(MeoLspServer *server, const MeoJson *params) {
    MeoJson *text_document = meo_json_member(params, "textDocument");
    const char *uri = json_string(text_document, "uri");
    if (!uri) return 0;
    long long version = 0;
    if (!meo_lsp_documents_close(server->documents, uri, &version))
        return 0;
    publish_empty(server, uri, version);
    publish_workspace(server, 1);
    return 1;
}

static int dispatch(MeoLspServer *server, const MeoJson *root) {
    const char *method = json_string(root, "method");
    MeoJson *id = meo_json_member(root, "id");
    int request = id != NULL;
    if (!method) {
        /* Responses/errors from the client are ignored; the server issues no
           client requests in this phase. */
        return 1;
    }
    if (!strcmp(method, "exit")) {
        server->exit_requested = 1;
        server->exit_code = server->shutdown_requested ? 0 : 1;
        return 1;
    }
    if (!strcmp(method, "initialize")) {
        if (!request) return 0;
        return handle_initialize(server, id, meo_json_member(root, "params"));
    }
    if (server->shutdown_requested) {
        if (request) send_error(server, id, -32600, "server is shutting down");
        return 1;
    }
    if (!server->initialized) {
        if (request)
            send_error(server, id, -32002, "server is not initialized");
        return 1;
    }
    if (!strcmp(method, "shutdown")) {
        if (!request) return 0;
        server->shutdown_requested = 1;
        return send_response(server, id, meo_json_new_null());
    }
    if (!strcmp(method, "initialized") || !strcmp(method, "$/cancelRequest") ||
        !strcmp(method, "workspace/didChangeConfiguration")) {
        return 1;
    }
    if (!strcmp(method, "workspace/didChangeWatchedFiles")) {
        MeoJson *changes = meo_json_member(meo_json_member(root, "params"), "changes");
        if (!changes || changes->kind != MEO_JSON_ARRAY)
            return 0;
        for (size_t i = 0; i < changes->u.array.count; ++i) {
            MeoJson *item = changes->u.array.items[i];
            const char *uri = json_string(item, "uri");
            long long kind, version;
            if (uri && json_integer_member(item, "type", &kind) && kind == 3 &&
                meo_lsp_documents_close(server->documents, uri, &version))
                publish_empty(server, uri, version);
        }
        publish_workspace(server, 1);
        return 1;
    }
    if (!strcmp(method, "textDocument/didOpen"))
        return handle_did_open(server, meo_json_member(root, "params"));
    if (!strcmp(method, "textDocument/didChange"))
        return handle_did_change(server, meo_json_member(root, "params"));
    if (!strcmp(method, "textDocument/didSave"))
        return handle_did_save(server, meo_json_member(root, "params"));
    if (!strcmp(method, "textDocument/didClose"))
        return handle_did_close(server, meo_json_member(root, "params"));
    if (request && (!strcmp(method, "textDocument/semanticTokens/full") ||
                    !strcmp(method, "textDocument/inlayHint") ||
                    !strcmp(method, "textDocument/codeAction") ||
                    !strcmp(method, "textDocument/formatting")))
        return handle_presentation(server, id, meo_json_member(root, "params"), method);
    if (request && (!strcmp(method, "textDocument/prepareRename") ||
                    !strcmp(method, "textDocument/rename")))
        return handle_rename(server, id, meo_json_member(root, "params"),
                             !strcmp(method, "textDocument/prepareRename"));
    if (request && (!strcmp(method, "textDocument/completion") ||
                    !strcmp(method, "textDocument/signatureHelp"))) {
        MeoLspDocument *doc = NULL;
        size_t offset = 0;
        if (!navigation_position(server, meo_json_member(root, "params"), &doc, &offset))
            return send_error(server, id, -32602, "invalid cursor position");
        if (superseded(server, id)) return navigation_response(server, id, NULL);
        if (*server->project_error) return send_error(server, id, -32603, server->project_error);
        MeoJson *result = meo_lsp_cursor_result(server->analysis, server->documents,
            doc, offset, !strcmp(method, "textDocument/signatureHelp"));
        if (!result) return send_error(server, id, -32603, "cursor analysis failed");
        return navigation_response(server, id, result);
    }
    if (request && (!strcmp(method, "workspace/symbol") ||
                    !strcmp(method, "textDocument/references") ||
                    !strcmp(method, "textDocument/documentHighlight")))
        return handle_search(server, id, method, meo_json_member(root, "params"));
    if (request && (!strcmp(method, "textDocument/definition") ||
                    !strcmp(method, "textDocument/documentSymbol") ||
                    !strcmp(method, "textDocument/hover")) && superseded(server, id))
        return navigation_response(server, id, NULL);
    if (!strcmp(method, "textDocument/definition")) {
        if (!request) return 0;
        return handle_definition(server, id, meo_json_member(root, "params"));
    }
    if (!strcmp(method, "textDocument/hover")) {
        if (!request) return 0;
        return handle_hover(server, id, meo_json_member(root, "params"));
    }
    if (!strcmp(method, "textDocument/documentSymbol")) {
        if (!request) return 0;
        return handle_document_symbols(server, id, meo_json_member(root, "params"));
    }
    if (request)
        return send_error(server, id, -32601, "method not found");
    return 1;
}

static void fill_queue(MeoLspServer *server, int wait) {
    while (!server->input_done && server->count < QUEUE_LIMIT &&
           server->bytes < 1024 * 1024) {
        char *body = NULL;
        size_t length = 0;
        int read = meo_lsp_transport_read(&server->transport, &body, &length, wait);
        if (read == -2) return;
        if (read <= 0) {
            server->input_done = read ? -1 : 1;
            return;
        }
        char parse_error[256] = {0};
        MeoJson *root = meo_json_parse(body, length, parse_error,
                                       sizeof(parse_error));
        free(body);
        if (!root) {
            fprintf(stderr, "meo lsp: invalid JSON: %s\n",
                    parse_error[0] ? parse_error : "parse error");
            send_error(server, NULL, -32700, "Parse error");
            continue;
        }
        if (root->kind != MEO_JSON_OBJECT) {
            fputs("meo lsp: invalid JSON-RPC message envelope\n", stderr);
            meo_json_free(root);
            send_error(server, NULL, -32600, "Invalid Request");
            continue;
        }
        const char *jsonrpc = json_string(root, "jsonrpc");
        if (!jsonrpc || strcmp(jsonrpc, "2.0")) {
            fputs("meo lsp: unsupported JSON-RPC version\n", stderr);
            MeoJson *bad_id = meo_json_member(root, "id");
            send_error(server, bad_id, -32600, "Invalid Request");
            meo_json_free(root);
            continue;
        }
        server->pending[server->count++] = (PendingMessage){root, length};
        server->bytes += length;
        wait = 0;
    }
}

int meo_lsp_server_run(int (*read_input)(char *, int, int), FILE *output) {
    MeoLspServer server = {0};
    server.transport.read_input = read_input;
    server.transport.output = output;
    server.documents = meo_lsp_documents_create();
    server.analysis = meo_lsp_analysis_create();
    if (!server.documents || !server.analysis) {
        fputs("meo lsp: out of memory creating server\n", stderr);
        meo_lsp_analysis_destroy(server.analysis);
        meo_lsp_documents_destroy(server.documents);
        return 1;
    }
    int status = 0;
    for (;;) {
        fill_queue(&server, !server.count);
        if (!server.count) {
            status = server.input_done < 0;
            break;
        }
        MeoJson *root = server.pending[0].message;
        server.bytes -= server.pending[0].bytes;
        --server.count;
        memmove(server.pending, server.pending + 1, server.count * sizeof(*server.pending));
        if (!dispatch(&server, root)) {
            fputs("meo lsp: cannot send JSON-RPC message\n", stderr);
            meo_json_free(root);
            status = 1;
            break;
        }
        meo_json_free(root);
        if (server.exit_requested) {
            status = server.exit_code;
            break;
        }
    }
    meo_lsp_analysis_destroy(server.analysis);
    meo_lsp_documents_destroy(server.documents);
    free(server.transport.body);
    for (size_t i = 0; i < server.count; ++i)
        meo_json_free(server.pending[i].message);
    invalidate(&server);
    free(server.root_path);
    return status;
}
