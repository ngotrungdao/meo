#pragma once
#include <stdint.h>
#if defined(_WIN32) && defined(MG_BUILD)
#define MG_API __declspec(dllexport)
#else
#define MG_API __attribute__((visibility("default")))
#endif
struct Meter;
MG_API struct Meter *meter_open(int mode);
MG_API void meter_close(struct Meter *owner);
MG_API int meter_write(struct Meter *owner, void *output, int64_t capacity, int fault);
MG_API int meter_take(struct Meter *owner, int reject);
#ifdef MG_TEST
MG_API int meter_count(int key);
#endif
