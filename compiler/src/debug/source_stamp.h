#ifndef MEO_SOURCE_STAMP_H
#define MEO_SOURCE_STAMP_H
#include "../../include/meo_debug_map.h"

/* Detect edits to compiled bytes (including BOM and CRLF). Zero is reserved
   for maps written before source stamps were introduced. */
static inline uint64_t meo_source_stamp(const char *text, size_t size) {
    uint64_t stamp = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < size; ++i)
        stamp = (stamp ^ (unsigned char)text[i]) * UINT64_C(1099511628211);
    return stamp ? stamp : 1;
}
int meo_map_stamp_source(MeoDebugMap *map, size_t id, uint64_t stamp);
uint64_t meo_map_source_stamp(const MeoDebugMap *map, size_t id);
#endif
