#include "compiler.h"
#include <stdio.h>
#include <string.h>

static int package;
static const Vo4Source source = {
    "alias/main.vo4",
    "module alias; "
    "extern \"C\" struct Leaf { char4 v_ch as \"ch\"; } "
    "extern \"C\" struct Record { Leaf v_leaf as \"leaf\"; } "
    "extern \"C\" struct WideBox { c_uintmax_t v_wide as \"wide\"; } "
    "extern \"C\" c_owned Record acquire(); "
    "extern \"C\" void release(c_inout Record v_p); "
    "extern \"C\" c_owned Record copy_bad(c_inout Record v_a, nativeresource v_b, c_in Record v_again, c_int v_mode); "
    "extern \"C\" c_int wide_result(c_inout WideBox[]? v_a); "
    "extern \"C\" c_owned Record wide_factory(c_inout WideBox[]? v_a); "
    "extern \"C\" void pointer_bad(c_inout c_ptr c_int v_p, c_inout c_int[] v_a, c_inout Record v_record); "
    "extern \"C\" c_int owned_pair(c_owned_out Record v_a, c_owned_out Record v_b, c_inout Record v_old, c_int v_mode); "
    "extern \"C\" char4 owned_bad_result(c_owned_out Record v_a); "
    "extern \"C\" c_uintmax_t owned_wide_result(c_owned_out Record v_a); "
    "exception OwnedError { int64 v_code; } "
    "extern \"C\" c_int owned_triple(c_owned_out Record v_a, c_owned_out Record v_b, c_owned_out Record v_c, c_inout Record v_old, c_int v_mode); "
    "extern \"C\" c_owned Record owned_triple_factory(c_owned_out Record v_a, c_owned_out Record v_b, c_owned_out Record v_c, c_inout Record v_old, c_int v_mode); "
    "export \"C\" int64 triple_exercise(int64 v_mode) { unsafe { "
    "NativeResource s_old = new NativeResource(acquire(), release); "
    "NativeResource s_a = new NativeResource(null, release); "
    "NativeResource s_b = new NativeResource(null, release); "
    "NativeResource s_c = new NativeResource(null, release); "
    "if (v_mode < 4) { int64 v_status = owned_triple(s_a, s_b, s_c, s_old, v_mode); return v_status; } "
    "NativeResource s_r = new NativeResource(owned_triple_factory(s_a, s_b, s_c, s_old, v_mode - 4), release); "
    "return 42; } } "
    "export \"C\" int64 owned_exercise(int64 v_mode) { unsafe { "
    "NativeResource s_old = new NativeResource(acquire(), release); "
    "NativeResource s_a = new NativeResource(null, release); "
    "NativeResource s_b = new NativeResource(null, release); "
    "if (v_mode == 6) { owned_bad_result(s_a); return 42; } "
    "if (v_mode == 8) { owned_wide_result(s_a); return 42; } "
    "int64 v_status = owned_pair(s_a, s_b, s_old, v_mode); "
    "if (v_mode == 7) { throw OwnedError(8); } "
    "return v_status; } } "
    "export \"C\" int64 exercise(int64 v_mode) { unsafe { "
    "NativeResource s_a = new NativeResource(acquire(), release); "
    "NativeResource s_b = new NativeResource(acquire(), release); "
    "NativeResource s_result = new NativeResource(copy_bad(s_a, s_b, s_a, v_mode), release); "
    "return 42; } } "
    "export \"C\" int64 wide_exercise(int64 v_mode) { "
    "List<WideBox> s_data = new List<WideBox>(); s_data.add(WideBox(1)); "
    "unsafe { NativeResource s_owner = new NativeResource(acquire(), release); "
    "if (v_mode == 0) { wide_result(s_data); } "
    "else { NativeResource s_new = new NativeResource(wide_factory(s_data), release); } "
    "return 42; } } "
    "export \"C\" int64 pointer_exercise() { "
    "List<int64> s_data = new List<int64>(); s_data.add(1); "
    "unsafe { NativePtr v_slot; NativeResource s_owner = new NativeResource(acquire(), release); "
    "pointer_bad(v_slot, s_data, s_owner); return 42; } } "
    "export \"C\" int64 value() { return 7; }"
};
static const void *resolve(void *context, const void *requester, const char *name) {
    (void)context; (void)requester; (void)name;
    return NULL;
}
static int load(void *context, const void *owner, const char *name,
                const Vo4Source **sources, size_t *count) {
    (void)context;
    if (owner != &package || strcmp(name, "alias")) return 0;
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
    int ok = vo4_generate_scoped_native_library_with_options(&source, 1, generated, &package,
        resolve, load, NULL, declarations, symbols, header, validate, NULL, 0);
    if (fclose(generated) || fclose(header)) return 2;
    fclose(declarations); fclose(symbols);
    return !ok;
}
