#include "../../../driver/common/source_build.h"
#include "compiler_core_internal.h"
#include <stdio.h>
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
    MeoAnalysisSymbol symbol;
    const void *target;
    int target_kind;
} CapturedSymbol;

typedef struct {
    CapturedSymbol *items;
    size_t count, capacity;
    int failed;
} SymbolCapture;

typedef enum {
    ANALYSIS_TARGET_NONE = 0,
    ANALYSIS_TARGET_LOCAL,
    ANALYSIS_TARGET_FIELD,
    ANALYSIS_TARGET_FUNCTION,
    ANALYSIS_TARGET_CLASS,
    ANALYSIS_TARGET_STRUCT,
    ANALYSIS_TARGET_ENUM_MEMBER
} AnalysisTargetKind;

typedef struct {
    int kind;
    Token token;
    Type type;
    const void *target;
    const void *owner;
} AnalysisEvent;

typedef struct {
    AnalysisEvent *items;
    size_t count, capacity;
    int failed;
} EventCapture;

typedef struct {
    SymbolCapture symbols;
    EventCapture events;
    MeoAnalysisResult *result;
    const MeoSource *sources;
    size_t source_count;
} AnalysisCapture;

static int symbol_add(SymbolCapture *capture, const char *kind, const char *name,
                      const char *type, const char *owner, Token token,
                      const void *target, int target_kind) {
    if (capture->failed) return 0;
    if (capture->count == capture->capacity) {
        size_t capacity = capture->capacity ? capture->capacity * 2 : 32;
        if (capacity < capture->capacity ||
            capacity > ((size_t)-1) / sizeof(*capture->items)) {
            capture->failed = 1;
            return 0;
        }
        CapturedSymbol *items = realloc(capture->items, capacity * sizeof(*items));
        if (!items) {
            capture->failed = 1;
            return 0;
        }
        capture->items = items;
        capture->capacity = capacity;
    }
    CapturedSymbol entry = {0};
    entry.symbol.kind = copy_text(kind);
    entry.symbol.name = copy_text(name ? name : "");
    entry.symbol.type = copy_text(type ? type : "");
    entry.symbol.owner = copy_text(owner ? owner : "");
    entry.symbol.path = copy_text(token.path ? token.path : "");
    if (!entry.symbol.kind || !entry.symbol.name || !entry.symbol.type ||
        !entry.symbol.owner || !entry.symbol.path) {
        free(entry.symbol.kind); free(entry.symbol.name); free(entry.symbol.type);
        free(entry.symbol.owner); free(entry.symbol.path);
        capture->failed = 1;
        return 0;
    }
    entry.symbol.line = (size_t)token.line;
    entry.symbol.begin = token.range.begin;
    entry.symbol.end = token.range.end;
    entry.target = target;
    entry.target_kind = target_kind;
    capture->items[capture->count++] = entry;
    return 1;
}

static int event_record(void *context, int kind, const Token *token, Type type,
                        const void *target, const void *owner) {
    AnalysisCapture *capture = context;
    if (!capture || !token || !target || !token->path || !token->path[0] ||
        token->range.begin == token->range.end)
        return 0;
    for (size_t i = 0; i < capture->events.count; ++i) {
        const AnalysisEvent *old = &capture->events.items[i];
        if (old->kind == kind && old->target == target &&
            old->owner == owner && old->type == type &&
            old->token.range.begin == token->range.begin &&
            old->token.range.end == token->range.end &&
            old->token.path && !strcmp(old->token.path, token->path))
            return 0;
    }
    if (capture->events.count == capture->events.capacity) {
        size_t capacity = capture->events.capacity ? capture->events.capacity * 2 : 64;
        AnalysisEvent *items = realloc(capture->events.items,
                                       capacity * sizeof(*items));
        if (!items) {
            capture->events.failed = 1;
            return 0;
        }
        capture->events.items = items;
        capture->events.capacity = capacity;
    }
    capture->events.items[capture->events.count++] =
        (AnalysisEvent){kind, *token, type, target, owner};
    return 0;
}

