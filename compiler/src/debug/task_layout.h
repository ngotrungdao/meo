/* Private compiler / adapter contract for MEO_DEBUG_TASKS. Numbers are
   target uint64_t words. Node IDs start at one, edge ranges at zero.
   Node: kind, width, payload offset, first edge, edge count, type tag, detail.
   Edge: child ID, ownership, offset, name, bytes, type, bytes, related offset.
   Only targets with mapped, validated 64-bit storage are inspected. */
#ifndef MEO_DEBUG_TASK_LAYOUT_H
#define MEO_DEBUG_TASK_LAYOUT_H
enum {
    MEO_TASK_OPAQUE, MEO_TASK_SIGNED, MEO_TASK_UNSIGNED, MEO_TASK_BOOL,
    MEO_TASK_FLOAT, MEO_TASK_STRING, MEO_TASK_ENUM, MEO_TASK_UNSIGNED_ENUM,
    MEO_TASK_STRUCT, MEO_TASK_OBJECT, MEO_TASK_LIST, MEO_TASK_MAP, MEO_TASK_SET,
    MEO_TASK_RESOURCE, MEO_TASK_CALLABLE
};
enum { MEO_TASK_TYPE_WORDS = 7, MEO_TASK_EDGE_WORDS = 8 };
#endif
