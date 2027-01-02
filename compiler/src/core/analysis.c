#include "../../../driver/common/source_build.h"
#include "compiler_core_internal.h"
#include "frontend/parser_generic_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct AnalysisSourceOverride {
    char *path, *text;
    struct AnalysisSourceOverride *next;
} AnalysisSourceOverride;

struct MeoAnalysisContext {
    AnalysisSourceOverride *overrides;
    MeoCursorQuery *cursor;
};

void compiler_cursor_query(MeoAnalysisContext *context, MeoCursorQuery *query) {
    context->cursor = query;
}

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
    ANALYSIS_TARGET_ENUM_MEMBER,
    ANALYSIS_TARGET_ALIAS,
    ANALYSIS_TARGET_LABEL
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
    MeoCursorQuery *cursor;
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
    if (token.final_decl && type) {
        size_t size = strlen(type) + sizeof("final ");
        entry.symbol.type = malloc(size);
        if (entry.symbol.type) snprintf(entry.symbol.type, size, "final %s", type);
    } else entry.symbol.type = copy_text(type ? type : "");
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
    case MEO_SEMANTIC_LABEL_REFERENCE: return ANALYSIS_TARGET_LABEL;
    case MEO_SEMANTIC_ALIAS_REFERENCE: return ANALYSIS_TARGET_ALIAS;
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
    const char *kind = function->module_final ? "constant" : function->task_body ? "task" :
                       function->isolate_body ? "isolate" :
                       function->external && !function->native_alias ? "external" :
                       function->owner || function->struct_owner ? "method" : "function";
    const char *owner = function->owner ? function->owner->name.text :
                        function->struct_owner ? function->struct_owner->name.text : "";
    const char *display = type_name(function->type);
    char detail[96];
    const FinalValue *v = function->constant;
    if (function->module_final && v && !v->literal) {
        Type t = function->type;
        if (t == BOOL)
            snprintf(detail, sizeof(detail), "%s = %s", display, v->bits ? "true" : "false");
        else if (t == FLOAT || t == FLOAT32)
            snprintf(detail, sizeof(detail), "%s = %.*g", display, t == FLOAT32 ? 9 : 17, v->real);
        else if (t >= TYPE_UINT8 && t <= TYPE_UINT64)
            snprintf(detail, sizeof(detail), "%s = %llu", display, (unsigned long long)v->bits);
        else if (t >= INTEGER && t <= TYPE_INT32)
            snprintf(detail, sizeof(detail), "%s = %lld", display, (long long)(int64_t)v->bits);
        else detail[0] = 0;
        if (detail[0]) display = detail;
    }
    return symbol_add(symbols, kind, function->name.text, display,
                      owner, function->name, function, ANALYSIS_TARGET_FUNCTION);
}

static const char *reference_label(Type type, const Binding *binding);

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
        if (event->kind == MEO_SEMANTIC_FIELD_REFERENCE && event->target) {
            const Binding *field = event->target;
            type = reference_label(event->type, field);
        }
        /* Presence belongs to this read, never to the declaration. Keep the
           payload name usable in source while explaining the guarded path. */
        if (event->type != INVALID && has_nullable_storage(event->type)) {
            const char *payload = type_name(base_value_type(event->type));
            size_t size = strlen(payload) + sizeof("guarded ");
            char *label = allocate(size);
            snprintf(label, size, "guarded %s", payload);
            type = label;
        }
        occurrence->path = copy_text(event->token.path);
        if (!strncmp(target->type, "final ", 6)) type = target->type;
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

static const char *role_label(Type type, const char *name) {
    const char *role = type == WEAK ? "weak" : type == EMBEDDED ? "embed" : "own";
    size_t n = strlen(name) + strlen(role) + 2;
    char *label = allocate(n);
    snprintf(label, n, "%s %s", role, name);
    return label;
}

