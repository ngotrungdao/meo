#ifndef VO4_DEBUG_SESSION_WINDOWS_H
#define VO4_DEBUG_SESSION_WINDOWS_H

#include <wchar.h>

typedef int (*Vo4WindowsDebugBuild)(void);

int vo4_windows_debug_command(int argc, wchar_t **argv, Vo4WindowsDebugBuild build);

#endif
