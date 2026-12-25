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
#include "../common/package_build_internal.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    MeoLspTransport transport;
    MeoLspDocuments *documents;
    MeoLspAnalysis *analysis;
    char *root_path;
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

static MeoJson *make_position(const char *text, size_t length, size_t offset) {
    long long line = 0, character = 0;
    meo_lsp_utf16_position(text, length, offset, &line, &character);
    MeoJson *position = meo_json_new_object();
    if (!position)
        return NULL;
    meo_json_set(position, "line", meo_json_new_number_signed(line));
    meo_json_set(position, "character", meo_json_new_number_signed(character));
    return position;
}

static MeoJson *make_range(const char *text, size_t length, size_t begin,
                           size_t end) {
    if (begin > length) begin = length;
    if (end > length) end = length;
    if (end < begin) end = begin;
    MeoJson *range = meo_json_new_object();
    if (!range)
        return NULL;
    meo_json_set(range, "start", make_position(text, length, begin));
    meo_json_set(range, "end", make_position(text, length, end));
    return range;
}

static char *read_source_text(MeoLspServer *server, const char *path,
                              size_t *length) {
    MeoLspDocument *document =
        meo_lsp_documents_find_path(server->documents, path);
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
    char *text = read_source_text(server, span->path, &text_length);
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
                 make_range(text, text_length, span->begin, span->end));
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
        if (!source->primary.path[0] ||
            meo_lsp_documents_find_path(server->documents,
                                        source->primary.path) != document)
            continue;
        MeoJson *diagnostic = meo_json_new_object();
        if (!diagnostic) {
            meo_json_free(diagnostics);
            return NULL;
        }
        meo_json_set(diagnostic, "range",
                     make_range(text, length, source->primary.begin,
                                source->primary.end));
        meo_json_set(diagnostic, "severity", meo_json_new_number_signed(1));
        meo_json_set(diagnostic, "code",
                     meo_json_new_number_unsigned(source->id));
        meo_json_set(diagnostic, "source", meo_json_new_string("meo"));
        meo_json_set(diagnostic, "message", meo_json_new_string(source->message));
        MeoJson *related = meo_json_new_array();
        if (related) {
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
                         make_range(text, length, 0, 0));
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

static int analyze_document_snapshot(MeoLspServer *server,
                                     MeoLspDocument *document,
                                     MeoAnalysisSnapshot **snapshot_out,
                                     char *error, size_t error_capacity) {
    if (!server || !document || !snapshot_out)
        return 0;
    *snapshot_out = NULL;
    if (!meo_lsp_analysis_sync_overrides(server->analysis, server->documents)) {
        if (error && error_capacity)
            snprintf(error, error_capacity, "cannot install document overrides");
        return 0;
    }
    if (meo_lsp_analysis_has_project(server->analysis))
        return meo_lsp_analysis_check_project(
            server->analysis, snapshot_out, error, error_capacity);
    MeoSource source = {meo_lsp_document_path(document),
                        meo_lsp_document_text(document)};
    return meo_lsp_analysis_check_raw(
        server->analysis, &source, 1, snapshot_out, error, error_capacity);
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
    if (!decided) {
        fprintf(stderr, "meo lsp: analysis failed: %s\n", error);
        publish_empty(server, uri, version);
        return;
    }
    MeoLspDocument *current = meo_lsp_documents_find_uri(server->documents, uri);
    if (!current || current != document ||
        meo_lsp_document_version(current) != version) {
        meo_analysis_snapshot_destroy(snapshot);
        return;
    }
    const MeoAnalysisResult *result = meo_analysis_snapshot_result(snapshot);
    MeoJson *diagnostics = build_diagnostics(server, document, result);
    meo_analysis_snapshot_destroy(snapshot);
    if (!diagnostics || !send_publish(server, uri, version, diagnostics))
        fputs("meo lsp: cannot publish diagnostics\n", stderr);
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
    char *text = read_source_text(server, symbol->path, &text_length);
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
                 make_range(text, text_length, symbol->begin, symbol->end));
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
    meo_analysis_snapshot_destroy(snapshot);
    return send_response(server, id, location ? location : meo_json_new_null());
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
        char *target_text = read_source_text(server, symbol->path, &target_length);
        long long line = 0, character = 0;
        if (target_text)
            meo_lsp_utf16_position(target_text, target_length, symbol->begin,
                                   &line, &character);
        char markdown[2048];
        int length = snprintf(markdown, sizeof(markdown),
                              "```meo\n%s %s\n```\n\nkind: %s\n",
                              type ? type : "", symbol->name, symbol->kind);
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
                         make_range(meo_lsp_document_text(document),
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
    meo_analysis_snapshot_destroy(snapshot);
    return send_response(server, id, response ? response : meo_json_new_null());
}

