#ifndef MEO_DRIVER_INTERNAL_H
#define MEO_DRIVER_INTERNAL_H

#include "compiler.h"
#include "native_libraries.h"
#include "native_headers.h"
#include "../../common/package_plan.h"

typedef struct LoadedModule {
    MeoSource *files;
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
    MeoNativeSnapshots *snapshots;
    MeoNativeHeaderGuard *header_guard;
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
int driver_prepare_sources(const wchar_t **inputs, size_t count, MeoSource **sources, ProjectSources *project);
void driver_release_project_sources(ProjectSources *project);
int driver_load_project_module(void *context, const char *name, const MeoSource **result, size_t *count);
void driver_release_sources(MeoSource *sources, size_t count);
int driver_save_c(FILE *generated, const wchar_t *path);
int driver_save_source_output(void *context, FILE *generated);
int driver_link_source_output(void *context);
int driver_validate_native_output(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int driver_build_native_package(const wchar_t *c_path, const wchar_t *exe_path,
                                FILE *generated, FILE *declarations, FILE *symbols,
                                const wchar_t **headers, size_t header_count,
                                const wchar_t **libraries, size_t library_count,
                                MeoBuildProfile profile);

#endif
