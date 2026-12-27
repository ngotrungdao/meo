#pragma once
#if defined(_WIN32) && defined(MB_BUILD)
#define PANEL_API __declspec(dllexport)
#elif defined(MB_BUILD)
#define PANEL_API __attribute__((visibility("default")))
#else
#define PANEL_API
#endif
PANEL_API int panel_count(int key);
PANEL_API void panel_fail(int site);
PANEL_API int panel_late(void);
PANEL_API int panel_reference(void);
PANEL_API int panel_validate(void);
PANEL_API int panel_mode(void);
#ifdef MB_BUILD
void panel_event(const char *name);
int panel_fault(const char *name);
#include <stdlib.h>
#define MB_OBSERVE_CHANGE(value) do { if ((value) != 7) abort(); } while (0)
#define MB_EVENT(name) panel_event(#name)
#define MB_FAIL(name) panel_fault(#name)
#endif
