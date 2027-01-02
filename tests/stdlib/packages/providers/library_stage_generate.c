#include "compiler.h"
#include <stdio.h>
#include <string.h>

static int package;
static const MeoSource source = {
    "stage/main.meo",
    "module stage; "
    "extern \"C\" NativePtr native_open(); "
    "extern \"C\" void native_release(NativePtr pointerValue); "
    "extern \"C\" char4 native_bad(c_inout c_int[]? aValue, c_inout c_int[] bValue, c_in bool[]? cValue); "
    "extern \"C\" int64 native_direct(c_in int32[] aValue); "
    "record Box { int32 valueData; } "
    "record Inner { char4 chValue; } record Outer { Inner innerValue; } "
    "exception Failure { int32 codeValue; } "
    "export \"C\" int32 caught(c_inout Box boxValue) { "
    "try { boxValue.valueData = 42; throw Failure(1); } "
    "catch (Failure errorValue) { boxValue.valueData = boxValue.valueData + 1; } "
    "return boxValue.valueData; } "
    "export \"C\" int32 caught_nested(c_inout Box boxValue) { "
    "try { boxValue.valueData = 42; throw Failure(1); } "
    "catch (Failure errorValue) { "
    "try { boxValue.valueData = boxValue.valueData + 1; throw Failure(2); } "
    "catch (Failure nestedValue) { boxValue.valueData = boxValue.valueData + 1; } } "
    "return boxValue.valueData; } "
    "export \"C\" int32 uncaught(c_inout Box boxValue) { "
    "boxValue.valueData = 999; throw Failure(3); } "
    "export \"C\" void combined(c_inout Box boxValue, own NativeBuffer aOwner, own NativeBuffer bOwner) { "
    "boxValue.valueData = 77; aOwner[0] = 8; bOwner[0] = 9; } "
    "export \"C\" Outer nested(c_inout Outer boxValue, own NativeBuffer aOwner) { "
    "aOwner[0] = 9; return boxValue; } "
    "export \"C\" char4 exercise(c_inout Box boxValue) { "
    "boxValue.valueData = 123; unsafe { "
    "own NativeResource resource = new NativeResource(native_open(), native_release); "
    "own List<int64> aOwner = new List<int64>(); "
    "own List<int64> bOwner = new List<int64>(); "
    "return native_bad(aOwner, bOwner, null); } } "
    "export \"C\" int64 direct() { unsafe { "
    "own NativeResource resource = new NativeResource(native_open(), native_release); "
    "own List<int32> aOwner = new List<int32>(); return native_direct(aOwner); } } "
    "export \"C\" int64 sum_array(c_array weak List<int32> values) { "
    "int64 sumValue = 0; int64 indexValue = 0; "
    "while (indexValue < (values?.count() ?? 0)) { "
    "sumValue = sumValue + (values?.[indexValue] ?? 0).toInt64(); "
    "indexValue = indexValue + 1; } return sumValue; } "
    "export \"C\" int32 update_array(c_array_inout weak List<int32> values) { "
    "values?.[0] = (values?.[0] ?? 0) + 3; return values?.[0] ?? 0; } "
    "export \"C\" int32 update_two_arrays(c_array_inout weak List<int32> leftView, "
    "c_array_inout weak List<int32> rightView) { "
    "leftView?.[0] = (leftView?.[0] ?? 0) + 1; "
    "rightView?.[0] = (rightView?.[0] ?? 0) + 2; return 3; } "
    "export \"C\" int32 fail_array(c_array_inout weak List<int32> values) { "
    "values?.[0] = 999; throw Failure(4); } "
    "export \"C\" int32 catch_array(c_array_inout weak List<int32> values) { "
    "try { values?.[0] = (values?.[0] ?? 0) + 10; throw Failure(5); } "
    "catch (Failure errorValue) { values?.[0] = (values?.[0] ?? 0) + errorValue.codeValue; } "
    "return values?.[0] ?? 0; } "
    "export \"C\" int32 update_struct_array(c_array_inout weak List<Box> values) { "
    "Box oldValue = values?.[0] ?? Box(0); "
    "values?.[0] = Box(oldValue.valueData + 7); return oldValue.valueData + 7; } "
    "export \"C\" int32 update_outer_array(c_array_inout weak List<Outer> values, own NativeBuffer aOwner) { "
    "aOwner[0] = 9; values?.[0] = Outer(Inner('Z')); return 42; } "
    "export \"C\" int32 local_caught() { int32 localValue = 3; "
    "try { localValue = 42; throw Failure(6); } "
    "catch (Failure errorValue) { localValue = localValue + 1; } return localValue; } "
    "export \"C\" int64 value() { return 42; }"
};

static const void *resolve(void *context, const void *requester, const char *name) {
    (void)context; (void)requester; (void)name;
    return NULL;
}
static int load(void *context, const void *owner, const char *name,
                const MeoSource **sources, size_t *count) {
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
    int ok = meo_generate_scoped_native_library_with_options(&source, 1, generated, &package,
        resolve, load, NULL, declarations, symbols, header, validate, NULL, 0);
    if (fclose(generated) || fclose(header)) return 2;
    fclose(declarations);
    fclose(symbols);
    return !ok;
}
