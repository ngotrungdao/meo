#ifndef VO4_DEBUG_MAP_H
#define VO4_DEBUG_MAP_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/*
 * Version 1 of the compiler-owned Vo4 debug-location sidecar.
 *
 * The sidecar is deterministic JSON and is versioned independently from the
 * C ABI and compiler API. Byte offsets are zero-based half-open UTF-8 source
 * ranges. A source_id is an index in the returned sources array. A statement
 * or local function_id is an index in the functions array. No generated C
 * location is inferred: has_generated records an emitter-provided line range.
 *
 * Top-level JSON fields, in writer order:
 *   format ("vo4-debug-map"), version (1),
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

#define VO4_DEBUG_MAP_VERSION 1u
#define VO4_DEBUG_MAP_NO_ID UINT32_MAX

typedef enum {
    VO4_DEBUG_OWNERSHIP_VALUE = 0,
    VO4_DEBUG_OWNERSHIP_STRONG,
    VO4_DEBUG_OWNERSHIP_WEAK,
    VO4_DEBUG_OWNERSHIP_EMBEDDED,
    VO4_DEBUG_OWNERSHIP_BORROWED,
    VO4_DEBUG_OWNERSHIP_NATIVE,
    VO4_DEBUG_OWNERSHIP_UNKNOWN
} Vo4DebugOwnership;

typedef struct {
    const char *path;
    const char *encoding;
} Vo4DebugSource;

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
} Vo4DebugFunction;

typedef struct {
    const char *name;
    const char *c_name;
    const char *type;
    Vo4DebugOwnership ownership;
} Vo4DebugField;

typedef struct {
    uint32_t function_id, source_id;
    uint64_t begin, end;
    int synthetic;
    int has_generated;
    uint32_t generated_begin_line, generated_end_line;
} Vo4DebugStatement;

typedef struct {
    uint32_t function_id, source_id;
    const char *name;
    const char *c_name;
    const char *type;
    Vo4DebugOwnership ownership;
    int parameter;
    int has_scope;
    uint64_t scope_begin, scope_end;
    size_t field_count;
    const Vo4DebugField *fields;
} Vo4DebugLocal;

typedef struct Vo4DebugMap Vo4DebugMap;

typedef enum {
    VO4_DEBUG_HANDLER_CATCH = 0,
    VO4_DEBUG_HANDLER_FINALLY
} Vo4DebugHandlerKind;

typedef struct {
    uint32_t function_id, source_id;
    Vo4DebugHandlerKind kind;
    uint64_t try_begin, try_end;
    uint64_t begin, end;
} Vo4DebugHandler;

typedef enum {
    VO4_DEBUG_THROW_SITE_THROW = 0,
    VO4_DEBUG_THROW_SITE_RETHROW
} Vo4DebugThrowKind;

typedef struct {
    uint32_t function_id, source_id;
    Vo4DebugThrowKind kind;
    uint64_t begin, end;
    const char *exception_type; /* NULL for rethrow/unknown. */
    const char *literal_message; /* Safe literal payload message when known. */
    size_t field_count;
    const Vo4DebugField *fields;
} Vo4DebugThrowSite;

Vo4DebugMap *vo4_debug_map_create(void);
void vo4_debug_map_destroy(Vo4DebugMap *map);

int vo4_debug_map_set_compiler(Vo4DebugMap *map, const char *name, const char *version,
                               uint64_t stdlib_revision);
int vo4_debug_map_set_source_root(Vo4DebugMap *map, const char *path, const char *convention);

/* Return the zero-based record index, or VO4_DEBUG_MAP_NO_ID on invalid input. */
uint32_t vo4_debug_map_add_source(Vo4DebugMap *map, const char *path, const char *encoding);
uint32_t vo4_debug_map_add_function(Vo4DebugMap *map, const Vo4DebugFunction *function);
uint32_t vo4_debug_map_add_statement(Vo4DebugMap *map, const Vo4DebugStatement *statement);
uint32_t vo4_debug_map_add_local(Vo4DebugMap *map, const Vo4DebugLocal *local);
uint32_t vo4_debug_map_add_handler(Vo4DebugMap *map, const Vo4DebugHandler *handler);
uint32_t vo4_debug_map_add_throw_site(Vo4DebugMap *map, const Vo4DebugThrowSite *site);
/* Attach the emitter's physical generated-C line interval to a statement. */
int vo4_debug_map_set_generated(Vo4DebugMap *map, uint32_t statement_id,
                                uint32_t begin_line, uint32_t end_line);

size_t vo4_debug_map_source_count(const Vo4DebugMap *map);
const Vo4DebugSource *vo4_debug_map_sources(const Vo4DebugMap *map);
size_t vo4_debug_map_function_count(const Vo4DebugMap *map);
const Vo4DebugFunction *vo4_debug_map_functions(const Vo4DebugMap *map);
size_t vo4_debug_map_statement_count(const Vo4DebugMap *map);
const Vo4DebugStatement *vo4_debug_map_statements(const Vo4DebugMap *map);
size_t vo4_debug_map_local_count(const Vo4DebugMap *map);
const Vo4DebugLocal *vo4_debug_map_locals(const Vo4DebugMap *map);
size_t vo4_debug_map_handler_count(const Vo4DebugMap *map);
const Vo4DebugHandler *vo4_debug_map_handlers(const Vo4DebugMap *map);
size_t vo4_debug_map_throw_site_count(const Vo4DebugMap *map);
const Vo4DebugThrowSite *vo4_debug_map_throw_sites(const Vo4DebugMap *map);

const char *vo4_debug_map_compiler_name(const Vo4DebugMap *map);
const char *vo4_debug_map_compiler_version(const Vo4DebugMap *map);
uint64_t vo4_debug_map_stdlib_revision(const Vo4DebugMap *map);
const char *vo4_debug_map_source_root(const Vo4DebugMap *map);
const char *vo4_debug_map_source_root_convention(const Vo4DebugMap *map);

/* Write canonical JSON. Returns 1 on success and 0 on an invalid map or I/O error. */
int vo4_debug_map_write(const Vo4DebugMap *map, FILE *output);

/*
 * Parse and validate version-1 JSON. Returns NULL on malformed, truncated,
 * oversized or schema-invalid input, filling error when provided. The returned
 * map must be destroyed by the caller.
 */
Vo4DebugMap *vo4_debug_map_read(const char *json, size_t length,
                                char *error, size_t error_capacity);

#endif
