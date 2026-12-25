#include "../../../driver/common/source_build.h"
#include "compiler_core_internal.h"
#include <stdlib.h>
#include <string.h>

typedef struct AnalysisSourceOverride {
    char *path, *text;
    struct AnalysisSourceOverride *next;
} AnalysisSourceOverride;

struct MeoAnalysisContext {
    AnalysisSourceOverride *overrides;
};

static char *copy_text(const char *text) {
    if (!text) return NULL;
    size_t length = strlen(text) + 1;
    char *copy = malloc(length);
    if (copy) memcpy(copy, text, length);
    return copy;
}

MeoAnalysisContext *meo_analysis_create(void) {
    return calloc(1, sizeof(MeoAnalysisContext));
}

void meo_analysis_reset(MeoAnalysisContext *context) {
    if (!context) return;
    AnalysisSourceOverride *override = context->overrides;
    context->overrides = NULL;
    while (override) {
        AnalysisSourceOverride *next = override->next;
        free(override->path);
        free(override->text);
        free(override);
        override = next;
    }
}

void meo_analysis_destroy(MeoAnalysisContext *context) {
    if (!context) return;
    meo_analysis_reset(context);
    free(context);
}

int meo_analysis_override_source(MeoAnalysisContext *context, const char *path,
                                 const char *text) {
    if (!context || !path || !text) return 0;
    char *path_copy = copy_text(path);
    char *text_copy = copy_text(text);
    if (!path_copy || !text_copy) {
        free(path_copy);
        free(text_copy);
        return 0;
    }
    AnalysisSourceOverride **link = &context->overrides;
    for (; *link; link = &(*link)->next) {
        if (strcmp((*link)->path, path)) continue;
        free((*link)->text);
        (*link)->text = text_copy;
        free(path_copy);
        return 1;
    }
    AnalysisSourceOverride *entry = malloc(sizeof(*entry));
    if (!entry) {
        free(path_copy);
        free(text_copy);
        return 0;
    }
    *entry = (AnalysisSourceOverride){path_copy, text_copy, NULL};
    *link = entry;
    return 1;
}

typedef struct {
    MeoAnalysisSymbol *items;
    size_t count, capacity;
    int failed;
} SymbolCapture;

static int symbol_add(SymbolCapture *capture, const char *kind, const char *name,
                      const char *type, const char *owner, Token token) {
    if (capture->failed) return 0;
    if (capture->count == capture->capacity) {
        size_t capacity = capture->capacity ? capture->capacity * 2 : 32;
        if (capacity < capture->capacity ||
            capacity > ((size_t)-1) / sizeof(*capture->items)) {
            capture->failed = 1;
            return 0;
        }
        MeoAnalysisSymbol *items = realloc(capture->items, capacity * sizeof(*items));
        if (!items) {
            capture->failed = 1;
            return 0;
        }
        capture->items = items;
        capture->capacity = capacity;
    }
    MeoAnalysisSymbol symbol = {0};
    symbol.kind = copy_text(kind);
    symbol.name = copy_text(name ? name : "");
    symbol.type = copy_text(type ? type : "");
    symbol.owner = copy_text(owner ? owner : "");
    symbol.path = copy_text(token.path ? token.path : "");
    if (!symbol.kind || !symbol.name || !symbol.type || !symbol.owner || !symbol.path) {
        free(symbol.kind); free(symbol.name); free(symbol.type);
        free(symbol.owner); free(symbol.path);
        capture->failed = 1;
        return 0;
    }
    symbol.line = (size_t)token.line;
    symbol.begin = token.range.begin;
    symbol.end = token.range.end;
    capture->items[capture->count++] = symbol;
    return 1;
}

static int symbol_order(const void *left, const void *right) {
    const MeoAnalysisSymbol *a = left, *b = right;
    int order = strcmp(a->kind, b->kind);
    if (order) return order;
    order = strcmp(a->path, b->path);
    if (order) return order;
    if (a->line != b->line) return a->line < b->line ? -1 : 1;
    order = strcmp(a->name, b->name);
    if (order) return order;
    return strcmp(a->type, b->type);
}

