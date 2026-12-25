#ifndef VO4_DEBUG_MAP_INTERNAL_H
#define VO4_DEBUG_MAP_INTERNAL_H

#include "../../include/vo4_debug_map.h"

struct Vo4DebugMap {
    char *compiler_name;
    char *compiler_version;
    uint64_t stdlib_revision;
    char *source_root;
    char *source_root_convention;
    Vo4DebugSource *sources;
    size_t source_count, source_capacity;
    Vo4DebugFunction *functions;
    size_t function_count, function_capacity;
    Vo4DebugStatement *statements;
    size_t statement_count, statement_capacity;
    Vo4DebugLocal *locals;
    size_t local_count, local_capacity;
    Vo4DebugHandler *handlers;
    size_t handler_count, handler_capacity;
    Vo4DebugThrowSite *throw_sites;
    size_t throw_site_count, throw_site_capacity;
};

char *vo4_debug_map_duplicate(const char *text);
int vo4_debug_map_append(void **items, size_t *count, size_t *capacity,
                         size_t item_size, const void *item);
void vo4_debug_map_release_function(Vo4DebugFunction *function);
void vo4_debug_map_release_local(Vo4DebugLocal *local);

#endif
