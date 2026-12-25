#ifndef MEO_DEBUG_MAP_H
#define MEO_DEBUG_MAP_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/*
 * Version 1 of the compiler-owned Meo debug-location sidecar.
 *
 * The sidecar is deterministic JSON and is versioned independently from the
 * C ABI and compiler API. Byte offsets are zero-based half-open UTF-8 source
 * ranges. A source_id is an index in the returned sources array. A statement
 * or local function_id is an index in the functions array. No generated C
 * location is inferred: has_generated records an emitter-provided line range.
 *
 * Top-level JSON fields, in writer order:
 *   format ("meo-debug-map"), version (1),
 *   compiler {name, version, stdlib_revision},
 *   source_root {path, convention}, sources, functions, statements, locals,
 *   handlers, throws.
 *
 * Each source is {id, path, encoding}.
 * Each function is {id, name, qualified_name, c_symbol, source_id, begin, end,
 *   synthetic, generic}; generic is null or
 *   {origin, specialization_id, arguments:[type-name, ...]}.
 * Each statement is {id, function_id, source_id, begin, end, synthetic,
 *   generated}; generated is null or {begin_line, end_line}.
 * Each local is {id, function_id, source_id, name, c_name, type, ownership,
 *   parameter, scope, fields}; scope is null or {begin, end}; fields is null
 *   or an array of {name, c_name, type, ownership} records for aggregate
 *   locals.
 * Each handler is {id, function_id, source_id, kind, try_begin, try_end,
 *   begin, end}; kind is "catch" or "finally". try_begin/try_end bound the
 *   protected try body, and begin/end bound the handler body.
 * Each throw site is {id, function_id, source_id, kind, begin, end}; kind is
 *   "throw" or "rethrow".
 *
 * Builders copy every string and argument array they are given. Values from
 * query functions are owned by the map and stay valid until destroy.
 */

#define MEO_DEBUG_MAP_VERSION 1u
#define MEO_DEBUG_MAP_NO_ID UINT32_MAX

typedef enum {
    MEO_DEBUG_OWNERSHIP_VALUE = 0,
    MEO_DEBUG_OWNERSHIP_STRONG,
    MEO_DEBUG_OWNERSHIP_WEAK,
    MEO_DEBUG_OWNERSHIP_EMBEDDED,
    MEO_DEBUG_OWNERSHIP_BORROWED,
    MEO_DEBUG_OWNERSHIP_NATIVE,
    MEO_DEBUG_OWNERSHIP_UNKNOWN
} MeoDebugOwnership;

typedef struct {
    const char *path;
    const char *encoding;
} MeoDebugSource;

typedef struct {
    const char *name;
    const char *qualified_name;
    const char *c_symbol;
    uint32_t source_id;
    uint64_t begin, end;
    int synthetic;
    const char *generic_origin; /* NULL when this is not a specialization. */
    uint32_t specialization_id; /* 0 when not applicable. */
    size_t generic_argument_count;
    const char *const *generic_arguments;
} MeoDebugFunction;

typedef struct {
    const char *name;
    const char *c_name;
    const char *type;
    MeoDebugOwnership ownership;
} MeoDebugField;

typedef struct {
    uint32_t function_id, source_id;
    uint64_t begin, end;
    int synthetic;
    int has_generated;
    uint32_t generated_begin_line, generated_end_line;
} MeoDebugStatement;

typedef struct {
    uint32_t function_id, source_id;
    const char *name;
    const char *c_name;
    const char *type;
    MeoDebugOwnership ownership;
    int parameter;
    int has_scope;
    uint64_t scope_begin, scope_end;
    size_t field_count;
    const MeoDebugField *fields;
} MeoDebugLocal;

typedef struct MeoDebugMap MeoDebugMap;

typedef enum {
    MEO_DEBUG_HANDLER_CATCH = 0,
    MEO_DEBUG_HANDLER_FINALLY
} MeoDebugHandlerKind;

