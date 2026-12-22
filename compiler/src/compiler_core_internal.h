#ifndef VO4_COMPILER_CORE_INTERNAL_H
#define VO4_COMPILER_CORE_INTERNAL_H

#include "compiler.h"
#include "compiler_internal.h"

extern const char *(*compiler_readiness)(void *, const void *, const char *);
void compiler_reset_modules(Vo4ResolvePackage resolver, void *context, int installed_providers);
SourceUnit *compiler_load_modules(const Vo4Source *sources, size_t count,
                                  Vo4LoadModule load_module, Vo4LoadScopedModule load_scoped,
                                  const void *entry_package, void *context);
Module *compiler_parse_source(Vo4Source source, Module *expected, int check_directory,
                              const void *package);

#endif
