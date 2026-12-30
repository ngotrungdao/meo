#define MEO_ALLOCATION_PROBE_ENTRY run_program
#include "../../../memory/allocations/providers/allocation_probe.c"
#include "provider.c"

/* Only the four field copies use meo_string_append here. Overwrite and
   release the native source as soon as the last append finishes. */
static unsigned fields, released_source, row_drops, field_drops;
static int dropping;
__attribute__((no_instrument_function))
void __cyg_profile_func_enter(void *fn, void *caller) {
    (void)caller;
    if (fn == (void *)meo_struct_drop_4c6162656c) {
        ++row_drops;
        dropping = 1;
    }
    if (dropping && fn == (void *)meo_string_release) ++field_drops;
}
__attribute__((no_instrument_function))
void __cyg_profile_func_exit(void *fn, void *caller) {
    (void)caller;
    if (fn == (void *)meo_struct_drop_4c6162656c) dropping = 0;
    if (fn == (void *)meo_string_append && source && ++fields == 4) {
        forget();
        ++released_source;
    }
}
static void balanced(void) {
    if (source || opened != closed || meo_reply_current || live_count || total_allocations != total_frees ||
        dropping || field_drops != 2 * row_drops) abort();
    fprintf(stderr, "owners %d releases %d pending 0\n", opened, closed);
    fprintf(stderr, "copied %u retired %u row_drops %u field_drops %u\n",
            fields, released_source, row_drops, field_drops);
}
int main(int argc, char **argv) {
    if (atexit(balanced)) return 91;
    return run_program(argc, argv);
}