static int symbol_order(const void *left, const void *right) {
    const MeoAnalysisSymbol *a = &((const CapturedSymbol *)left)->symbol;
    const MeoAnalysisSymbol *b = &((const CapturedSymbol *)right)->symbol;
    int order = strcmp(a->kind, b->kind);
    if (order) return order;
    order = strcmp(a->path, b->path);
    if (order) return order;
    if (a->line != b->line) return a->line < b->line ? -1 : 1;
    order = strcmp(a->name, b->name);
    if (order) return order;
    return strcmp(a->type, b->type);
}

static size_t source_id_for_path(const MeoSource *sources, size_t count,
                                 const char *path) {
    if (!sources || !path) return (size_t)-1;
    for (size_t i = 0; i < count; ++i)
        if (sources[i].path && !strcmp(sources[i].path, path))
            return i;
    return (size_t)-1;
}

static int event_target_kind(int kind) {
    switch (kind) {
    case MEO_SEMANTIC_LOCAL_REFERENCE: return ANALYSIS_TARGET_LOCAL;
    case MEO_SEMANTIC_FIELD_REFERENCE: return ANALYSIS_TARGET_FIELD;
    case MEO_SEMANTIC_FUNCTION_REFERENCE: return ANALYSIS_TARGET_FUNCTION;
    case MEO_SEMANTIC_CLASS_REFERENCE: return ANALYSIS_TARGET_CLASS;
    case MEO_SEMANTIC_STRUCT_REFERENCE: return ANALYSIS_TARGET_STRUCT;
    case MEO_SEMANTIC_ENUM_MEMBER_REFERENCE: return ANALYSIS_TARGET_ENUM_MEMBER;
    default: return ANALYSIS_TARGET_NONE;
    }
}

static size_t captured_target_index(const AnalysisCapture *capture,
                                    const void *target, int target_kind) {
    for (size_t i = 0; i < capture->symbols.count; ++i)
        if (capture->symbols.items[i].target == target &&
            capture->symbols.items[i].target_kind == target_kind)
            return i;
    return capture->symbols.count;
}

static int occurrence_same(const MeoAnalysisOccurrence *a,
                           const MeoAnalysisOccurrence *b) {
    if (a->begin != b->begin || a->end != b->end || a->role != b->role ||
        a->symbol_index != b->symbol_index || strcmp(a->path, b->path))
        return 0;
    const char *ta = a->resolved_type ? a->resolved_type : "";
    const char *tb = b->resolved_type ? b->resolved_type : "";
    return !strcmp(ta, tb);
}

static int occurrence_order(const void *left, const void *right);

static int capture_function_symbol(SymbolCapture *symbols, Function *function) {
    if (!function)
        return 1;
    for (size_t i = 0; i < symbols->count; ++i)
        if (symbols->items[i].target == function &&
            symbols->items[i].target_kind == ANALYSIS_TARGET_FUNCTION)
            return 1;
    const char *kind = function->task_body ? "task" :
                       function->isolate_body ? "isolate" :
                       function->external ? "external" :
                       function->owner || function->struct_owner ? "method" : "function";
    const char *owner = function->owner ? function->owner->name.text :
                        function->struct_owner ? function->struct_owner->name.text : "";
    return symbol_add(symbols, kind, function->name.text, type_name(function->type),
                      owner, function->name, function, ANALYSIS_TARGET_FUNCTION);
}

