#ifndef VO4_DRIVER_INTERNAL_H
#define VO4_DRIVER_INTERNAL_H

#include "compiler.h"
#include "native_libraries.h"
#include "native_headers.h"

typedef struct LoadedModule {
    Vo4Source *files;
    size_t count;
    struct LoadedModule *next;
} LoadedModule;

typedef struct ProjectSources {
    wchar_t root[32768];
    LoadedModule *loaded;
} ProjectSources;

typedef struct NativeValidation {
    const wchar_t *generated;
    const wchar_t **headers;
    size_t header_count;
    const wchar_t **libraries;
    size_t library_count;
    int emit_only;
    Vo4NativeSnapshots *snapshots;
    Vo4NativeHeaderGuard *header_guard;
    int library;
    int clang_native;
} NativeValidation;

typedef struct {
    const wchar_t *destination;
    const wchar_t *executable;
    NativeValidation *native;
    FILE *generated;
} WindowsSourceOutput;

int driver_compile_sources(const wchar_t **inputs, size_t count, const wchar_t **headers, size_t header_count,
                           const wchar_t **libraries, size_t library_count, const wchar_t *destination,
                           int emit_only, unsigned disabled_features);
int driver_has_extension(const wchar_t *path, const wchar_t *extension);
char *driver_read_source(const wchar_t *path);
char *driver_utf8_path(const wchar_t *path);
int driver_prepare_sources(const wchar_t **inputs, size_t count, Vo4Source **sources, ProjectSources *project);
void driver_release_project_sources(ProjectSources *project);
int driver_load_project_module(void *context, const char *name, const Vo4Source **result, size_t *count);
void driver_release_sources(Vo4Source *sources, size_t count);
int driver_save_c(FILE *generated, const wchar_t *path);
int driver_build_executable_with_native(const wchar_t *c_path, const wchar_t *exe_path,
                                        Vo4NativeSnapshots *snapshots, FILE *generated, int clang);
int driver_build_library(const wchar_t *c_path, const wchar_t *dll_path, const wchar_t *header,
                         Vo4NativeSnapshots *snapshots);
int driver_save_source_output(void *context, FILE *generated);
int driver_link_source_output(void *context);
int driver_validate_native_output(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int driver_build_native_package(const wchar_t *c_path, const wchar_t *exe_path,
                                FILE *generated, FILE *declarations, FILE *symbols,
                                const wchar_t **headers, size_t header_count,
                                const wchar_t **libraries, size_t library_count);

#endif
