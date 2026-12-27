#pragma once
#if defined(_WIN32) && defined(MB_BUILD)
#define SAMPLE_API __declspec(dllexport)
#elif defined(MB_BUILD)
#define SAMPLE_API __attribute__((visibility("default")))
#else
#define SAMPLE_API
#endif
SAMPLE_API void *button_open(int fail);
SAMPLE_API void button_close(void *session);
SAMPLE_API int button_live(void);
