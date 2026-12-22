#ifndef VO4_COMPILER_H
#define VO4_COMPILER_H

#include <stdio.h>

typedef struct Vo4Source {
    const char *path;
    const char *text;
} Vo4Source;

typedef int (*Vo4LoadModule)(void *context, const char *name, const Vo4Source **sources, size_t *count);
/* Ordinary imports pass a bare module name. Standard imports pass "std.<name>"
   and require a distinct provider identity. The loader receives the bare name. */
typedef const void *(*Vo4ResolvePackage)(void *context, const void *requester, const char *module);
typedef int (*Vo4LoadScopedModule)(void *context, const void *package, const char *module,
                                   const Vo4Source **sources, size_t *count);
typedef int (*Vo4ValidateNative)(void *context, FILE *generated, FILE *declarations, FILE *symbols);

enum {
    VO4_DISABLE_WEAK_SETS = 1u,
    VO4_DISABLE_WEAK_MAP_KEYS = 2u,
    VO4_DISABLE_FILESYSTEM = 4u,
    VO4_DISABLE_PROCESS = 8u,
    VO4_DISABLE_FILESYSTEM_CALLABLES = 16u,
    VO4_DISABLE_PROCESS_CHILDREN = 32u
};

/* Without a package resolver, std.* and builtin.* share the embedded
   provider snapshot. Compile generated C with the matching stdlib include
   directory for packages that supply a native header. */
int vo4_generate(const char *path, const char *source, FILE *output, int require_main);
int vo4_generate_sources(const Vo4Source *sources, size_t count, FILE *output, int require_main);
int vo4_generate_project(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                         Vo4LoadModule load_module, void *context);
int vo4_generate_native_project(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                                Vo4LoadModule load_module, void *context,
                                FILE *declarations, FILE *symbols,
                                Vo4ValidateNative validate, void *validation_context);
int vo4_generate_native_project_with_options(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                                             Vo4LoadModule load_module, void *context,
                                             FILE *declarations, FILE *symbols,
                                             Vo4ValidateNative validate, void *validation_context,
                                             unsigned disabled_features);
int vo4_generate_scoped_project(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                                const void *entry_package, Vo4ResolvePackage resolve_package,
                                Vo4LoadScopedModule load_module, void *context);
int vo4_generate_scoped_native_project(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                                       const void *entry_package, Vo4ResolvePackage resolve_package,
                                       Vo4LoadScopedModule load_module, void *context,
                                       FILE *declarations, FILE *symbols,
                                       Vo4ValidateNative validate, void *validation_context);
int vo4_generate_scoped_native_project_with_options(const Vo4Source *sources, size_t count, FILE *output, int require_main,
                                                    const void *entry_package, Vo4ResolvePackage resolve_package,
                                                    Vo4LoadScopedModule load_module, void *context,
                                                    FILE *declarations, FILE *symbols,
                                                    Vo4ValidateNative validate, void *validation_context,
                                                    unsigned disabled_features);
int vo4_generate_scoped_native_library_with_options(const Vo4Source *sources, size_t count, FILE *output,
                                                    const void *entry_package, Vo4ResolvePackage resolve_package,
                                                    Vo4LoadScopedModule load_module, void *context,
                                                    FILE *declarations, FILE *symbols, FILE *library_header,
                                                    Vo4ValidateNative validate, void *validation_context,
                                                    unsigned disabled_features);
int vo4_valid_module_name(const char *name);

#endif
