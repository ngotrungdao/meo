#ifndef VO4_DEBUG_SESSION_MACOS_H
#define VO4_DEBUG_SESSION_MACOS_H

typedef int (*Vo4MacDebugBuild)(void);

int vo4_macos_debug_command(int argc, char **argv, Vo4MacDebugBuild build);

#endif
