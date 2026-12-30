#include "parser_internal.h"

static void ensure_builtin_exception(const char *text) {
    Token name = {NAME, text, 0, NULL, NULL, NULL, NULL};
    StructType *exception = find_struct(name);
    if (exception)
        return;
    exception = intern_struct(name);
    exception->name = name;
    exception->defined = 1;
    exception->exception_type = 1;
    exception->exported = 1;
}

void parse_program(Parser *p) {
    advance(p);
    parser_headers(p);
    parser_declarations(p);
}

void parser_declarations(Parser *p) {
    Token status_name = {NAME, "ChannelStatus"};
    if (!find_struct(status_name)) {
        StructType *status = intern_struct(status_name);
        status->defined = status->exported = status->enum_type = 1;
        status->enum_backing = ENUM_I32;
        EnumMember **tail = &status->enum_members;
        const char *names[] = {"Sent", "Received", "Full", "Empty", "Closed", "Expired", "TooLarge"};
        for (unsigned i = 0; i < sizeof(names) / sizeof(*names); ++i) {
            *tail = allocate(sizeof(**tail));
            (*tail)->name = (Token){NAME, names[i]};
            (*tail)->value = i;
            tail = &(*tail)->next;
        }
    }
    ensure_builtin_exception("EnumConversionError");
    ensure_builtin_exception("ConversionError");
    ensure_builtin_exception("InvalidCastException");
    ensure_builtin_exception("TaskCancelledException");
    ensure_builtin_exception("TaskResultCopyException");
    ensure_builtin_exception("IsolateException");
    ensure_builtin_exception("IsolateCancelledException");
    ensure_builtin_exception("CircularInitializationException");
    ensure_builtin_exception("InitializationException");
    ensure_builtin_exception("OutOfMemoryException");
    Function **tail = &meo_context->functions;
    Class **class_tail = &meo_context->classes;
    while (*tail)
        tail = &(*tail)->next;
    Module *module = p->unit->module;
    while (p->token.kind != END) {
        /* The header pass has already bound this module-level declaration. */
        if (module->ready_begin == p->rest && module->ready_origin.unit == p->unit) {
            p->rest = module->ready_end;
            p->line = module->ready_end_line;
            advance(p);
            continue;
        }
        int exported = take(p, "public");
        Token *final_site = parser_final(p);
        if (final_site) {
            /* A private implementation detail for the existing declaration
               index. Only value reads can reference this zero-argument body. */
            Function *f = *tail = allocate(sizeof(*f));
            f->type = parser_type(p);
            f->name = parser_name(p, 1);
            f->exported = exported;
            f->module_final = final_site;
            f->name.final_decl = 1;
            meo_context->has_module_finals = 1;
            require_visible(f->name, exported);
            require(p, "=");
            Statement *s = f->body = allocate(sizeof(*s));
            s->kind = RETURN;
            s->token = f->name;
            s->value = parse_expression(p, 1, 0);
            s->range = s->value->range;
            require(p, ";");
            tail = &f->next;
            continue;
        }
        int c_export = take(p, "export");
        if (c_export) {
            require(p, "\"C\"");
            if (parser_starts_generic(p))
                fail("C exports cannot be generic");
            *tail = parser_c_export_function(p);
            (*tail)->exported = exported;
            (*tail)->c_export = 1;
            if (!parser_portable_c_name((*tail)->name.text)) {
                locate((*tail)->name);
                fail("C export name '%s' must be a portable C identifier", (*tail)->name.text);
            }
            require_visible((*tail)->name, exported);
            tail = &(*tail)->next;
            continue;
        }
        if (take(p, "extern")) {
            if (exported)
                fail("external functions are private to their module");
            Parser probe = *p;
            if (take(&probe, "\"C\"") && equal(probe.token.text, "struct")) {
                parser_native_struct(p);
                continue;
            }
            *tail = parser_external(p);
            tail = &(*tail)->next;
            continue;
        }
        if (take(p, "exception")) {
            parser_exception(p, exported);
            continue;
        }
        if (take(p, "enum")) {
            parser_enum(p, exported, 0);
            continue;
        }
        if (take(p, "flags")) {
            parser_enum(p, exported, 1);
            continue;
        }
        if (take(p, "record")) {
            parser_record(p, exported);
            continue;
        }
        if (equal(p->token.text, "struct")) {
            locate(p->token);
            fail("ordinary structs have been removed. Declare a class and choose explicit ownership");
        }
        if (take(p, "alias")) {
            parser_callable_alias(p, exported);
            continue;
        }
        /* Keep noncopyable available as an ordinary identifier elsewhere. */
        int abstract_class = take(p, "abstract");
        int noncopyable = 0;
        if (equal(p->token.text, "noncopyable")) {
            Parser probe = *p;
            advance(&probe);
            int trailing_abstract = !abstract_class && take(&probe, "abstract");
            if (equal(probe.token.text, "class")) {
                noncopyable = 1;
                abstract_class |= trailing_abstract;
                *p = probe;
            }
        }
        if (abstract_class || equal(p->token.text, "class")) {
            require(p, "class");
            Token name = parser_name(p, 0);
            require_visible(name, exported);
            if (equal(p->token.text, "<")) {
                parser_generic_class(p, name, exported, 0, abstract_class, noncopyable);
                continue;
            }
            if (parser_find_generic_class(name))
                fail("duplicate class '%s'", name.text);
            Class *class_type = allocate(sizeof(*class_type));
            class_type->name = name;
            class_type->abstract_class = abstract_class;
            class_type->noncopyable = noncopyable;
            class_type->exported = exported;
            parser_class_body(p, class_type);
            while (*class_tail)
                class_tail = &(*class_tail)->next;
            *class_tail = class_type;
            class_tail = &class_type->next;
            continue;
        }
        if (take(p, "interface")) {
            Token name = parser_name(p, 0);
            require_visible(name, exported);
            if (equal(p->token.text, "<")) {
                parser_generic_class(p, name, exported, 1, 0, 0);
                continue;
            }
            if (parser_find_generic_class(name))
                fail("duplicate interface '%s'", name.text);
            while (*class_tail)
                class_tail = &(*class_tail)->next;
            *class_tail = allocate(sizeof(**class_tail));
            (*class_tail)->name = name;
            (*class_tail)->exported = exported;
            parser_interface_body(p, *class_tail);
            class_tail = &(*class_tail)->next;
            continue;
        }
        if (parser_starts_generic(p)) {
            parser_generic(p, exported, NULL, 0, 0);
            continue;
        }
        *tail = parser_top_level_function(p);
        (*tail)->exported = exported;
        require_visible((*tail)->name, exported);
        tail = &(*tail)->next;
    }
}
