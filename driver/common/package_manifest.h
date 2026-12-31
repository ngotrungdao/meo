#ifndef MEO_PACKAGE_MANIFEST_H
#define MEO_PACKAGE_MANIFEST_H

#include "tomlc17.h"
#include <stdint.h>

typedef struct MeoManifest {
    toml_result_t document;
    const char *name;
    const char *kind;
    const char *version;
    int64_t stdlib_revision; /* Zero means absent. */
    const char *entry;
    const char *source_directory;
    const char *native_directory;
    const char *debug_directory;
    int source_artifact; /* Generic project C bundle, never a platform recipe. */
    toml_datum_t dependencies;
    toml_datum_t verified_inputs;
    const char *readiness;
    toml_datum_t native_sources, native_select, native_units;
    toml_datum_t include_dirs, defines;
    toml_datum_t frameworks;
    toml_datum_t native_linked_symbols;
    toml_datum_t native_headers;
    toml_datum_t native_libraries;
} MeoManifest;

typedef struct MeoDependency {
    const char *path;
    const char *git;
    const char *tag;
    const char *rev;
    const char *subdir;
} MeoDependency;

int meo_parse_dependency(MeoDependency *result, toml_datum_t table,
                         const char *manifest_path, const char *name);
int meo_parse_manifest(MeoManifest *manifest, const char *path, const char *text, int length);
/* One classification for source dependencies and native library projects. */
int meo_package_kind_is_dependency(const char *kind);
void meo_free_manifest(MeoManifest *manifest);
/* Owned UTF-8 launch cwd, relative to the manifest when explicitly selected. */
char *meo_manifest_debug_directory(const MeoManifest *manifest, const char *path, const char *fallback);

#endif
