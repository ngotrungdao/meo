#pragma once
#include <stdint.h>
#if defined(_WIN32) && defined(MB_BUILD)
#define BF_API __declspec(dllexport)
#elif defined(MB_BUILD)
#define BF_API __attribute__((visibility("default")))
#else
#define BF_API
#endif
BF_API int bf_count(int key);
BF_API void bf_mode(int mode);
BF_API int bf_run(void);
BF_API int bf_late(int fire);
BF_API int bf_affine(void);
#ifdef MB_BUILD
void bf_event(const char *name);
int bf_fail(const char *name);
#define MB_EVENT(name) bf_event(#name)
#define MB_FAIL(name) bf_fail(#name)
#endif
