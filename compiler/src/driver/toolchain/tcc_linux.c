#include "tcc_linux.h"
#include <stdlib.h>

Vo4LinuxCToolchain vo4_linux_c_toolchain(void) {
    const char *backend = getenv("VO4_TCC");
    Vo4LinuxCToolchain toolchain = {backend && *backend ? backend : "tcc", "-std=c99"};
    return toolchain;
}

Vo4LinuxCCommand vo4_linux_executable_command(const Vo4LinuxCToolchain *toolchain,
                                             const char *source, const char *output) {
    /* execvp does not modify argument strings despite its char-pointer API. */
    Vo4LinuxCCommand command = {{(char *)toolchain->executable, (char *)toolchain->c_standard,
                                 "-o", (char *)output, (char *)source, "-lm", NULL}};
    return command;
}

Vo4LinuxCCommand vo4_linux_header_command(const Vo4LinuxCToolchain *toolchain,
                                         const char *source, const char *output, int strict) {
    Vo4LinuxCCommand command = {{0}};
    size_t index = 0;
    command.arguments[index++] = (char *)toolchain->executable;
    command.arguments[index++] = (char *)toolchain->c_standard;
    if (strict)
        command.arguments[index++] = "-Werror";
    command.arguments[index++] = "-c";
    command.arguments[index++] = "-x";
    command.arguments[index++] = "c";
    command.arguments[index++] = (char *)source;
    command.arguments[index++] = "-o";
    command.arguments[index++] = (char *)output;
    command.arguments[index] = NULL;
    return command;
}
