#include "compiler_core_internal.h"
#include <limits.h>
#include <string.h>

static Module *modules;
static SourceUnit *units;
static Vo4ResolvePackage package_resolver;
static void *package_context;
static unsigned module_scope_count;
static char filesystem_package, native_package, console_package, process_package, net_package;

static Module *module_in_package(Token name, const void *package) {
    for (Module *module = modules; module; module = module->next)
        if (module->package == package && equal(module->name, name.text))
            return module;
    Module *module = allocate(sizeof(*module));
    module->name = name.text;
    module->first_use = name;
    module->package = package;
    if (package_resolver) {
        if (module_scope_count == UINT_MAX)
            fail("too many package-scoped modules");
        module->scope_id = ++module_scope_count;
    }
    module->next = modules;
    modules = module;
    return module;
}

Module *module_named(Token name) {
    return module_in_package(name, name.unit ? name.unit->package : NULL);
}

Module *module_import(Token name) {
    const void *package = name.unit ? name.unit->package : NULL;
    if (package_resolver) {
        package = package_resolver(package_context, package, name.text);
        if (!package) {
            locate(name);
            fail("could not resolve module '%s'", name.text);
        }
    }
    return module_in_package(name, package);
}

Module *module_builtin(Token name) {
    const void *package;
    if ((equal(name.text, "filesystem") && (vo4_disabled_features & VO4_DISABLE_FILESYSTEM)) ||
        (equal(name.text, "process") && (vo4_disabled_features & VO4_DISABLE_PROCESS))) {
        locate(name);
        fail("builtin.%s is not supported on this platform", name.text);
    }
    if (equal(name.text, "filesystem"))
        package = &filesystem_package;
    else if (equal(name.text, "native"))
        package = &native_package;
    else if (equal(name.text, "console"))
        package = &console_package;
    else if (equal(name.text, "process"))
        package = &process_package;
    else if (equal(name.text, "net"))
        package = &net_package;
    else {
        locate(name);
        fail("unknown built-in module '%s'", name.text);
        return NULL;
    }
    Module *module = module_in_package(name, package);
    if (!module->scope_id) {
        if (module_scope_count == UINT_MAX)
            fail("too many package-scoped modules");
        module->scope_id = ++module_scope_count;
    }
    return module;
}

int is_builtin_net_module(Module *module) {
    return module && module->package == &net_package;
}

int is_builtin_process_module(Module *module) {
    return module && module->package == &process_package;
}

int is_builtin_native_module(Module *module) {
    return module && module->package == &native_package;
}

Module *imported_module(SourceUnit *unit, const char *name) {
    for (ModuleImport *entry = unit ? unit->imports : NULL; entry; entry = entry->next)
        if (entry->qualifier && equal(entry->qualifier, name))
            return entry->module;
    return NULL;
}

Module *selective_module(SourceUnit *unit, const char *name) {
    for (ModuleImport *entry = unit ? unit->imports : NULL; entry; entry = entry->next)
        for (ImportSelection *selection = entry->selections; selection; selection = selection->next)
            if (equal(selection->name.text, name))
                return entry->module;
    return NULL;
}

Module *token_module(Token token) {
    return token.qualified ? token.qualified : token.unit ? token.unit->module : entry_module;
}

void require_visible(Token use, int exported) {
    if (exported && use.text[0] == '_') {
        locate(use);
        fail("private name '%s' cannot be public", use.text);
    }
    if (use.qualified && !exported) {
        locate(use);
        fail("'%s.%s' is private to module '%s'", use.qualified->name, use.text, use.qualified->name);
    }
}

static void validate_directory(SourceUnit *unit) {
    const char *begin = unit->path, *folder = begin, *end = begin;
    for (const char *cursor = begin; *cursor; ++cursor) {
        if (*cursor == '/' || *cursor == '\\') {
            folder = end == begin ? begin : end + 1;
            end = cursor;
        }
    }
    size_t length = (size_t)(end - folder);
    if (length != strlen(unit->module->name) || strncmp(folder, unit->module->name, length))
        fail("module '%s' must match its source directory", unit->module->name);
}

