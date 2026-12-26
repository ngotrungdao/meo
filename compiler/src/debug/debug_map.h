#ifndef MEO_DEBUG_MAP_INTERNAL_H
#define MEO_DEBUG_MAP_INTERNAL_H

#include "../../include/meo_debug_map.h"

#include "source_stamp.h"
struct MeoDebugMap {
    uint64_t *stamps;
    size_t stamp_count, stamp_capacity;
    char *compiler_name;
    char *compiler_version;
    uint64_t stdlib_revision;
    char *source_root;
    char *source_root_convention;
    MeoDebugSource *sources;
    size_t source_count, source_capacity;
    MeoDebugFunction *functions;
    size_t function_count, function_capacity;
    MeoDebugStatement *statements;
    size_t statement_count, statement_capacity;
    MeoDebugLocal *locals;
    size_t local_count, local_capacity;
    MeoDebugHandler *handlers;
    size_t handler_count, handler_capacity;
    MeoDebugThrowSite *throw_sites;
    size_t throw_site_count, throw_site_capacity;
};

char *meo_debug_map_duplicate(const char *text);
int meo_debug_map_append(void **items, size_t *count, size_t *capacity,
                         size_t item_size, const void *item);
void meo_debug_map_release_function(MeoDebugFunction *function);
void meo_debug_map_release_local(MeoDebugLocal *local);

#endif
