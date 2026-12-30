/* A deterministic allocator with explicit object lifetimes. Freed slots are
   reused immediately, even on hosts whose malloc quarantines freed storage.
   COMBO_REAL_ALLOC instead exercises actual malloc/free (also under ASan). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
struct Combo { uint32_t ch; int mode; };
static struct Combo combo_pool[16], *combo_live[16];
static int combo_opens, combo_meo_frees, combo_c_frees, combo_calls, combo_reuses;
static void combo_event(int c) {
    FILE *f = fopen("combo-calls", "ab");
    if (!f || fputc(c, f) == EOF || fclose(f)) abort();
}
struct Combo *combo_open(int mode) {
    for (int i = 0; i < 16; ++i) if (!combo_live[i]) {
#ifdef COMBO_REAL_ALLOC
        struct Combo *p = malloc(sizeof(*p));
        if (!p) abort();
#else
        struct Combo *p = &combo_pool[i];
#endif
        combo_live[i] = p; p->ch = 65; p->mode = mode;
        ++combo_opens; combo_event('O'); return p;
    }
    abort();
}
static void combo_free(struct Combo *p, int consumed) {
    if (!p) abort();
    for (int i = 0; i < 16; ++i) if (combo_live[i] == p) {
        combo_live[i] = NULL; p->ch = 0xd800;
        if (consumed) ++combo_c_frees; else ++combo_meo_frees;
        combo_event(consumed ? 'C' : 'V');
#ifdef COMBO_REAL_ALLOC
        free(p);
#endif
        return;
    }
    abort(); /* duplicate, foreign or already freed handle */
}
void combo_close(struct Combo *p) { combo_free(p, 0); }
/* modes: retained/consumed, input alias, duplicates in either order, result
   alias, NULL status, invalid independent scalar, invalid staged array,
   invalid retained pointee. All distinct outputs belong to the caller on
   EVERY return; aliases deliberately violate that unsafe binding contract. */
static struct Combo *combo_outputs(struct Combo *input, struct Combo **a,
        struct Combo **b, struct Combo **c, uint32_t *ch, uintmax_t *values,
        int mode, int factory) {
    if (*a || *b || *c || a == b || a == c || b == c) abort();
    ++combo_calls; combo_event('T');
    int take = mode == 1 || mode == 3 || mode == 5 || mode == 7 ||
               mode == 8 || mode == 10 || mode == 12 || mode == 14 ||
               mode == 15 || mode == 17 || mode == 19;
    /* Compare integer addresses, never read an indeterminate freed pointer. */
    uintptr_t old = (uintptr_t)input;
    if (take) combo_free(input, 1);
    *a = mode == 2 || mode == 16 ? input : combo_open(0);
    if (take && (uintptr_t)*a == old) ++combo_reuses;
    *b = mode == 3 || mode == 4 || mode == 14 || mode == 15 ? *a : combo_open(0);
    *c = mode == 18 || mode == 19 ? *b : combo_open(0);
    if (mode == 8 || mode == 9 || mode == 10) *ch = 0xd800;
    else *ch = 66;
    values[0] = mode == 17 || mode == 20 ? 1234567 : 9;
    if (mode == 13) input->ch = 0xd800;
    if (!factory) return take ? *a : NULL;
    if (mode == 5 || mode == 15) return *a;
    if (mode == 6) return input;
    if (mode == 11 || mode == 12) return NULL;
    return combo_open(0);
}
_Bool combo_call(struct Combo *p, struct Combo **a, struct Combo **b,
        struct Combo **c, uint32_t *ch, uintmax_t *values, int mode) {
    return combo_outputs(p, a, b, c, ch, values, mode, 0) != NULL;
}
int combo_status(struct Combo *p, struct Combo **a, struct Combo **b,
        struct Combo **c, uint32_t *ch, uintmax_t *values, int mode) {
    return combo_call(p, a, b, c, ch, values, mode) ? -7 : 0;
}
int combo_literal_eq(struct Combo *p, struct Combo **a, struct Combo **b,
        struct Combo **c, uint32_t *ch, uintmax_t *values, int mode) {
    return combo_status(p, a, b, c, ch, values, mode);
}
int combo_literal_ne(struct Combo *p, struct Combo **a, struct Combo **b,
        struct Combo **c, uint32_t *ch, uintmax_t *values, int mode) {
    return combo_call(p, a, b, c, ch, values, mode) ? 42 : -7;
}
void combo_always(struct Combo *p, struct Combo **a, struct Combo **b,
        struct Combo **c, uint32_t *ch, uintmax_t *values, int mode) {
    if (!combo_call(p, a, b, c, ch, values, mode)) abort();
}
struct Combo *combo_factory(struct Combo *p, struct Combo **a, struct Combo **b,
        struct Combo **c, uint32_t *ch, uintmax_t *values, int mode) {
    return combo_outputs(p, a, b, c, ch, values, mode, 1);
}
struct Combo *combo_factory_null(struct Combo *p, struct Combo **a, struct Combo **b,
        struct Combo **c, uint32_t *ch, uintmax_t *values, int mode) {
    return combo_factory(p, a, b, c, ch, values, mode);
}
struct Combo *combo_direct(struct Combo *p, int mode) {
    ++combo_calls; combo_event('T');
    uintptr_t old = (uintptr_t)p;
    if (mode == 1 || mode == 3) combo_free(p, 1);
    if (mode == 3 || mode == 4) return NULL;
    struct Combo *result = mode == 2 ? p : combo_open(0);
    if (mode == 1 && (uintptr_t)result == old) ++combo_reuses;
    return result;
}
struct Combo *combo_direct_null(struct Combo *p, int mode) {
    return combo_direct(p, mode);
}
struct Combo *combo_pair(struct Combo *a, struct Combo *b,
                         struct Combo **out, int mode) {
    ++combo_calls; combo_event('T');
    uintptr_t old = (uintptr_t)(mode ? b : a);
    if (mode) combo_free(b, 1); else combo_free(a, 1);
    *out = combo_open(0);
    if ((uintptr_t)*out == old) ++combo_reuses;
    if (mode == 2) a->ch = 0xd800;
    return mode ? combo_open(0) : NULL;
}
struct Combo *combo_pair_always(struct Combo *a, struct Combo *b,
                                struct Combo **out, int mode) {
    ++combo_calls; combo_event('T');
    uintptr_t old = (uintptr_t)a;
    combo_free(a, 1);
    if (mode) combo_free(b, 1);
    *out = combo_open(0);
    if ((uintptr_t)*out == old) ++combo_reuses;
    return mode ? combo_open(0) : NULL;
}
int combo_mixed(struct Combo *input, struct Combo **out, int result) {
    ++combo_calls; combo_event('T');
    if (result) {
        *out = input; /* The zero-only output becomes stale and is ineligible. */
        combo_free(input, 1);
    } else {
        *out = combo_open(0);
    }
    return result;
}

/* A failed call still hands back one live, unconditionally owned output. */
int combo_partial(struct Combo **first, struct Combo **second) {
    if (*first || *second || first == second) abort();
    *first = combo_open(0);
    return -7;
}