static int build_occurrences(AnalysisCapture *capture, MeoAnalysisResult *result) {
    size_t maximum = capture->symbols.count + capture->events.count;
    MeoAnalysisOccurrence *items = maximum ?
        calloc(maximum, sizeof(*items)) : NULL;
    if (maximum && !items)
        return 0;
    size_t used = 0;
    for (size_t i = 0; i < capture->symbols.count; ++i) {
        const CapturedSymbol *captured = &capture->symbols.items[i];
        const MeoAnalysisSymbol *symbol = &captured->symbol;
        if (!symbol->path || !symbol->path[0])
            continue;
        size_t source_id = source_id_for_path(capture->sources,
                                              capture->source_count, symbol->path);
        if (source_id == (size_t)-1)
            continue;
        MeoAnalysisOccurrence *occurrence = &items[used];
        occurrence->source_id = source_id;
        occurrence->begin = symbol->begin;
        occurrence->end = symbol->end;
        occurrence->symbol_index = i;
        occurrence->role = MEO_ANALYSIS_OCCURRENCE_DECLARATION;
        occurrence->path = copy_text(symbol->path);
        occurrence->resolved_type = copy_text(symbol->type ? symbol->type : "");
        if (!occurrence->path || !occurrence->resolved_type) {
            free(occurrence->path);
            free(occurrence->resolved_type);
            goto failed;
        }
        ++used;
    }
    for (size_t i = 0; i < capture->events.count; ++i) {
        const AnalysisEvent *event = &capture->events.items[i];
        int target_kind = event_target_kind(event->kind);
        if (!target_kind)
            continue;
        size_t symbol_index = captured_target_index(capture, event->target,
                                                    target_kind);
        if (symbol_index == capture->symbols.count)
            continue;
        const MeoAnalysisSymbol *target = &capture->symbols.items[symbol_index].symbol;
        if (target->path && event->token.path &&
            !strcmp(target->path, event->token.path) &&
            target->begin == event->token.range.begin &&
            target->end == event->token.range.end)
            continue;
        if (!event->token.path || !event->token.path[0])
            continue;
        size_t source_id = source_id_for_path(capture->sources,
                                              capture->source_count,
                                              event->token.path);
        if (source_id == (size_t)-1)
            continue;
        MeoAnalysisOccurrence *occurrence = &items[used];
        occurrence->source_id = source_id;
        occurrence->begin = event->token.range.begin;
        occurrence->end = event->token.range.end;
        occurrence->symbol_index = symbol_index;
        occurrence->role = MEO_ANALYSIS_OCCURRENCE_REFERENCE;
        const char *type = event->type != INVALID ? type_name(event->type) :
            capture->symbols.items[symbol_index].symbol.type;
        occurrence->path = copy_text(event->token.path);
        occurrence->resolved_type = copy_text(type ? type : "");
        if (!occurrence->path || !occurrence->resolved_type) {
            free(occurrence->path);
            free(occurrence->resolved_type);
            goto failed;
        }
        ++used;
    }
    if (used > 1)
        qsort(items, used, sizeof(*items), occurrence_order);
    size_t kept = 0;
    for (size_t i = 0; i < used; ++i) {
        if (kept && occurrence_same(&items[kept - 1], &items[i])) {
            free(items[i].path);
            free(items[i].resolved_type);
            continue;
        }
        if (kept != i)
            items[kept] = items[i];
        ++kept;
    }
    result->occurrences = items;
    result->occurrence_count = kept;
    result->occurrences_truncated = 0;
    return 1;
failed:
    for (size_t i = 0; i < used; ++i) {
        free(items[i].path);
        free(items[i].resolved_type);
    }
    free(items);
    return 0;
}

