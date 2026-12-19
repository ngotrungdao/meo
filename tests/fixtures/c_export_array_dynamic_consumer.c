#include "structexports.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HMODULE TestLibrary;
static TestLibrary open_library(const char *path) { return LoadLibraryA(path); }
static void *load_symbol(TestLibrary library, const char *name) {
    FARPROC symbol = GetProcAddress(library, name);
    void *result = NULL;
    if (sizeof(symbol) == sizeof(result)) memcpy(&result, &symbol, sizeof(result));
    return result;
}
static void close_library(TestLibrary library) { if (library) FreeLibrary(library); }
#else
#include <dlfcn.h>
typedef void *TestLibrary;
static TestLibrary open_library(const char *path) { return dlopen(path, RTLD_NOW | RTLD_LOCAL); }
static void *load_symbol(TestLibrary library, const char *name) { return dlsym(library, name); }
static void close_library(TestLibrary library) { if (library) dlclose(library); }
#endif

typedef vo4_status (*ContextCreate)(vo4_context **);
typedef vo4_status (*ContextDestroy)(vo4_context *);
typedef vo4_status (*CreatePair)(vo4_context *,
        vo4_p13_structexports_array_int32 *,
        vo4_p13_structexports_array_vo4_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 *,
        int32_t *);
typedef vo4_status (*CreateEmpty)(vo4_context *, vo4_p13_structexports_array_int32 *);
typedef vo4_status (*FailResult)(vo4_context *,
        vo4_p13_structexports_array_int32 *, int32_t *);
typedef vo4_status (*FatalArray)(vo4_context *,
        vo4_p13_structexports_array_int32 *, int32_t *);
typedef vo4_status (*ReleaseInt32)(vo4_context *, vo4_p13_structexports_array_int32 *);
typedef vo4_status (*ReleaseNested)(vo4_context *,
        vo4_p13_structexports_array_vo4_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 *);

#define BIND_FUNCTION(variable, type, symbol_name) \
    type variable = NULL; \
    do { \
        void *address = load_symbol(library, symbol_name); \
        if (!address || sizeof(variable) != sizeof(address)) return 2; \
        memcpy(&variable, &address, sizeof(variable)); \
    } while (0)

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    TestLibrary library = open_library(argv[1]);
    if (!library) return 2;
    BIND_FUNCTION(create_context, ContextCreate, "vo4_p13_structexports_context_create");
    BIND_FUNCTION(destroy_context, ContextDestroy, "vo4_p13_structexports_context_destroy");
    BIND_FUNCTION(create_pair, CreatePair, "vo4_p13_structexports_create_output_pair");
    BIND_FUNCTION(create_empty, CreateEmpty, "vo4_p13_structexports_create_empty_array");
    BIND_FUNCTION(fail_result, FailResult, "vo4_p13_structexports_fail_array_result");
    BIND_FUNCTION(fatal_array, FatalArray, "vo4_p13_structexports_fatal_array_result");
    BIND_FUNCTION(release_i32, ReleaseInt32, "vo4_p13_structexports_array_release_int32");
    BIND_FUNCTION(release_nested, ReleaseNested,
        "vo4_p13_structexports_array_release_vo4_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564");

    vo4_context *context = NULL, *other = NULL;
    vo4_p13_structexports_array_int32 values = {0}, stale = {0}, empty = {0}, failed = {0};
    vo4_p13_structexports_array_vo4_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 nested = {0};
    int32_t result = -1;
    if (create_context(&context) || create_context(&other) ||
        create_pair(context, &values, &nested, &result) || result != 2 ||
        values.length != 2 || values.data[0] != 17 || values.data[1] != 19 ||
        nested.length != 1 || nested.data[0].v_value.v_count != 23 ||
        nested.data[0].v_marker != UINT32_C(0x71) ||
        destroy_context(context) != VO4_BUSY)
        return 3;
    stale = values;
    if (release_i32(other, &values) != VO4_INVALID_ARGUMENT ||
        release_i32(context, &values) != VO4_OK ||
        release_i32(context, &values) != VO4_INVALID_ARGUMENT ||
        release_nested(context, &nested) != VO4_OK ||
        create_pair(context, &values, &nested, &result) ||
        release_i32(context, &stale) != VO4_INVALID_ARGUMENT ||
        release_i32(context, &values) != VO4_OK ||
        release_nested(context, &nested) != VO4_OK ||
        create_empty(context, &empty) || empty.data || empty.length ||
        empty.element_size != sizeof(int32_t) || !empty._token ||
        release_i32(context, &empty))
        return 4;
    result = 89;
    if (create_pair(context, &values,
            (vo4_p13_structexports_array_vo4_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 *)(void *)&values,
            &result) != VO4_INVALID_ARGUMENT ||
        result != 89 || values._token || values.data || values.length)
        return 5;
    if (create_pair(context,
            (vo4_p13_structexports_array_int32 *)(void *)&result,
            &nested, &result) != VO4_INVALID_ARGUMENT || result != 89)
        return 6;
    values.data = (int32_t *)(uintptr_t)1;
    values.length = 1;
    if (create_empty(context, &values) != VO4_INVALID_ARGUMENT ||
        values.data != (int32_t *)(uintptr_t)1 || values.length != 1)
        return 7;
    memset(&values, 0, sizeof(values));
    result = -1;
    if (fail_result(context, &failed, &result) != VO4_EXCEPTION ||
        failed._token || failed.data || result != -1 ||
        create_pair(context, &values, &nested, &result) ||
        release_nested(context, &nested) ||
        fatal_array(context, &failed, &result) != VO4_FATAL ||
        failed._token || failed.data || result != 2 ||
        destroy_context(context) != VO4_BUSY ||
        release_i32(context, &values) ||
        destroy_context(other) || destroy_context(context))
        return 4;
    close_library(library);
    puts("PASS C/C++ dynamic typed-array consumer");
    return 0;
}
