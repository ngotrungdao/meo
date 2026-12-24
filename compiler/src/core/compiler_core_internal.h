#ifndef VO4_COMPILER_CORE_INTERNAL_H
#define VO4_COMPILER_CORE_INTERNAL_H

#include "compiler.h"
#include "compiler_internal.h"

SourceUnit *compiler_load_modules(const Vo4Source *sources, size_t count,
                                  Vo4LoadModule load_module, Vo4LoadScopedModule load_scoped,
                                  const void *entry_package, void *context);
Module *compiler_parse_source(Vo4Source source, Module *expected, int check_directory,
                              const void *package);
struct Vo4SourceBuild;
int compiler_check_source_build(const struct Vo4SourceBuild *build, DiagnosticReport *report,
                                int (*capture)(void *), void *capture_context);

#endif