static int capture_symbols(void *data) {
    SymbolCapture *capture = data;
    for (Function *function = meo_context->functions; function; function = function->next) {
        const char *kind = function->task_body ? "task" :
                           function->isolate_body ? "isolate" :
                           function->external ? "external" :
                           function->owner || function->struct_owner ? "method" : "function";
        const char *owner = function->owner ? function->owner->name.text :
                            function->struct_owner ? function->struct_owner->name.text : "";
        if (!symbol_add(capture, kind, function->name.text, type_name(function->type),
                        owner, function->name))
            return 0;
    }
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next) {
        if (!symbol_add(capture, class_type->interface_type ? "interface" : "class",
                        class_type->name.text, class_type->name.text, "", class_type->name))
            return 0;
        for (Binding *field = class_type->fields; field; field = field->next)
            if (!symbol_add(capture, "field", field->name, type_name(field->type),
                            class_type->name.text, class_type->name))
                return 0;
    }
    for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
        const char *kind = structure->enum_type ? "enum" :
                           structure->flags_type ? "flags" : "struct";
        if (!symbol_add(capture, kind, structure->name.text, type_name(structure->type),
                        "", structure->name))
            return 0;
        for (Binding *field = structure->fields; field; field = field->next)
            if (!symbol_add(capture, "field", field->name, type_name(field->type),
                            structure->name.text, structure->name))
                return 0;
    }
    if (capture->count > 1)
        qsort(capture->items, capture->count, sizeof(*capture->items), symbol_order);
    return !capture->failed;
}

static void release_symbols(MeoAnalysisSymbol *symbols, size_t count) {
    if (!symbols) return;
    for (size_t i = 0; i < count; ++i) {
        free(symbols[i].kind);
        free(symbols[i].name);
        free(symbols[i].type);
        free(symbols[i].owner);
        free(symbols[i].path);
    }
    free(symbols);
}

void meo_analysis_result_destroy(MeoAnalysisResult *result) {
    if (!result) return;
    release_symbols(result->symbols, result->symbol_count);
    memset(result, 0, sizeof(*result));
}

static void copy_diagnostics(MeoAnalysisResult *result, const DiagnosticReport *report) {
    result->diagnostic_count = report->count;
    result->diagnostics_truncated = report->limit_reached;
    for (size_t i = 0; i < report->count && i < 16; ++i) {
        const Diagnostic *from = &report->entries[i];
        MeoAnalysisDiagnostic *to = &result->diagnostics[i];
        to->id = from->id;
        to->severity = (int)from->severity;
        to->legacy_line = from->legacy_line;
        to->truncated = from->truncated;
        to->primary = (MeoAnalysisSpan){from->primary.source_id, from->primary.begin,
                                        from->primary.end, {0}};
        memcpy(to->primary.path, from->primary.path, sizeof(to->primary.path));
        to->declaration = (MeoAnalysisSpan){from->declaration.source_id,
                                            from->declaration.begin, from->declaration.end, {0}};
        memcpy(to->declaration.path, from->declaration.path, sizeof(to->declaration.path));
        to->origin = (MeoAnalysisSpan){from->origin.source_id, from->origin.begin,
                                       from->origin.end, {0}};
        memcpy(to->origin.path, from->origin.path, sizeof(to->origin.path));
        memcpy(to->message, from->message, sizeof(to->message));
    }
}

int meo_analysis_analyze(MeoAnalysisContext *context, const MeoSource *sources,
                         size_t count, MeoAnalysisResult *result) {
    if (!context || !result || (count && !sources)) return 0;
    meo_analysis_result_destroy(result);
    if (count > ((size_t)-1) / sizeof(*sources)) return 0;
    MeoSource *merged = count ? malloc(count * sizeof(*merged)) : NULL;
    if (count && !merged) return 0;
    for (size_t i = 0; i < count; ++i) {
        merged[i] = sources[i];
        for (AnalysisSourceOverride *override = context->overrides; override;
             override = override->next) {
            if (sources[i].path && !strcmp(override->path, sources[i].path)) {
                merged[i].text = override->text;
                break;
            }
        }
    }
    DiagnosticReport report = {0};
    SymbolCapture capture = {0};
    MeoSourceBuild build = {.sources = merged, .count = count};
    int accepted = compiler_check_source_build(&build, &report, capture_symbols, &capture);
    copy_diagnostics(result, &report);
    result->success = accepted && !report.count && !capture.failed;
    if (accepted && !capture.failed) {
        result->symbol_count = capture.count;
        result->symbols = capture.items;
    } else {
        release_symbols(capture.items, capture.count);
    }
    free(merged);
    return accepted || report.count ? 1 : 0;
}
