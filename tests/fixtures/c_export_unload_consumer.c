#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>

typedef struct MeoLibraryContext Context;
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
        Create create = (Create)dlsym(library, "meo_p7_exports_context_create");
        Destroy destroy = (Destroy)dlsym(library, "meo_p7_exports_context_destroy");
        Context *context = NULL;
        int create_status = create ? create(&context) : -1;
        int destroy_status = !create_status && destroy ? destroy(context) : -1;
        if (!create || !destroy || create_status || destroy_status) {
            fprintf(stderr, "context lifecycle failed at iteration %d (create=%d, destroy=%d)\n",
                    i, create_status, destroy_status);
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
