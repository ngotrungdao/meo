#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>

typedef struct VoLibraryContext Context;
typedef int32_t (*Create)(Context **);
typedef int32_t (*Destroy)(Context *);

int main(int argc, char **argv) {
    if (argc != 2)
        return 1;
    for (int i = 0; i < 2048; ++i) {
        void *library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
        if (!library) {
            fprintf(stderr, "dlopen iteration %d: %s\n", i, dlerror());
            return 2;
        }
        Create create = (Create)dlsym(library, "vo4_p7_exports_context_create");
        Destroy destroy = (Destroy)dlsym(library, "vo4_p7_exports_context_destroy");
        Context *context = NULL;
        if (!create || !destroy || create(&context) || destroy(context)) {
            fprintf(stderr, "context lifecycle failed at iteration %d\n", i);
            return 3;
        }
        if (dlclose(library)) {
            fprintf(stderr, "dlclose iteration %d: %s\n", i, dlerror());
            return 4;
        }
    }
    puts("PASS C consumer: repeated library unload");
    return 0;
}
