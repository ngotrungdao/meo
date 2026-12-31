#include "parser_internal.h"

/* Bind only a declaration's category before any file's bodies are parsed.
   Signatures, visibility diagnostics and duplicate checks still belong to
   the declaration pass. Tokens inside bodies or strings are never headers. */
void parser_predeclare_callables(Parser parser) {
    if (!equal(parser.token.text, "alias") && !strstr(parser.rest, "alias")) return;
    unsigned depth = 0;
    while (parser.token.kind != END) {
        if (!depth) {
            Parser probe = parser;
            int exported = equal(probe.token.text, "public");
            if (exported && !advance_header(&probe)) return;
            if (equal(probe.token.text, "alias")) {
                if (!advance_header(&probe)) return;
                if (probe.token.kind != NAME) return;
                Token name = probe.token;
                if (!advance_header(&probe)) return;
                if (equal(probe.token.text, "=")) {
                    StructType *type = intern_struct(name);
                    if (!type->defined && !type->callable_type) {
                        type->callable_type = type->managed = 1;
                        type->exported = exported;
                    }
                }
            }
        }
        if (equal(parser.token.text, "{")) ++depth;
        else if (equal(parser.token.text, "}") && depth) --depth;
        if (!advance_header(&parser)) return;
    }
}

static void check_import_binding(SourceUnit *unit, Token binding) {
    if (imported_module(unit, binding.text) || selective_module(unit, binding.text)) {
        locate(binding);
        fail("duplicate import binding '%s'", binding.text);
    }
}

void parser_headers(Parser *p) {
    Token name = {NAME, "", 1, p->path, p->unit};
    name.range.file = p->file;
    if (take(p, "module")) {
        name = parser_name(p, 0);
        require(p, ";");
    }
    p->unit->module = module_named(name);
    while (take(p, "import")) {
        Token import_name = parser_name(p, 0);
        int builtin = equal(import_name.text, "builtin") && take(p, ".");
        int standard = !builtin && equal(import_name.text, "std") && take(p, ".");
        if (builtin || standard)
            import_name = parser_name(p, 0);
        if (!name.text[0] && !standard)
            fail("import requires a module declaration");
        Module *target = builtin || standard ? module_standard(import_name, builtin) :
                                               module_import(import_name);
        if (target == p->unit->module) {
            locate(import_name);
            fail("module '%s' cannot import itself", name.text);
        }
        ModuleImport *entry = allocate(sizeof(*entry));
        entry->name = import_name;
        entry->module = target;
        entry->next = p->unit->imports;
        p->unit->imports = entry;
        if (take(p, "{")) {
            ImportSelection **tail = &entry->selections;
            for (;;) {
                Token selection = parser_symbol(p);
                check_import_binding(p->unit, selection);
                *tail = allocate(sizeof(**tail));
                (*tail)->name = selection;
                tail = &(*tail)->next;
                if (take(p, "}"))
                    break;
                require(p, ",");
                if (take(p, "}"))
                    break;
            }
        } else {
            entry->explicit_alias = take(p, "as");
            Token qualifier = entry->explicit_alias ? parser_name(p, 0) : import_name;
            check_import_binding(p->unit, qualifier);
            entry->qualifier = qualifier.text;
            if (entry->explicit_alias)
                semantic_observe(MEO_SEMANTIC_ALIAS_DECLARATION, &qualifier, INVALID, entry, NULL);
        }
        require(p, ";");
    }
}