static const char *cursor_type(Type type, Class *owner) {
    return owner ? role_label(type, owner->name.text) : type_name(type);
}

static const char *reference_label(Type type, const Binding *binding) {
    if (binding->list_type && (type == OBJECT || type == WEAK || type == EMBEDDED))
        return role_label(type, reference_type_name(binding->class_type, binding->list_type));
    return cursor_type(type, binding->class_type);
}

static const char *cursor_parameter(TypeParameter *list, unsigned index) {
    while (list && index > 1) {
        list = list->next;
        --index;
    }
    return list && index ? list->name.text : NULL;
}

/* Display the author's actual marker, including aliases and copy
   limits. The cursor callback consumes the label within this invocation. */
static const char *cursor_binding_type(Binding *p) {
    SourceRange *span = p->type == C_REPLY ? p->reply_span : NULL;
    if (!span || !span->file || span->end <= span->begin || span->end > span->file->length)
        return reference_label(p->type, p);
    size_t length = span->end - span->begin;
    char *label = allocate(length + 1);
    memcpy(label, span->file->text + span->begin, length);
    label[length] = 0;
    return label;
}

static void cursor_callable(MeoCursorQuery *q, const char *name, const char *kind,
                            Function *fn, Binding *fields, GenericFunction *generic) {
    MeoCursorItem item = {.name = name, .kind = kind, .type = name};
    TypeParameter *types = generic ? generic->parameters : NULL;
    for (TypeParameter *p = types; p; p = p->next) {
        if (item.generic_count == MEO_CURSOR_PARAMS) return;
        item.type_names[item.generic_count++] = p->name.text;
    }
    if (fn && !fields && strcmp(kind, "constructor")) {
        const char *result = generic ? cursor_parameter(types, generic->signature.result_parameter) : NULL;
        item.type = result ? result : cursor_type(fn->type, fn->result_class);
    }
    for (Binding *p = fn ? fn->parameters : fields; p; p = p->next) {
        if (item.count == MEO_CURSOR_PARAMS) return;
        const char *type = cursor_parameter(types, p->type_parameter);
        item.parameters[item.count++] = (MeoCursorParameter){
            p->name, type ? type : cursor_binding_type(p), p->named_parameter};
    }
    q->emit(q->context, &item);
}

static void cursor_value(MeoCursorQuery *q, const char *name, const char *kind, const char *type) {
    MeoCursorItem item = {.name = name, .kind = kind, .type = type};
    q->emit(q->context, &item);
}

static int cursor_visible(Token at, Token name, int exported) {
    if (!name.unit || !name.text || !*name.text) return 0;
    Module *owner = token_module(name);
    if (at.qualified) return exported && owner == at.qualified;
    return owner == token_module(at) ||
        (exported && selective_module(at.unit, name.text) == owner);
}

