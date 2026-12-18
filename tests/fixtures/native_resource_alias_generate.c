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
