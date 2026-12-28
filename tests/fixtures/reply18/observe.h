/* Defined after the emitted unit so the observer can use real type
   identities. This fixture's only string append is into a freshly
   initialized list field, including the empty or failed final field. */
static int is_person(void *p) {
    return meo_payload((MeoAllocation *)p)->type == &meo_class_506572736f6e_type;
}
static size_t initialized, dropped, stack_span, weak_calls;
static int omit_drop;
static __thread uintptr_t baseline;
__attribute__((no_instrument_function))
void __cyg_profile_func_enter(void *fn, void *caller) {
    (void)caller;
    uintptr_t here = (uintptr_t)__builtin_frame_address(0);
    if (fn == (void *)start) baseline = here;
    if (baseline && here < baseline && baseline - here > stack_span)
        stack_span = baseline - here;
    if (fn == (void *)meo_string_append) ++initialized;
    if (fn == (void *)meo_weak_release) ++weak_calls;
    if (fn == (void *)meo_list_drop_text) {
        if (omit_drop) omit_drop = 0;
        else ++dropped;
    }
}
__attribute__((no_instrument_function))
void __cyg_profile_func_exit(void *fn, void *caller) {
    (void)caller;
    if (fn == (void *)end_call) baseline = 0;
}
static void check_resources(void) {
    const char *names[] = {"other", "objects", "controls", "keys", "id_arrays",
                           "descriptors", "outputs", "text", "storage"};
    for (int k = 0; k < Kinds; ++k) {
        Resource r = resources[k];
        if (r.opened != r.closed || r.allocated != r.released) {
            fprintf(stderr, "unbalanced %s\n", names[k]);
            abort();
        }
        fprintf(stderr, "%s %zu %s_bytes %zu\n", names[k], r.closed, names[k], r.released);
    }
    fprintf(stderr, "fields %zu drops %zu persons %zu revoked_slots %zu stack_span %zu\n",
            initialized, dropped, people_freed, resources[IDs].released / sizeof(uint64_t), stack_span);
    fprintf(stderr, "weak_release_calls %zu\n", weak_calls);
    if (initialized != dropped) {
        fputs("missing field destruction\n", stderr);
        probe_exit(98);
    }
}
