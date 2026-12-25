/* Dynamic old-header client: reject missing or incompatible library versions. */
#include "exports.h"
#ifdef _WIN32
#include <windows.h>
typedef HMODULE library_handle;
#define OPEN(p) LoadLibraryA(p)
#define SYMBOL(h, n) GetProcAddress(h, n)
#define CLOSE(h) FreeLibrary(h)
#else
#include <dlfcn.h>
typedef void *library_handle;
#define OPEN(p) dlopen(p, RTLD_NOW | RTLD_LOCAL)
#define SYMBOL(h, n) dlsym(h, n)
#define CLOSE(h) dlclose(h)
#endif

int main(int argc, char **argv) {
    library_handle library;
    uint32_t (*version)(void);
    int compatible;
    if (argc != 2 || !(library = OPEN(argv[1]))) return 1;
    version = (uint32_t (*)(void))SYMBOL(library, "meo_p7_exports_abi_version");
    compatible = version && meo_abi_compatible(version(), meo_p7_exports_ABI_VERSION);
    CLOSE(library);
    return compatible ? 0 : 2;
}