Module *compiler_parse_source(Vo4Source source, Module *expected, int check_directory,
                              const void *package) {
    for (SourceUnit *unit = units; unit; unit = unit->next)
        if (unit->package == package && equal(unit->path, source.path)) {
            if (expected && unit->module != expected) {
                locate((Token){END, "", 1, source.path});
                fail("expected module '%s', got '%s'", expected->name, unit->module->name);
            }
            return unit->module;
        }
    SourceUnit *unit = allocate(sizeof(*unit));
    unit->path = source.path;
    unit->package = package;
    unit->next = units;
    units = unit;
    Parser parser = {.rest = source.text, .line = 1, .path = source.path, .unit = unit};
    locate((Token){END, "", 1, source.path});
    if (!valid_utf8((const unsigned char *)parser.rest))
        fail("source must be valid UTF-8");
    if (strncmp(parser.rest, "\xef\xbb\xbf", 3) == 0)
        parser.rest += 3;
    parse_program(&parser);
    locate((Token){END, "", 1, source.path});
    if (package_resolver && !unit->module->name[0])
        fail("package source requires a module declaration");
    if (expected && unit->module != expected)
        fail("expected module '%s', got '%s'", expected->name, unit->module->name);
    if (check_directory && unit->module->name[0])
        validate_directory(unit);
    return unit->module;
}

static void check_import_cycles(void) {
    int changed;
    do {
        changed = 0;
        for (Module *module = modules; module; module = module->next) {
            if (module->resolved)
                continue;
            int ready = 1;
            for (SourceUnit *unit = units; unit && ready; unit = unit->next) {
                if (unit->module == module)
                    for (ModuleImport *edge = unit->imports; edge; edge = edge->next)
                        if (!edge->module->resolved) {
                            ready = 0;
                            break;
                        }
            }
            if (ready) {
                module->resolved = 1;
                changed = 1;
            }
        }
    } while (changed);
    for (Module *module = modules; module; module = module->next)
        if (!module->resolved) {
            locate(module->first_use);
            fail("circular import involving module '%s'", module->name);
        }
}

void compiler_reset_modules(Vo4ResolvePackage resolver, void *context) {
    modules = NULL;
    units = NULL;
    package_resolver = resolver;
    package_context = context;
    module_scope_count = 0;
}

SourceUnit *compiler_load_modules(const Vo4Source *sources, size_t count,
                                  Vo4LoadModule load_module, Vo4LoadScopedModule load_scoped,
                                  const void *entry_package, void *context) {
    for (size_t i = 0; i < count; i++)
        entry_module = compiler_parse_source(sources[i], entry_module, load_module != NULL || load_scoped != NULL,
                                             entry_package);
    entry_module->loaded = !entry_module->name[0] || (!load_module && !load_scoped);
    for (;;) {
        Module *module = modules;
        while (module && module->loaded)
            module = module->next;
        if (!module)
            break;
        if (module->package == &filesystem_package) {
            module->loaded = 1;
            compiler_install_filesystem(module, &filesystem_package);
            continue;
        }
        if (module->package == &native_package) {
            module->loaded = 1;
            compiler_install_native(module, &native_package);
            continue;
        }
        if (module->package == &console_package) {
            module->loaded = 1;
            compiler_install_console(module, &console_package);
            continue;
        }
        if (module->package == &net_package) {
            module->loaded = 1;
            compiler_install_net(module, &net_package);
            continue;
        }
        if (module->package == &process_package) {
            module->loaded = 1;
            compiler_install_process(module, &process_package);
            continue;
        }
        const Vo4Source *files = NULL;
        size_t file_count = 0;
        int loaded = load_scoped ? load_scoped(context, module->package, module->name, &files, &file_count) :
                     load_module ? load_module(context, module->name, &files, &file_count) : 0;
        if (!loaded || !file_count) {
            locate(module->first_use);
            fail("could not load module '%s'", module->name);
        }
        module->loaded = 1;
        for (size_t i = 0; i < file_count; i++)
            compiler_parse_source(files[i], module, 1, module->package);
    }
    check_import_cycles();
    return units;
}
