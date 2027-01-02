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

typedef meo_status (*ContextCreate)(meo_context **);
typedef meo_status (*ContextDestroy)(meo_context *);
typedef meo_status (*CreatePair)(meo_context *,
        meo_p13_structexports_array_int32 *,
        meo_p13_structexports_array_meo_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 *,
        int32_t *);
typedef meo_status (*CreateEmpty)(meo_context *, meo_p13_structexports_array_int32 *);
typedef meo_status (*FailResult)(meo_context *,
        meo_p13_structexports_array_int32 *, int32_t *);
typedef meo_status (*FatalArray)(meo_context *,
        meo_p13_structexports_array_int32 *, int32_t *);
typedef meo_status (*ReleaseInt32)(meo_context *, meo_p13_structexports_array_int32 *);
typedef meo_status (*ReleaseNested)(meo_context *,
        meo_p13_structexports_array_meo_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 *);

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
    BIND_FUNCTION(create_context, ContextCreate, "meo_p13_structexports_context_create");
    BIND_FUNCTION(destroy_context, ContextDestroy, "meo_p13_structexports_context_destroy");
    BIND_FUNCTION(create_pair, CreatePair, "meo_p13_structexports_create_output_pair");
    BIND_FUNCTION(create_empty, CreateEmpty, "meo_p13_structexports_create_empty_array");
    BIND_FUNCTION(fail_result, FailResult, "meo_p13_structexports_fail_array_result");
    BIND_FUNCTION(fatal_array, FatalArray, "meo_p13_structexports_fatal_array_result");
    BIND_FUNCTION(release_i32, ReleaseInt32, "meo_p13_structexports_array_release_int32");
    BIND_FUNCTION(release_nested, ReleaseNested,
        "meo_p13_structexports_array_release_meo_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564");

    meo_context *context = NULL, *other = NULL;
    meo_p13_structexports_array_int32 values = {0}, stale = {0}, empty = {0}, failed = {0};
    meo_p13_structexports_array_meo_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 nested = {0};
    int32_t result = -1;
    if (create_context(&context) || create_context(&other) ||
        create_pair(context, &values, &nested, &result) || result != 2 ||
        values.length != 2 || values.data[0] != 17 || values.data[1] != 19 ||
        nested.length != 1 || nested.data[0].valueData.countValue != 23 ||
        nested.data[0].markerValue != UINT32_C(0x71) ||
        destroy_context(context) != MEO_BUSY)
        return 3;
    stale = values;
    if (release_i32(other, &values) != MEO_INVALID_ARGUMENT ||
        release_i32(context, &values) != MEO_OK ||
        release_i32(context, &values) != MEO_INVALID_ARGUMENT ||
        release_nested(context, &nested) != MEO_OK ||
        create_pair(context, &values, &nested, &result) ||
        release_i32(context, &stale) != MEO_INVALID_ARGUMENT ||
        release_i32(context, &values) != MEO_OK ||
        release_nested(context, &nested) != MEO_OK ||
        create_empty(context, &empty) || empty.data || empty.length ||
        empty.element_size != sizeof(int32_t) || !empty._token ||
        release_i32(context, &empty))
        return 4;
    result = 89;
    if (create_pair(context, &values,
            (meo_p13_structexports_array_meo_t7374727563746578706f727473_m7374727563746578706f727473_s4e6573746564 *)(void *)&values,
            &result) != MEO_INVALID_ARGUMENT ||
        result != 89 || values._token || values.data || values.length)
        return 5;
    if (create_pair(context,
            (meo_p13_structexports_array_int32 *)(void *)&result,
            &nested, &result) != MEO_INVALID_ARGUMENT || result != 89)
        return 6;
    values.data = (int32_t *)(uintptr_t)1;
    values.length = 1;
    if (create_empty(context, &values) != MEO_INVALID_ARGUMENT ||
        values.data != (int32_t *)(uintptr_t)1 || values.length != 1)
        return 7;
    memset(&values, 0, sizeof(values));
    result = -1;
    if (fail_result(context, &failed, &result) != MEO_EXCEPTION ||
        failed._token || failed.data || result != -1 ||
        create_pair(context, &values, &nested, &result) ||
        release_nested(context, &nested) ||
        fatal_array(context, &failed, &result) != MEO_FATAL ||
        failed._token || failed.data || result != 2 ||
        destroy_context(context) != MEO_BUSY ||
        release_i32(context, &values) ||
        destroy_context(other) || destroy_context(context))
        return 4;
    close_library(library);
    puts("PASS C/C++ dynamic typed-array consumer");
    return 0;
}