static int capture_symbols(void *data) {
    AnalysisCapture *capture = data;
    SymbolCapture *symbols = &capture->symbols;
    if (capture->events.failed)
        return 0;
    for (Function *function = meo_context->functions; function; function = function->next) {
        if (!capture_function_symbol(symbols, function))
            return 0;
    }
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next) {
        if (!symbol_add(symbols, class_type->interface_type ? "interface" : "class",
                        class_type->name.text, class_type->name.text, "",
                        class_type->name, class_type, ANALYSIS_TARGET_CLASS))
            return 0;
        for (int is_static = 0; is_static < 2; ++is_static)
            for (Binding *field = is_static ? class_type->static_fields : class_type->fields;
                 field; field = field->next) {
                Token token = field->declaration.text ? field->declaration : class_type->name;
                if (!symbol_add(symbols, "field", field->name, type_name(field->type),
                                class_type->name.text, token, field,
                                ANALYSIS_TARGET_FIELD))
                    return 0;
            }
        if (!capture_function_symbol(symbols, class_type->constructor))
            return 0;
        for (Function *method = class_type->methods; method; method = method->next)
            if (!capture_function_symbol(symbols, method))
                return 0;
    }
    for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
        const char *kind = structure->enum_type ? "enum" :
                           structure->flags_type ? "flags" : "struct";
        if (!symbol_add(symbols, kind, structure->name.text, type_name(structure->type),
                        "", structure->name, structure, ANALYSIS_TARGET_STRUCT))
            return 0;
        for (Binding *field = structure->fields; field; field = field->next) {
            Token token = field->declaration.text ? field->declaration : structure->name;
            if (!symbol_add(symbols, "field", field->name, type_name(field->type),
                            structure->name.text, token, field,
                            ANALYSIS_TARGET_FIELD))
                return 0;
        }
        for (EnumMember *member = structure->enum_members; member; member = member->next)
            if (member->name.text && member->name.path &&
                member->name.path[0] &&
                !symbol_add(symbols, "enum_member", member->name.text,
                            type_name(structure->type), structure->name.text,
                            member->name, member, ANALYSIS_TARGET_ENUM_MEMBER))
                return 0;
        if (!capture_function_symbol(symbols, structure->constructor))
            return 0;
        for (Function *method = structure->methods; method; method = method->next)
            if (!capture_function_symbol(symbols, method))
                return 0;
    }
    for (size_t i = 0; i < capture->events.count; ++i) {
        const AnalysisEvent *event = &capture->events.items[i];
        if (event->kind != MEO_SEMANTIC_LOCAL_DECLARATION &&
            event->kind != MEO_SEMANTIC_PARAMETER_DECLARATION)
            continue;
        const Function *owner = event->owner;
        const char *owner_name = owner ? owner->name.text : "";
        const char *kind = event->kind == MEO_SEMANTIC_PARAMETER_DECLARATION ?
            "parameter" : "local";
        if (!symbol_add(symbols, kind, event->token.text, type_name(event->type),
                        owner_name, event->token, event->target,
                        ANALYSIS_TARGET_LOCAL))
            return 0;
    }
    if (symbols->count > 1)
        qsort(symbols->items, symbols->count, sizeof(*symbols->items), symbol_order);
    if (!build_occurrences(capture, capture->result))
        return 0;
    if (symbols->count) {
        capture->result->symbols = calloc(symbols->count,
                                          sizeof(*capture->result->symbols));
        if (!capture->result->symbols) {
            meo_analysis_result_destroy(capture->result);
            return 0;
        }
        capture->result->symbol_count = symbols->count;
        for (size_t i = 0; i < symbols->count; ++i)
            capture->result->symbols[i] = symbols->items[i].symbol;
    }
    free(symbols->items);
    symbols->items = NULL;
    symbols->count = 0;
    symbols->capacity = 0;
    return !symbols->failed && !capture->events.failed;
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

static void release_captured_symbols(SymbolCapture *capture) {
    if (capture->items) {
        for (size_t i = 0; i < capture->count; ++i)
            release_symbols(&capture->items[i].symbol, 1);
        free(capture->items);
    }
    capture->items = NULL;
    capture->count = capture->capacity = 0;
}

void meo_analysis_result_destroy(MeoAnalysisResult *result) {
    if (!result) return;
    for (size_t i = 0; i < result->occurrence_count; ++i) {
        free(result->occurrences[i].path);
        free(result->occurrences[i].resolved_type);
    }
    for (size_t i = 0; i < result->diagnostic_count; ++i) {
        free(result->diagnostics[i].primary.path);
        free(result->diagnostics[i].declaration.path);
        free(result->diagnostics[i].origin.path);
    }
    release_symbols(result->symbols, result->symbol_count);
    free(result->occurrences);
    memset(result, 0, sizeof(*result));
}

static int occurrence_order(const void *left, const void *right) {
    const MeoAnalysisOccurrence *a = left, *b = right;
    int order = strcmp(a->path, b->path);
    if (order) return order;
    if (a->begin != b->begin) return a->begin < b->begin ? -1 : 1;
    if (a->end != b->end) return a->end < b->end ? -1 : 1;
    if (a->role != b->role) return a->role < b->role ? -1 : 1;
    if (a->symbol_index != b->symbol_index)
        return a->symbol_index < b->symbol_index ? -1 : 1;
    const char *ta = a->resolved_type ? a->resolved_type : "";
    const char *tb = b->resolved_type ? b->resolved_type : "";
    return strcmp(ta, tb);
}