static void cursor_scope(MeoCursorQuery *q, Token at) {
    if (!at.qualified) {
        for (Binding *b = meo_context->locals; b; b = b->next)
            cursor_value(q, b->name, "local", cursor_binding_type(b));
        for (ModuleImport *m = at.unit->imports; m; m = m->next)
            if (m->qualifier) cursor_value(q, m->qualifier, "module", m->name.text);
    }
    for (Function *f = meo_context->functions; f; f = f->next)
        if (!f->owner && !f->struct_owner && !f->generic_instance && !f->closure_invoke &&
            cursor_visible(at, f->name, f->exported))
            cursor_callable(q, f->name.text, "function", f, NULL, NULL);
    for (GenericFunction *g = meo_context->generics; g; g = g->next) {
        Function *f = &g->signature.function;
        if (!f->owner && !f->struct_owner && cursor_visible(at, g->name, g->exported))
            cursor_callable(q, g->name.text, "function", f, NULL, g);
    }
    for (Class *c = meo_context->classes; c; c = c->next) {
        if (c->generated_closure || c->generic_instance || !cursor_visible(at, c->name, c->exported)) continue;
        if (c->interface_type || c->abstract_class)
            cursor_value(q, c->name.text, "type", c->name.text);
        else if (!c->constructor) cursor_callable(q, c->name.text, "constructor", NULL, NULL, NULL);
        else for (Function *f = c->constructor; f; f = f->next_constructor)
            cursor_callable(q, c->name.text, "constructor", f, NULL, NULL);
    }
    for (StructType *s = meo_context->structs; s; s = s->next) {
        if (s->generic_instance || s->endpoint_message || !cursor_visible(at, s->name, s->exported)) continue;
        if (s->exception_type || s->boundary_record || (s->native_struct && !s->native_opaque))
            cursor_callable(q, s->name.text, "constructor", NULL, s->fields, NULL);
        else if (s->enum_type || s->callable_type || s->native_opaque)
            cursor_value(q, s->name.text, "type", s->name.text);
    }
    for (GenericClass *g = meo_context->generic_classes; g; g = g->next)
        if (cursor_visible(at, g->name, g->exported))
            cursor_value(q, g->name.text, "type", g->name.text);
    for (GenericAlias *g = meo_context->generic_aliases; g; g = g->next)
        if (cursor_visible(at, g->name, g->exported))
            cursor_value(q, g->name.text, "type", g->name.text);
}

static int cursor_access(Class *owner, StructType *structure, const char *name, int restricted,
                         Class *receiver, int instance) {
    return !member_access_reason(owner, structure, name, restricted) &&
           (!restricted || !instance || protected_receiver_accessible(owner, receiver));
}

static void cursor_members(MeoCursorQuery *q, Expression *call) {
    Expression *left = call->left;
    Class *owner = NULL;
    StructType *structure = NULL;
    Class *receiver = NULL;
    int constructor_this = 0;
    int is_static = left->kind == VARIABLE && !find_local(left->token.text);
    if (is_static) {
        if (call->weak_access) return;
        owner = find_class(left->token);
        structure = owner ? NULL : find_struct(left->token);
        if (left->token.qualified && !(owner ? owner->exported : structure && structure->exported)) return;
    } else {
        Binding *b = lookup_binding(left);
        Type type = b ? b->type : hint(left);
        if (type == INVALID || has_nullable_storage(type) || (type == WEAK) != call->weak_access) return;
        if (b) {
            owner = b->class_type;
            receiver = receiver_access_class(b);
            constructor_this = !receiver_allows_methods(b);
            if (call->base_call) owner = base_method_scope(b);
        }
        structure = struct_for_type(type);
        if (!owner && !structure) compiler_cursor_defaults(q, type);
    }
    if (q->constructor) {
        if (owner && !owner->abstract_class && !owner->interface_type && owner->generic_instance) {
            Function *f = owner->constructor;
            do {
                cursor_callable(q, owner->generic_instance->name.text, "constructor", f, NULL, NULL);
            } while (f && (f = f->next_constructor));
        }
        return;
    }
    for (; owner || structure; owner = owner ? owner->base : NULL) {
        Binding *fields = call->base_call ? NULL : structure ? (is_static ? NULL : structure->fields) :
                          is_static ? owner->static_fields : owner->fields;
        for (Binding *b = fields; b; b = b->next)
            if (receive_member_available(structure, b->name,
                                         left->kind == VARIABLE ? find_local(left->token.text) : NULL) &&
                cursor_access(b->declaring_class ? b->declaring_class : owner, structure,
                              b->name, b->protected_member, receiver, !is_static))
                cursor_value(q, b->name, "field", cursor_binding_type(b));
        for (Function *f = structure ? structure->methods : owner->methods; f; f = f->next)
            if (!constructor_this && !!f->static_method == is_static &&
                (!call->base_call || base_method_callable(f)) &&
                cursor_access(owner, structure, f->name.text, f->protected_member, receiver, !is_static)) {
                GenericFunction *g = meo_context->generics;
                while (g && &g->signature.function != f) g = g->next;
                cursor_callable(q, f->name.text, "method", f, NULL, g);
            }
        if (structure) break;
    }
}

