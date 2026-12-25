#ifndef MEO_DEBUG_SESSION_WINDOWS_H
#define MEO_DEBUG_SESSION_WINDOWS_H

#include <wchar.h>

typedef int (*MeoWindowsDebugBuild)(void);

int meo_windows_debug_command(int argc, wchar_t **argv, MeoWindowsDebugBuild build);

#endif
