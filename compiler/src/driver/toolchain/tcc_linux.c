#include "tcc_linux.h"
#include <stdlib.h>

Vo4LinuxCToolchain vo4_linux_c_toolchain(void) {
    const char *backend = getenv("VO4_TCC");
    Vo4LinuxCToolchain toolchain = {backend && *backend ? backend : "tcc", "-std=c99"};
    return toolchain;
}