static void capture_cursor(void *data, Expression *call) {
    MeoCursorQuery *q = ((AnalysisCapture *)data)->cursor;
    Token at = call->token;
    if (q->reached || !at.unit || !at.path || at.range.begin != q->offset ||
        strcmp(at.path, q->path) || strcmp(at.text, "meoEditorCursor")) return;
    q->reached = 1;
    if (call->kind == METHOD) cursor_members(q, call);
    else cursor_scope(q, at);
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
                if (!symbol_add(symbols, "field", field->name, cursor_binding_type(field),
                                class_type->name.text, token, field,
                                ANALYSIS_TARGET_FIELD))
                    return 0;
            }
        for (Function *ctor = class_type->constructor; ctor; ctor = ctor->next_constructor)
            if (!capture_function_symbol(symbols, ctor))
                return 0;
        for (Function *method = class_type->methods; method; method = method->next)
            if (!capture_function_symbol(symbols, method))
                return 0;
    }
    for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
        if (structure->endpoint_message) continue;
        /* Only explicit aliases let the editor change the local declaration
           and its references without changing an external C name. */
        const char *kind = structure->native_struct && !structure->native_alias ? "external" :
                           structure->native_struct ? "struct" :
                           structure->boundary_record ? "record" :
                           structure->exception_type ? "exception" :
                           structure->callable_type ? "alias" :
                           structure->flags_type ? "flags" : "enum";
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
        for (Function *method = structure->methods; method; method = method->next)
            if (!capture_function_symbol(symbols, method))
                return 0;
    }
    for (size_t i = 0; i < capture->events.count; ++i) {
        const AnalysisEvent *event = &capture->events.items[i];
        if (event->kind == MEO_SEMANTIC_LABEL_DECLARATION) {
            if (!symbol_add(symbols, "loop_label", event->token.text, "loop label",
                            "", event->token, event->target, ANALYSIS_TARGET_LABEL))
                return 0;
            continue;
        }
        if (event->kind == MEO_SEMANTIC_ALIAS_DECLARATION) {
            const ModuleImport *entry = event->target;
            if (!symbol_add(symbols, "module_alias", event->token.text, entry->name.text,
                            "", event->token, entry, ANALYSIS_TARGET_ALIAS))
                return 0;
            continue;
        }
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
#ifdef MEO_LSP_TEST
    if (symbols->count && getenv("MEO_LSP_FAIL_CAPTURE")) {
        symbols->failed = 1;
        return 0;
    }
#endif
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

static void release_symbol_fields(MeoAnalysisSymbol *symbol) {
    free(symbol->kind);
    free(symbol->name);
    free(symbol->type);
    free(symbol->owner);
    free(symbol->path);
}

static void release_symbols(MeoAnalysisSymbol *symbols, size_t count) {
    if (!symbols) return;
    for (size_t i = 0; i < count; ++i)
        release_symbol_fields(&symbols[i]);
    free(symbols);
}

static void release_captured_symbols(SymbolCapture *capture) {
    if (capture->items) {
        for (size_t i = 0; i < capture->count; ++i)
            release_symbol_fields(&capture->items[i].symbol);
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
    return compiler_analyze_project_query(context, query, result, 0);
}

int compiler_analyze_project_query(MeoAnalysisContext *context,
                               const MeoAnalysisQuery *query,
                               MeoAnalysisResult *result, int library) {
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
    capture.cursor = context->cursor;
    SemanticObserver observer = {.context = &capture, .event = event_record,
                                 .cursor = context->cursor ? capture_cursor : NULL};
    MeoSourceBuild build = {
        .sources = merged,
        .emit_only = library,
        .library_mode = library,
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
