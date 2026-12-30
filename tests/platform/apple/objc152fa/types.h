#ifndef MEO_OBJC_REFERENCE_TYPES_H
#define MEO_OBJC_REFERENCE_TYPES_H
#include <stddef.h>
#include <stdint.h>
typedef struct { int code; double weight; } MEOPoint;
typedef struct { int64_t x, y, z; } MEORange;
enum { REPEATS = 4096 };
#endif
