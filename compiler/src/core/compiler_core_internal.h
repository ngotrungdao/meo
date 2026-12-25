#ifndef MEO_COMPILER_CORE_INTERNAL_H
#define MEO_COMPILER_CORE_INTERNAL_H

#include "compiler.h"
#include "compiler_internal.h"

SourceUnit *compiler_load_modules(const MeoSource *sources, size_t count,
                                  MeoLoadModule load_module, MeoLoadScopedModule load_scoped,
                                  const void *entry_package, void *context);
Module *compiler_parse_source(MeoSource source, Module *expected, int check_directory,
                              const void *package);
struct MeoSourceBuild;
int compiler_check_source_build(const struct MeoSourceBuild *build, DiagnosticReport *report,
                                int (*capture)(void *), void *capture_context);

#endif