typedef struct {
    uint32_t function_id, source_id;
    MeoDebugHandlerKind kind;
    uint64_t try_begin, try_end;
    uint64_t begin, end;
} MeoDebugHandler;

typedef enum {
    MEO_DEBUG_THROW_SITE_THROW = 0,
    MEO_DEBUG_THROW_SITE_RETHROW
} MeoDebugThrowKind;

typedef struct {
    uint32_t function_id, source_id;
    MeoDebugThrowKind kind;
    uint64_t begin, end;
    const char *exception_type; /* NULL for rethrow/unknown. */
    const char *literal_message; /* Safe literal payload message when known. */
    size_t field_count;
    const MeoDebugField *fields;
} MeoDebugThrowSite;

MeoDebugMap *meo_debug_map_create(void);
void meo_debug_map_destroy(MeoDebugMap *map);

int meo_debug_map_set_compiler(MeoDebugMap *map, const char *name, const char *version,
                               uint64_t stdlib_revision);
int meo_debug_map_set_source_root(MeoDebugMap *map, const char *path, const char *convention);

/* Return the zero-based record index, or MEO_DEBUG_MAP_NO_ID on invalid input. */
uint32_t meo_debug_map_add_source(MeoDebugMap *map, const char *path, const char *encoding);
uint32_t meo_debug_map_add_function(MeoDebugMap *map, const MeoDebugFunction *function);
uint32_t meo_debug_map_add_statement(MeoDebugMap *map, const MeoDebugStatement *statement);
uint32_t meo_debug_map_add_local(MeoDebugMap *map, const MeoDebugLocal *local);
uint32_t meo_debug_map_add_handler(MeoDebugMap *map, const MeoDebugHandler *handler);
uint32_t meo_debug_map_add_throw_site(MeoDebugMap *map, const MeoDebugThrowSite *site);
/* Attach the emitter's physical generated-C line interval to a statement. */
int meo_debug_map_set_generated(MeoDebugMap *map, uint32_t statement_id,
                                uint32_t begin_line, uint32_t end_line);

size_t meo_debug_map_source_count(const MeoDebugMap *map);
const MeoDebugSource *meo_debug_map_sources(const MeoDebugMap *map);
size_t meo_debug_map_function_count(const MeoDebugMap *map);
const MeoDebugFunction *meo_debug_map_functions(const MeoDebugMap *map);
size_t meo_debug_map_statement_count(const MeoDebugMap *map);
const MeoDebugStatement *meo_debug_map_statements(const MeoDebugMap *map);
size_t meo_debug_map_local_count(const MeoDebugMap *map);
const MeoDebugLocal *meo_debug_map_locals(const MeoDebugMap *map);
size_t meo_debug_map_handler_count(const MeoDebugMap *map);
const MeoDebugHandler *meo_debug_map_handlers(const MeoDebugMap *map);
size_t meo_debug_map_throw_site_count(const MeoDebugMap *map);
const MeoDebugThrowSite *meo_debug_map_throw_sites(const MeoDebugMap *map);

const char *meo_debug_map_compiler_name(const MeoDebugMap *map);
const char *meo_debug_map_compiler_version(const MeoDebugMap *map);
uint64_t meo_debug_map_stdlib_revision(const MeoDebugMap *map);
const char *meo_debug_map_source_root(const MeoDebugMap *map);
const char *meo_debug_map_source_root_convention(const MeoDebugMap *map);

/* Write canonical JSON. Returns 1 on success and 0 on an invalid map or I/O error. */
int meo_debug_map_write(const MeoDebugMap *map, FILE *output);

/*
 * Parse and validate version-1 JSON. Returns NULL on malformed, truncated,
 * oversized or schema-invalid input, filling error when provided. The returned
 * map must be destroyed by the caller.
 */
MeoDebugMap *meo_debug_map_read(const char *json, size_t length,
                                char *error, size_t error_capacity);

#endif
