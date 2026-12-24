#ifndef VO4_PACKAGE_MANIFEST_H
#define VO4_PACKAGE_MANIFEST_H

#include "tomlc17.h"
#include <stdint.h>

typedef struct Vo4Manifest {
    toml_result_t document;
    const char *name;
    const char *kind;
    const char *version;
    int64_t stdlib_revision; /* Zero means absent. */
    const char *entry;
    toml_datum_t dependencies;
    const char *readiness;
    toml_datum_t native_sources, native_select, native_units;
    toml_datum_t native_linked_symbols;
    toml_datum_t native_headers;
    toml_datum_t native_libraries;
} Vo4Manifest;

typedef struct Vo4Dependency {
    const char *path;
    const char *git;
    const char *tag;
    const char *rev;
    const char *subdir;
} Vo4Dependency;

int vo4_parse_dependency(Vo4Dependency *result, toml_datum_t table,
                         const char *manifest_path, const char *name);
int vo4_parse_manifest(Vo4Manifest *manifest, const char *path, const char *text, int length);
void vo4_free_manifest(Vo4Manifest *manifest);

#endif
