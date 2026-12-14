#ifndef VO4_TCC_LINUX_H
#define VO4_TCC_LINUX_H

typedef struct {
    const char *executable;
    const char *c_standard;
} Vo4LinuxCToolchain;

typedef struct {
    char *arguments[10];
} Vo4LinuxCCommand;

Vo4LinuxCToolchain vo4_linux_c_toolchain(void);
Vo4LinuxCCommand vo4_linux_executable_command(const Vo4LinuxCToolchain *toolchain,
                                             const char *source, const char *output);
Vo4LinuxCCommand vo4_linux_header_command(const Vo4LinuxCToolchain *toolchain,
                                         const char *source, const char *output, int strict);

#endif
