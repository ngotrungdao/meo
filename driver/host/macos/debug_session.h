#ifndef MEO_DEBUG_SESSION_MACOS_H
#define MEO_DEBUG_SESSION_MACOS_H

typedef int (*MeoMacDebugBuild)(void);

int meo_macos_debug_command(int argc, char **argv, MeoMacDebugBuild build);

#endif
