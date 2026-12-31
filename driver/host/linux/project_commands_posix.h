#ifndef MEO_PROJECT_COMMANDS_POSIX_H
#define MEO_PROJECT_COMMANDS_POSIX_H

/* Host-independent project commands for Unix-like hosts. The callback runs
   the normal package build in the discovered project root and returns its
   status without printing the built artifact path. */
typedef int (*MeoPosixPackageBuild)(void);

int meo_posix_probe(const char *, int);
int meo_posix_package_command(int argc, char **argv);
int meo_posix_create_command(int argc, char **argv);
int meo_posix_run_command(int argc, char **argv, MeoPosixPackageBuild build);

#endif
