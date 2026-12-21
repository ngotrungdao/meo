#include "compiler.h"
#include <string.h>

static int package;
static const Vo4Source source = {
    "pilot/main.vo4",
    "module pilot; import builtin.console { print }; "
    "extern \"C\" struct Leaf { char4 v_ch as \"ch\"; } "
    "extern \"C\" struct Item { char4 v_ch as \"ch\"; c_int v_mode as \"mode\"; Leaf v_leaf as \"leaf\"; } "
    "extern \"C\" struct Other { char4 v_ch as \"ch\"; } "
    "extern \"C\" c_owned Item acquire(c_int v_mode); "
    "extern \"C\" void release(c_inout Item v_p); "
    "extern \"C\" bool queue_take(c_take_if_true Item v_p); "
    "extern \"C\" bool queue_false(c_take_if_false Item v_p); "
    "extern \"C\" c_int status_zero(c_take_if_zero Item v_p); "
    "extern \"C\" c_int status_nonzero(c_take_if_nonzero Item v_p); "
    "extern \"C\" bool queue_always(c_take_always Item v_p); "
    "extern \"C\" void consume(c_take_always Item v_p); "
    "extern \"C\" c_borrow char4 pointer_bad(c_take_if_nonnull Item v_p); "
    "extern \"C\" c_owned Other acquire_other(); "
    "extern \"C\" void release_other(c_inout Other v_p); "
    "extern \"C\" bool mixed(c_take_if_true Item v_p, c_in Other v_other, c_inout char4 v_ch); "
    "extern \"C\" c_int status_mixed(c_take_if_nonzero Item v_p, c_in Other v_other, c_inout char4 v_ch); "
    "export \"C\" int64 exercise(int64 v_mode) { unsafe { "
    "NativeResource s_item = new NativeResource(acquire(v_mode), release); "
    "if (v_mode == 4) { NativeBuffer s_b = new NativeBuffer(1); print(s_b[2]); } "
    "bool v_taken = queue_take(transfer s_item); "
    "if (v_mode == 5 || v_mode == 6 || v_mode == 9) { "
    "NativeBuffer s_after = new NativeBuffer(1); print(s_after[2]); } "
    "if (v_taken == s_item.isOpen()) { NativeBuffer s_bad = new NativeBuffer(1); print(s_bad[2]); } "
    "return 42; } } "
    "export \"C\" int64 exercise_mixed(int64 v_mode) { unsafe { "
    "NativeResource s_item = new NativeResource(acquire(v_mode), release); "
    "NativeResource s_other = new NativeResource(acquire_other(), release_other); "
    "char4 v_ch = 'A'; mixed(transfer s_item, s_other, v_ch); return 42; } } "
    "export \"C\" int64 exercise_status_mixed(int64 v_mode) { unsafe { "
    "NativeResource s_item = new NativeResource(acquire(v_mode), release); "
    "NativeResource s_other = new NativeResource(acquire_other(), release_other); "
    "char4 v_ch = 'A'; status_mixed(transfer s_item, s_other, v_ch); return 42; } } "
    "export \"C\" int64 exercise_false(int64 v_mode) { unsafe { "
    "NativeResource s_item = new NativeResource(acquire(v_mode), release); "
    "bool v_taken = queue_false(transfer s_item); "
    "if (v_mode == 4) { NativeBuffer s_false_post = new NativeBuffer(1); print(s_false_post[2]); } "
    "if (v_taken != s_item.isOpen()) { NativeBuffer s_false_open = new NativeBuffer(1); print(s_false_open[2]); } "
    "return 42; } } "
    "export \"C\" int64 exercise_always(int64 v_mode) { unsafe { "
    "NativeResource s_item = new NativeResource(acquire(v_mode), release); "
    "if (v_mode == 0) { queue_always(transfer s_item); } "
    "else { consume(transfer s_item); } "
    "if (v_mode == 4) { NativeBuffer s_post = new NativeBuffer(1); print(s_post[2]); } "
    "if (s_item.isOpen()) { NativeBuffer s_open = new NativeBuffer(1); print(s_open[2]); } "
    "return 42; } } "
    "export \"C\" int64 exercise_pointer_bad() { unsafe { "
    "NativeResource s_item = new NativeResource(acquire(0), release); "
    "pointer_bad(transfer s_item); return 42; } } "
    "export \"C\" int64 exercise_status(int64 v_mode, bool v_nonzero) { unsafe { "
    "NativeResource s_item = new NativeResource(acquire(v_mode), release); "
    "if (v_nonzero) { status_nonzero(transfer s_item); } "
    "else { status_zero(transfer s_item); } "
    "if (v_mode >= 2) { NativeBuffer s_post = new NativeBuffer(1); print(s_post[2]); } "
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
    if (owner != &package || strcmp(name, "pilot")) return 0;
    *sources = &source; *count = 1;
    return 1;
}
/* Exact header validation is covered by the application fixture. */
static int validate(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    (void)context; (void)generated; (void)declarations; (void)symbols;
    return 1;
}
int main(void) {
    FILE *generated = fopen("pilot.c", "wb"), *header = fopen("pilot.h", "wb");
    FILE *declarations = tmpfile(), *symbols = tmpfile();
    if (!generated || !header || !declarations || !symbols) return 2;
    int ok = vo4_generate_scoped_native_library_with_options(&source, 1, generated, &package,
        resolve, load, NULL, declarations, symbols, header, validate, NULL, 0);
    if (fclose(generated) || fclose(header)) return 2;
    fclose(declarations); fclose(symbols);
    return !ok;
}
