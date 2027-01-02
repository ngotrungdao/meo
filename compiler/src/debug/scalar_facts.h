#ifndef MEO_DEBUG_SCALAR_FACTS_H
#define MEO_DEBUG_SCALAR_FACTS_H
/* Source storage and debugger spelling share this projection vocabulary.
   Consumers choose capabilities; this table grants no native-memory access. */
#define MEO_DEBUG_SCALARS(X) \
    X(INTEGER, "int64", MEO_TASK_SIGNED, 1, 8) \
    X(TYPE_INT8, "int8", MEO_TASK_SIGNED, 1, 1) \
    X(TYPE_INT16, "int16", MEO_TASK_SIGNED, 1, 2) \
    X(TYPE_INT32, "int32", MEO_TASK_SIGNED, 1, 4) \
    X(TYPE_UINT8, "uint8", MEO_TASK_UNSIGNED, 1, 1) \
    X(TYPE_UINT16, "uint16", MEO_TASK_UNSIGNED, 1, 2) \
    X(TYPE_UINT32, "uint32", MEO_TASK_UNSIGNED, 1, 4) \
    X(TYPE_UINT64, "uint64", MEO_TASK_UNSIGNED, 1, 8) \
    X(CHAR4, "char4", MEO_TASK_UNSIGNED, 1, 4) \
    X(BOOL, "bool", MEO_TASK_BOOL, 1, 1) \
    X(FLOAT, "float64", MEO_TASK_FLOAT, 1, 8) \
    X(FLOAT32, "float32", MEO_TASK_FLOAT, 1, 4) \
    X(TEXT, "string", MEO_TASK_STRING, 0, 0)
#endif
