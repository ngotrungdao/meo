#include "compiler.h"
#include <stdio.h>
#include <string.h>

static int package;
static const MeoSource source = {
    "aliasCase/main.meo",
    "module aliasCase; "
    "extern \"C\" struct Leaf { char4 chValue as \"ch\"; } "
    "extern \"C\" struct Record { Leaf leaf as \"leaf\"; } "
    "extern \"C\" struct WideBox { c_uintmax_t wideValue as \"wide\"; } "
    "extern \"C\" c_owned Record acquire(); "
    "extern \"C\" void release(c_inout Record p); "
    "extern \"C\" c_owned Record copy_bad(c_inout Record aValue, nativeresource bValue, c_in Record again, c_int modeValue); "
    "extern \"C\" c_int wide_result(c_inout WideBox[]? aValue); "
    "extern \"C\" c_owned Record wide_factory(c_inout WideBox[]? aValue); "
    "extern \"C\" void pointer_bad(c_inout c_ptr c_int p, c_inout c_int[] aValue, c_inout Record recordValue); "
    "extern \"C\" c_int owned_pair(c_owned_out Record aValue, c_owned_out Record bValue, c_inout Record oldValue, c_int modeValue); "
    "extern \"C\" char4 owned_bad_result(c_owned_out Record aValue); "
    "extern \"C\" c_uintmax_t owned_wide_result(c_owned_out Record aValue); "
    "exception OwnedError { int64 codeValue; } "
    "extern \"C\" c_int owned_triple(c_owned_out Record aValue, c_owned_out Record bValue, c_owned_out Record cValue, c_inout Record oldValue, c_int modeValue); "
    "extern \"C\" c_owned Record owned_triple_factory(c_owned_out Record aValue, c_owned_out Record bValue, c_owned_out Record cValue, c_inout Record oldValue, c_int modeValue); "
    "export \"C\" int64 triple_exercise(int64 modeValue) { unsafe { "
    "own NativeResource old = new NativeResource(acquire(), release); "
    "own NativeResource aOwner = new NativeResource(null, release); "
    "own NativeResource bOwner = new NativeResource(null, release); "
    "own NativeResource cOwner = new NativeResource(null, release); "
    "if (modeValue < 4) { int64 statusValue = owned_triple(aOwner, bOwner, cOwner, old, modeValue); return statusValue; } "
    "own NativeResource rOwner = new NativeResource(owned_triple_factory(aOwner, bOwner, cOwner, old, modeValue - 4), release); "
    "return 42; } } "
    "export \"C\" int64 owned_exercise(int64 modeValue) { unsafe { "
    "own NativeResource old = new NativeResource(acquire(), release); "
    "own NativeResource aOwner = new NativeResource(null, release); "
    "own NativeResource bOwner = new NativeResource(null, release); "
    "if (modeValue == 6) { owned_bad_result(aOwner); return 42; } "
    "if (modeValue == 8) { owned_wide_result(aOwner); return 42; } "
    "int64 statusValue = owned_pair(aOwner, bOwner, old, modeValue); "
    "if (modeValue == 7) { throw OwnedError(8); } "
    "return statusValue; } } "
    "export \"C\" int64 exercise(int64 modeValue) { unsafe { "
    "own NativeResource aOwner = new NativeResource(acquire(), release); "
    "own NativeResource bOwner = new NativeResource(acquire(), release); "
    "own NativeResource resultOwner = new NativeResource(copy_bad(aOwner, bOwner, aOwner, modeValue), release); "
    "return 42; } } "
    "export \"C\" int64 wide_exercise(int64 modeValue) { "
    "own List<WideBox> dataOwner = new List<WideBox>(); dataOwner.add(WideBox(1)); "
    "unsafe { own NativeResource ownerData = new NativeResource(acquire(), release); "
    "if (modeValue == 0) { wide_result(dataOwner); } "
    "else { own NativeResource newOwner = new NativeResource(wide_factory(dataOwner), release); } "
    "return 42; } } "
    "export \"C\" int64 pointer_exercise() { "
    "own List<int64> dataOwner = new List<int64>(); dataOwner.add(1); "
    "unsafe { NativePtr slotValue; own NativeResource ownerData = new NativeResource(acquire(), release); "
    "pointer_bad(slotValue, dataOwner, ownerData); return 42; } } "
    "export \"C\" int64 value() { return 7; }"
};
static const void *resolve(void *context, const void *requester, const char *name) {
    (void)context; (void)requester; (void)name;
    return NULL;
}
static int load(void *context, const void *owner, const char *name,
                const MeoSource **sources, size_t *count) {
    (void)context;
    if (owner != &package || strcmp(name, "aliasCase")) return 0;
    *sources = &source; *count = 1;
    return 1;
}
/* The application fixture covers header validation and exact C signatures. */
static int validate(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    (void)context; (void)generated; (void)declarations; (void)symbols;
    return 1;
}
int main(void) {
    FILE *generated = fopen("alias.c", "wb"), *header = fopen("alias.h", "wb");
    FILE *declarations = tmpfile(), *symbols = tmpfile();
    if (!generated || !header || !declarations || !symbols) return 2;
    int ok = meo_generate_scoped_native_library_with_options(&source, 1, generated, &package,
        resolve, load, NULL, declarations, symbols, header, validate, NULL, 0);
    if (fclose(generated) || fclose(header)) return 2;
    fclose(declarations); fclose(symbols);
    return !ok;
}
