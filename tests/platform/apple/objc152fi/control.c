/* Portable provider for the frozen scalar calls. No Apple imports. */
#ifdef MI_CHECK
static int mi_created, mi_destroyed;
int mi_objects(void) { return mi_created == 2 && mi_destroyed == 2; }
#endif
struct MEOReference { volatile int64_t value; };
static MEOReference *mc_MEOReference_c_newWithValue_(int64_t n) {
    MEOReference *p = malloc(sizeof *p);
#ifdef MI_CHECK
    if (p) ++mi_created;
#endif
    if (p) p->value = n;
    return p;
}
static void mc_release(MEOReference *p) {
#ifdef MI_CHECK
    if (p) ++mi_destroyed;
#endif
    free(p);
}
static int mc_MEOReference_i_firstByte_(MEOReference *p, const unsigned char *data) {
    (void)p;
    return data ? *data : -1;
}
static MEOReference *mc_MEOReference_i_maybe_(MEOReference *p, _Bool present) { return present ? p : NULL; }
static MEOReference *mc_MEOReference_i_copy(MEOReference *p) { return mc_MEOReference_c_newWithValue_(p->value); }
struct MbAnswer mb_MEOReference_c_defaultValue(void) { return (struct MbAnswer){0,21,0}; }
struct MbAnswer mb_MEOReference_i_value(struct MbOwner_MEOReference *box) {
    return (struct MbAnswer){0,box->object->value,0};
}
struct MbAnswer mb_MEOReference_i_setValue_(struct MbOwner_MEOReference *box, int64_t n) {
    box->object->value = n;
    return (struct MbAnswer){0};
}
struct MbAnswer mb_MEOReference_i_add_to_(struct MbOwner_MEOReference *box, int a, int64_t b) {
    (void)box;
    int64_t sum;
    if (__builtin_add_overflow(a, b, &sum)) return (struct MbAnswer){.status=-8};
    return (struct MbAnswer){0,sum,0};
}
struct MbAnswer mb_MEOReference_i_matchesNumber_(struct MbOwner_MEOReference *box, int64_t n) {
    return (struct MbAnswer){0,box->object->value == n,0};
}
struct MbAnswer mb_MEOReference_i_scale_by_(struct MbOwner_MEOReference *box, float x, double y) {
    (void)box;
    return (struct MbAnswer){0,0,x*y};
}
