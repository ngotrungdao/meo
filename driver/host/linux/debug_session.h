#ifndef MEO_DEBUG_SESSION_LINUX_H
#define MEO_DEBUG_SESSION_LINUX_H

typedef int (*MeoLinuxDebugBuild)(void);

int meo_linux_debug_command(int argc, char **argv, MeoLinuxDebugBuild build);

#endif
