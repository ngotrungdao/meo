#include <stdint.h>
#include <stdio.h>
#ifdef VO4_TEST_HEADER
#include VO4_TEST_HEADER
#endif
#ifdef _WIN32
#include <windows.h>
typedef HMODULE Library;
static Library open_library(const char *path) { return LoadLibraryA(path); }
static void *load_symbol(Library library, const char *name) { return (void *)GetProcAddress(library, name); }
static int close_library(Library library) { return FreeLibrary(library) != 0; }
#else
#include <dlfcn.h>
typedef void *Library;
static Library open_library(const char *path) { return dlopen(path, RTLD_NOW | RTLD_LOCAL); }
static void *load_symbol(Library library, const char *name) { return dlsym(library, name); }
static int close_library(Library library) { return dlclose(library) == 0; }
#endif

typedef struct VoLibraryContext VoLibraryContext;
#ifdef VO4_TEST_HEADER
typedef uint32_t (*Version)(void);
#endif
typedef int32_t (*Create)(VoLibraryContext **);
typedef int32_t (*Destroy)(VoLibraryContext *);
typedef int32_t (*Binary)(VoLibraryContext *, int64_t, int64_t, int64_t *);
typedef int32_t (*Next)(VoLibraryContext *, int64_t *);
typedef int32_t (*Clear)(VoLibraryContext *);
typedef int32_t (*Invert)(VoLibraryContext *, _Bool, _Bool *);

#define LOAD(type, variable, name) \
    type variable = (type)load_symbol(library, name); \
    if (!variable) { fprintf(stderr, "missing C export %s\n", name); return 2; }

int main(int argc, char **argv) {
    if (argc != 2)
        return 1;
    Library library = open_library(argv[1]);
    if (!library)
        return 1;
#ifdef VO4_TEST_HEADER
    Version version = (Version)load_symbol(library, "vo4_p7_exports_abi_version");
    if (!version || !vo4_abi_compatible(version(), vo4_p7_exports_ABI_VERSION)) {
        fprintf(stderr, "missing or incompatible C ABI version\n");
        return close_library(library) ? 2 : 1;
    }
#endif
    LOAD(Create, create, "vo4_p7_exports_context_create")
    LOAD(Destroy, destroy, "vo4_p7_exports_context_destroy")
    LOAD(Binary, add, "vo4_p7_exports_add")
    LOAD(Binary, divide, "vo4_p7_exports_divide")
    LOAD(Next, next, "vo4_p7_exports_next")
    LOAD(Next, throw_error, "vo4_p7_exports_throw_error")
    LOAD(Clear, clear, "vo4_p7_exports_clear")
    LOAD(Invert, invert, "vo4_p7_exports_invert")
    VoLibraryContext *first = NULL, *second = NULL;
    int64_t result = -1;
    _Bool flag = 0;
    if (create(NULL) != 1 || create(&first) || create(&second))
        return 3;
    if (add(first, 19, 23, &result) || result != 42 ||
        add(first, 1, 2, NULL) != 1 || add(NULL, 1, 2, &result) != 1 || result != 42)
        return 4;
    if (next(first, &result) || result != 1 || next(first, &result) || result != 2 ||
        next(second, &result) || result != 1 || clear(first) ||
        next(first, &result) || result != 1)
        return 5;
    if (invert(first, 1, &flag) || flag != 0 ||
        invert(first, 0, &flag) || flag != 1 ||
        invert(first, 2, &flag) || flag != 0 ||
        invert(NULL, 0, &flag) != 1 || flag != 0 ||
        invert(first, 0, NULL) != 1)
        return 6;
    result = 123;
    if (throw_error(first, &result) != 6 || result != 123 ||
        next(first, &result) || result != 2)
        return 7;
    result = 123;
    if (divide(first, 10, 0, &result) != 7 || result != 123 ||
        next(first, &result) != 4 || result != 123 ||
        next(second, &result) || result != 2)
        return 8;
    if (destroy(first) || destroy(second) || destroy(NULL) != 1 || !close_library(library))
        return 9;
    puts("PASS C consumer: contexts, exports, exceptions and fatal cleanup");
    return 0;
}