static long long symbol_kind_number(const char *kind) {
    if (!strcmp(kind, "function") || !strcmp(kind, "task") ||
        !strcmp(kind, "isolate") || !strcmp(kind, "external"))
        return 12;
    if (!strcmp(kind, "method")) return 6;
    if (!strcmp(kind, "class")) return 5;
    if (!strcmp(kind, "interface")) return 11;
    if (!strcmp(kind, "struct")) return 23;
    if (!strcmp(kind, "enum") || !strcmp(kind, "flags")) return 10;
    if (!strcmp(kind, "field")) return 8;
    if (!strcmp(kind, "enum_member")) return 22;
    if (!strcmp(kind, "local") || !strcmp(kind, "parameter")) return 13;
    return 13;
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
        meo_analysis_snapshot_destroy(snapshot);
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
            meo_analysis_snapshot_destroy(snapshot);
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
                     make_range(meo_lsp_document_text(document),
                                meo_lsp_document_length(document),
                                symbol->begin, symbol->end));
        meo_json_set(entry, "location", location);
        if (!meo_json_append(symbols, entry)) {
            meo_json_free(entry);
            meo_json_free(symbols);
            meo_analysis_snapshot_destroy(snapshot);
            return send_error(server, id, -32603, "out of memory");
        }
    }
    meo_analysis_snapshot_destroy(snapshot);
    return send_response(server, id, symbols);
}

static int handle_initialize(MeoLspServer *server, const MeoJson *id,
                             const MeoJson *params) {
    if (server->initialized) {
        return send_error(server, id, -32600, "server is already initialized");
    }
    server->root_path = path_from_root(params);
    if (server->root_path) {
        char error[256] = {0};
        if (!meo_lsp_analysis_open_project(
                server->analysis, server->root_path, error, sizeof(error))) {
            fprintf(stderr, "meo lsp: project unavailable (%s); using source mode\n",
                    error[0] ? error : "unknown error");
        }
    }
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
    MeoLspDocument *document =
        meo_lsp_documents_open(server->documents, uri, text, version);
    if (!document) {
        fputs("meo lsp: cannot store opened document\n", stderr);
        return 0;
    }
    analyze_and_publish(server, document);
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
    MeoLspDocument *document =
        meo_lsp_documents_change(server->documents, uri, text, version);
    if (!document) {
        fputs("meo lsp: didChange for an unopened document\n", stderr);
        return 0;
    }
    analyze_and_publish(server, document);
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
    analyze_and_publish(server, document);
    return 1;
}

static int handle_did_close(MeoLspServer *server, const MeoJson *params) {
    MeoJson *text_document = meo_json_member(params, "textDocument");
    const char *uri = json_string(text_document, "uri");
    if (!uri) return 0;
    long long version = 0;
    if (!meo_lsp_documents_close(server->documents, uri, &version))
        return 0;
    meo_lsp_analysis_sync_overrides(server->analysis, server->documents);
    publish_empty(server, uri, version);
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
    if (!strcmp(method, "textDocument/didOpen"))
        return handle_did_open(server, meo_json_member(root, "params"));
    if (!strcmp(method, "textDocument/didChange"))
        return handle_did_change(server, meo_json_member(root, "params"));
    if (!strcmp(method, "textDocument/didSave"))
        return handle_did_save(server, meo_json_member(root, "params"));
    if (!strcmp(method, "textDocument/didClose"))
        return handle_did_close(server, meo_json_member(root, "params"));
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

int meo_lsp_server_run(FILE *input, FILE *output) {
    MeoLspServer server = {0};
    meo_lsp_transport_init(&server.transport, input, output);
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
        char *body = NULL;
        size_t length = 0;
        int read = meo_lsp_transport_read(&server.transport, &body, &length);
        if (read == 0)
            break;
        if (read < 0) {
            status = 1;
            break;
        }
        char parse_error[256] = {0};
        MeoJson *root = meo_json_parse(body, length, parse_error,
                                       sizeof(parse_error));
        free(body);
        if (!root) {
            fprintf(stderr, "meo lsp: invalid JSON: %s\n",
                    parse_error[0] ? parse_error : "parse error");
            send_error(&server, NULL, -32700, "Parse error");
            continue;
        }
        if (root->kind != MEO_JSON_OBJECT) {
            fputs("meo lsp: invalid JSON-RPC message envelope\n", stderr);
            meo_json_free(root);
            send_error(&server, NULL, -32600, "Invalid Request");
            continue;
        }
        const char *jsonrpc = json_string(root, "jsonrpc");
        if (!jsonrpc || strcmp(jsonrpc, "2.0")) {
            fputs("meo lsp: unsupported JSON-RPC version\n", stderr);
            MeoJson *bad_id = meo_json_member(root, "id");
            send_error(&server, bad_id, -32600, "Invalid Request");
            meo_json_free(root);
            continue;
        }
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
    free(server.root_path);
    return status;
}
