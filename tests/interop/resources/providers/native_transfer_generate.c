#include "compiler.h"
#include <string.h>

static int package;
static const MeoSource source = {
    "pilot/main.meo",
    "module pilot; import builtin.console { print }; "
    "extern \"C\" struct Leaf { char4 chValue as \"ch\"; } "
    "extern \"C\" struct Item { char4 chValue as \"ch\"; c_int modeValue as \"mode\"; Leaf leaf as \"leaf\"; } "
    "extern \"C\" struct Other { char4 chValue as \"ch\"; } "
    "extern \"C\" c_owned Item acquire(c_int modeValue); "
    "extern \"C\" void release(c_inout Item p); "
    "extern \"C\" bool queue_take(c_take_if_true Item p); "
    "extern \"C\" bool queue_false(c_take_if_false Item p); "
    "extern \"C\" c_int status_zero(c_take_if_zero Item p); "
    "extern \"C\" c_int status_nonzero(c_take_if_nonzero Item p); "
    "extern \"C\" bool queue_always(c_take_always Item p); "
    "extern \"C\" void consume(c_take_always Item p); "
    "extern \"C\" c_borrow char4 pointer_bad(c_take_if_nonnull Item p); "
    "extern \"C\" c_owned Other acquire_other(); "
    "extern \"C\" void release_other(c_inout Other p); "
    "extern \"C\" bool mixed(c_take_if_true Item p, c_in Other otherValue, c_inout char4 chValue); "
    "extern \"C\" c_int status_mixed(c_take_if_nonzero Item p, c_in Other otherValue, c_inout char4 chValue); "
    "export \"C\" int64 exercise(int64 modeValue) { unsafe { "
    "own NativeResource itemOwner = new NativeResource(acquire(modeValue), release); "
    "if (modeValue == 4) { own NativeBuffer bOwner = new NativeBuffer(1); print(bOwner[2]); } "
    "bool taken = queue_take(transfer itemOwner); "
    "if (modeValue == 5 || modeValue == 6 || modeValue == 9) { "
    "own NativeBuffer afterOwner = new NativeBuffer(1); print(afterOwner[2]); } "
    "if (taken == itemOwner.isOpen()) { own NativeBuffer badOwner = new NativeBuffer(1); print(badOwner[2]); } "
    "return 42; } } "
    "export \"C\" int64 exercise_mixed(int64 modeValue) { unsafe { "
    "own NativeResource itemOwner = new NativeResource(acquire(modeValue), release); "
    "own NativeResource otherOwner = new NativeResource(acquire_other(), release_other); "
    "char4 chValue = 'A'; mixed(transfer itemOwner, otherOwner, chValue); return 42; } } "
    "export \"C\" int64 exercise_status_mixed(int64 modeValue) { unsafe { "
    "own NativeResource itemOwner = new NativeResource(acquire(modeValue), release); "
    "own NativeResource otherOwner = new NativeResource(acquire_other(), release_other); "
    "char4 chValue = 'A'; status_mixed(transfer itemOwner, otherOwner, chValue); return 42; } } "
    "export \"C\" int64 exercise_false(int64 modeValue) { unsafe { "
    "own NativeResource itemOwner = new NativeResource(acquire(modeValue), release); "
    "bool taken = queue_false(transfer itemOwner); "
    "if (modeValue == 4) { own NativeBuffer owned_falschild_post = new NativeBuffer(1); print(owned_falschild_post[2]); } "
    "if (taken != itemOwner.isOpen()) { own NativeBuffer owned_falschild_open = new NativeBuffer(1); print(owned_falschild_open[2]); } "
    "return 42; } } "
    "export \"C\" int64 exercise_always(int64 modeValue) { unsafe { "
    "own NativeResource itemOwner = new NativeResource(acquire(modeValue), release); "
    "if (modeValue == 0) { queue_always(transfer itemOwner); } "
    "else { consume(transfer itemOwner); } "
    "if (modeValue == 4) { own NativeBuffer post = new NativeBuffer(1); print(post[2]); } "
    "if (itemOwner.isOpen()) { own NativeBuffer open = new NativeBuffer(1); print(open[2]); } "
    "return 42; } } "
    "export \"C\" int64 exercise_pointer_bad() { unsafe { "
    "own NativeResource itemOwner = new NativeResource(acquire(0), release); "
    "pointer_bad(transfer itemOwner); return 42; } } "
    "export \"C\" int64 exercise_status(int64 modeValue, bool nonzeroValue) { unsafe { "
    "own NativeResource itemOwner = new NativeResource(acquire(modeValue), release); "
    "if (nonzeroValue) { status_nonzero(transfer itemOwner); } "
    "else { status_zero(transfer itemOwner); } "
    "if (modeValue >= 2) { own NativeBuffer post = new NativeBuffer(1); print(post[2]); } "
    "return 42; } } "
    "export \"C\" int64 value() { return 7; }"
};
static const void *resolve(void *context, const void *requester, const char *name) {
    (void)context; (void)requester; (void)name;
    return NULL;
}
static int load(void *context, const void *owner, const char *name,
                const MeoSource **sources, size_t *count) {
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
    int ok = meo_generate_scoped_native_library_with_options(&source, 1, generated, &package,
        resolve, load, NULL, declarations, symbols, header, validate, NULL, 0);
    if (fclose(generated) || fclose(header)) return 2;
    fclose(declarations); fclose(symbols);
    return !ok;
}
