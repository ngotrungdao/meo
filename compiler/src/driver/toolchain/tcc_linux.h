#ifndef VO4_TCC_LINUX_H
#define VO4_TCC_LINUX_H

typedef struct {
    const char *executable;
    const char *c_standard;
} Vo4LinuxCToolchain;

Vo4LinuxCToolchain vo4_linux_c_toolchain(void);

#endif
