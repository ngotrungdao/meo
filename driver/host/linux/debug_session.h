#ifndef VO4_DEBUG_SESSION_LINUX_H
#define VO4_DEBUG_SESSION_LINUX_H

typedef int (*Vo4LinuxDebugBuild)(void);

int vo4_linux_debug_command(int argc, char **argv, Vo4LinuxDebugBuild build);

#endif