static void release_diagnostic(MeoAnalysisDiagnostic *diagnostic) {
    free(diagnostic->primary.path);
    free(diagnostic->declaration.path);
    free(diagnostic->origin.path);
    diagnostic->primary.path = NULL;
    diagnostic->declaration.path = NULL;
    diagnostic->origin.path = NULL;
}

static int copy_diagnostics(MeoAnalysisResult *result, const DiagnosticReport *report) {
    result->diagnostic_count = 0;
    result->diagnostics_truncated = report->limit_reached;
    for (size_t i = 0; i < report->count && i < 16; ++i) {
        const Diagnostic *from = &report->entries[i];
        MeoAnalysisDiagnostic *to = &result->diagnostics[i];
        to->id = from->id;
        to->severity = (int)from->severity;
        to->legacy_line = from->legacy_line;
        to->truncated = from->truncated;
        to->primary.source_id = from->primary.source_id;
        to->primary.begin = from->primary.begin;
        to->primary.end = from->primary.end;
        to->declaration.source_id = from->declaration.source_id;
        to->declaration.begin = from->declaration.begin;
        to->declaration.end = from->declaration.end;
        to->origin.source_id = from->origin.source_id;
        to->origin.begin = from->origin.begin;
        to->origin.end = from->origin.end;
        to->primary.path = copy_text(from->primary.path);
        to->declaration.path = copy_text(from->declaration.path);
        to->origin.path = copy_text(from->origin.path);
        if (!to->primary.path || !to->declaration.path || !to->origin.path) {
            release_diagnostic(to);
            return 0;
        }
        memcpy(to->message, from->message, sizeof(to->message));
        result->diagnostic_count = i + 1;
    }
    return 1;
}

const char *meo_analysis_override_text(const MeoAnalysisContext *context,
                                       const char *path) {
    if (!context || !path)
        return NULL;
    for (const AnalysisSourceOverride *override = context->overrides;
         override; override = override->next)
        if (!strcmp(override->path, path))
            return override->text;
    return NULL;
}

int meo_analysis_analyze_query(MeoAnalysisContext *context,
                               const MeoAnalysisQuery *query,
                               MeoAnalysisResult *result) {
    const MeoSource *sources = query ? query->sources : NULL;
    size_t count = query ? query->count : 0;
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
    AnalysisCapture capture = {0};
    capture.result = result;
    capture.sources = sources;
    capture.source_count = count;
    SemanticObserver observer = {.context = &capture, .event = event_record};
    MeoSourceBuild build = {
        .sources = merged,
        .count = count,
        .disabled_features = query ? query->disabled_features : 0,
        .allow_non_entry_main = query ? query->allow_non_entry_main : 0,
        .entry_package = query ? query->entry_package : NULL,
        .readiness = query ? query->readiness : NULL,
        .module_context = query ? query->package_context : NULL,
        .inline_provider = query ? query->inline_provider : NULL,
        .load_source = query ? query->load_source : NULL,
        .load_default_binding = query ? query->load_default_binding : NULL,
    };
    int accepted = compiler_check_source_build_with_package(
        &build, &report, capture_symbols, &capture, &observer,
        query ? query->resolve_package : NULL,
        query ? query->load_module : NULL,
        query ? query->package_context : NULL);
    if (!copy_diagnostics(result, &report)) {
        meo_analysis_result_destroy(result);
        free(capture.events.items);
        free(merged);
        return 0;
    }
    result->success = accepted && !report.count &&
        !capture.symbols.failed && !capture.events.failed;
    if (!result->success) {
        release_captured_symbols(&capture.symbols);
    }
    free(capture.events.items);
    free(merged);
    return accepted || report.count ? 1 : 0;
}

int meo_analysis_analyze(MeoAnalysisContext *context, const MeoSource *sources,
                         size_t count, MeoAnalysisResult *result) {
    MeoAnalysisQuery query = {.sources = sources, .count = count};
    return meo_analysis_analyze_query(context, &query, result);
}
