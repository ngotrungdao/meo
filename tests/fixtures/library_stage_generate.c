#include "compiler.h"
#include <stdio.h>
#include <string.h>

static int package;
static const Vo4Source source = {
    "stage/main.vo4",
    "module stage; "
    "extern \"C\" NativePtr native_open(); "
    "extern \"C\" void native_release(NativePtr v_pointer); "
    "extern \"C\" char4 native_bad(c_inout c_int[]? v_a, c_inout c_int[] v_b, c_in bool[]? v_c); "
    "extern \"C\" int64 native_direct(c_in int32[] v_a); "
    "export \"C\" char4 exercise() { unsafe { "
    "NativeResource s_resource = new NativeResource(native_open(), native_release); "
    "List<int64> s_a = new List<int64>(); "
    "List<int64> s_b = new List<int64>(); "
    "return native_bad(s_a, s_b, null); } } "
    "export \"C\" int64 direct() { unsafe { "
    "NativeResource s_resource = new NativeResource(native_open(), native_release); "
    "List<int32> s_a = new List<int32>(); return native_direct(s_a); } } "
    "export \"C\" int64 value() { return 42; }"
};

static const void *resolve(void *context, const void *requester, const char *name) {
    (void)context; (void)requester; (void)name;
    return NULL;
}
static int load(void *context, const void *owner, const char *name,
                const Vo4Source **sources, size_t *count) {
    (void)context;
    if (owner != &package || strcmp(name, "stage")) return 0;
    *sources = &source;
    *count = 1;
    return 1;
}
/* Header validation is covered by package tests; this probe isolates runtime cleanup. */
static int validate(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    (void)context; (void)generated; (void)declarations; (void)symbols;
    return 1;
}
int main(void) {
    FILE *generated = fopen("stage.c", "wb"), *header = fopen("stage.h", "wb");
    FILE *declarations = tmpfile(), *symbols = tmpfile();
    if (!generated || !header || !declarations || !symbols) return 2;
    int ok = vo4_generate_scoped_native_library_with_options(&source, 1, generated, &package,
        resolve, load, NULL, declarations, symbols, header, validate, NULL, 0);
    if (fclose(generated) || fclose(header)) return 2;
    fclose(declarations);
    fclose(symbols);
    return !ok;
}
