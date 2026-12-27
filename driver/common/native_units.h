#ifndef MEO_NATIVE_UNITS_H
#define MEO_NATIVE_UNITS_H
#include <stddef.h>

#ifdef _WIN32
typedef wchar_t PackagePath;
#else
typedef char PackagePath;
#endif

/* Borrowed only during preparation. A non-null flag belongs to the
   compiler invocation and records a linked import reached only from C. */
typedef struct MeoNativeImport {
    const char *path, *name;
    int line, linked;
    size_t column;
    struct MeoNativeImport *next;
    int *unit_import;
} MeoNativeImport;

/* Private link inputs for units which could supply another package's import. */
typedef struct MeoUnitCheck {
    struct MeoUnitCheck *next;
    size_t index;
    PackagePath *ir;
    char *reserved;
    size_t dir_start, dir_count;
    int prepared;
} MeoUnitCheck;

/* One allocation per selected name also owns the manifest path.
   A standalone link may outlive the parsed package graph. */
typedef struct {
    const char *name, *manifest;
    int line;
} MeoFramework;

typedef struct {
    const PackagePath **files;
    size_t count;
    MeoUnitCheck *checks;
    const PackagePath **dirs;
    size_t dir_count;
    MeoFramework *frameworks;
    size_t framework_count;
} NativeUnits;

/* Borrowed only during synchronous backend invocation on this build thread. */
extern _Thread_local NativeUnits meo_link_units;
#endif
