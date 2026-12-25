#ifndef VO4_PROJECT_COMMANDS_POSIX_H
#define VO4_PROJECT_COMMANDS_POSIX_H

/* Host-independent project commands for Unix-like hosts. The callback runs
   the normal package build in the discovered project root and returns its
   status without printing the built artifact path. */
typedef int (*Vo4PosixPackageBuild)(void);

int vo4_posix_create_command(int argc, char **argv);
int vo4_posix_run_command(int argc, char **argv, Vo4PosixPackageBuild build);

#endif
