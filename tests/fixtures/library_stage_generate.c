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
    "struct Box { int32 v_value; } "
    "struct Inner { char4 v_ch; } struct Outer { Inner v_inner; } "
    "exception Failure { int32 v_code; } "
    "export \"C\" int32 caught(c_inout Box v_box) { "
    "try { v_box.v_value = 42; throw Failure(1); } "
    "catch (Failure v_error) { v_box.v_value = v_box.v_value + 1; } "
    "return v_box.v_value; } "
    "export \"C\" int32 caught_nested(c_inout Box v_box) { "
    "try { v_box.v_value = 42; throw Failure(1); } "
    "catch (Failure v_error) { "
    "try { v_box.v_value = v_box.v_value + 1; throw Failure(2); } "
    "catch (Failure v_nested) { v_box.v_value = v_box.v_value + 1; } } "
    "return v_box.v_value; } "
    "export \"C\" int32 uncaught(c_inout Box v_box) { "
    "v_box.v_value = 999; throw Failure(3); } "
    "export \"C\" void combined(c_inout Box v_box, NativeBuffer s_a, NativeBuffer s_b) { "
    "v_box.v_value = 77; s_a[0] = 8; s_b[0] = 9; } "
    "export \"C\" Outer nested(c_inout Outer v_box, NativeBuffer s_a) { "
    "s_a[0] = 9; return v_box; } "
    "export \"C\" char4 exercise(c_inout Box v_box) { "
    "v_box.v_value = 123; unsafe { "
    "NativeResource s_resource = new NativeResource(native_open(), native_release); "
    "List<int64> s_a = new List<int64>(); "
    "List<int64> s_b = new List<int64>(); "
    "return native_bad(s_a, s_b, null); } } "
    "export \"C\" int64 direct() { unsafe { "
    "NativeResource s_resource = new NativeResource(native_open(), native_release); "
    "List<int32> s_a = new List<int32>(); return native_direct(s_a); } } "
    "export \"C\" int64 sum_array(c_array List<int32> w_values) { "
    "int64 v_sum = 0; int64 v_index = 0; "
    "while (v_index < (w_values?.count() ?? 0)) { "
    "v_sum = v_sum + (w_values?.[v_index] ?? 0).toInt64(); "
    "v_index = v_index + 1; } return v_sum; } "
    "export \"C\" int32 update_array(c_array_inout List<int32> w_values) { "
    "w_values?.[0] = (w_values?.[0] ?? 0) + 3; return w_values?.[0] ?? 0; } "
    "export \"C\" int32 update_two_arrays(c_array_inout List<int32> w_left, "
    "c_array_inout List<int32> w_right) { "
    "w_left?.[0] = (w_left?.[0] ?? 0) + 1; "
    "w_right?.[0] = (w_right?.[0] ?? 0) + 2; return 3; } "
    "export \"C\" int32 fail_array(c_array_inout List<int32> w_values) { "
    "w_values?.[0] = 999; throw Failure(4); } "
    "export \"C\" int32 catch_array(c_array_inout List<int32> w_values) { "
    "try { w_values?.[0] = (w_values?.[0] ?? 0) + 10; throw Failure(5); } "
    "catch (Failure v_error) { w_values?.[0] = (w_values?.[0] ?? 0) + v_error.v_code; } "
    "return w_values?.[0] ?? 0; } "
    "export \"C\" int32 update_struct_array(c_array_inout List<Box> w_values) { "
    "Box v_old = w_values?.[0] ?? Box(0); "
    "w_values?.[0] = Box(v_old.v_value + 7); return v_old.v_value + 7; } "
    "export \"C\" int32 update_outer_array(c_array_inout List<Outer> w_values, NativeBuffer s_a) { "
    "s_a[0] = 9; w_values?.[0] = Outer(Inner('Z')); return 42; } "
    "export \"C\" int32 local_caught() { int32 v_local = 3; "
    "try { v_local = 42; throw Failure(6); } "
    "catch (Failure v_error) { v_local = v_local + 1; } return v_local; } "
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
