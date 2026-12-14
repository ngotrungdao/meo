#include "parser_internal.h"

static void check_import_binding(SourceUnit *unit, Token binding) {
    if (imported_module(unit, binding.text) || selective_module(unit, binding.text)) {
        locate(binding);
        fail("duplicate import binding '%s'", binding.text);
    }
}

void parser_headers(Parser *p) {
    Token name = {NAME, "", 1, p->path, p->unit};
    if (take(p, "module")) {
        name = parser_name(p, 0);
        require(p, ";");
    }
    p->unit->module = module_named(name);
    while (take(p, "import")) {
        Token import_name = parser_name(p, 0);
        int builtin = 0;
        if (equal(import_name.text, "builtin") && take(p, ".")) {
            import_name = parser_name(p, 0);
            builtin = 1;
        }
        if (!name.text[0])
            fail("import requires a module declaration");
        if (!builtin && equal(import_name.text, name.text))
            fail("module '%s' cannot import itself", name.text);
        ModuleImport *entry = allocate(sizeof(*entry));
        entry->name = import_name;
        entry->module = builtin ? module_builtin(import_name) : module_import(import_name);
        entry->next = p->unit->imports;
        p->unit->imports = entry;
        if (take(p, "{")) {
            ImportSelection **tail = &entry->selections;
            for (;;) {
                Token selection = parser_name(p, 0);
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
            Token qualifier = take(p, "as") ? parser_name(p, 0) : import_name;
            check_import_binding(p->unit, qualifier);
            entry->qualifier = qualifier.text;
        }
        require(p, ";");
    }
}

