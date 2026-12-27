#include "bindings.h"
#include "types.h"
#include <assert.h>
#ifdef MI_CHECK
#include <string.h>
static int boxes, retired, drops, pools, drained;
static int fail_once;
int mi_failure(const char *name) {
    if (!fail_once || strcmp(name, "prepare")) return 0;
    fail_once = 0;
    return 1;
}
void mi_event(const char *name) {
    if (!strcmp(name, "owner_open")) ++boxes;
    if (!strcmp(name, "owner_close")) ++retired;
    if (!strcmp(name, "release")) ++drops;
    if (!strcmp(name, "pool_enter")) ++pools;
    if (!strcmp(name, "pool_leave")) ++drained;
}
#endif
typedef struct MbOwner_MEOReference *MEOProbeHandle;
static long long ref_get(MEOProbeHandle p) {
    struct MbAnswer a = mb_MEOReference_i_value(p);
    assert(!a.status);
    return a.integer;
}
#include "workload.h"
static int exercise(void) {
    MEOProbeHandle p = NULL, q = NULL;
#ifdef MI_CHECK
    fail_once = 1;
    assert(mb_MEOReference_c_newWithValue_(1, &p) == -9 && !p && !fail_once);
    assert(mb_MEOReference_i_firstByte_(NULL, 1, 0).status == -1);
    assert(mb_MEOReference_i_maybe_(NULL, 1).status == -1);
#endif
    assert(!mb_MEOReference_c_newWithValue_(21, &p) && p);
    assert(measure_get(p) == 21);
    assert(mb_MEOReference_c_defaultValue().integer == 21);
    assert(!mb_MEOReference_i_setValue_(p,41).status);
    assert(mb_MEOReference_i_add_to_(p,-1,43).integer == 42);
    assert(mb_MEOReference_i_matchesNumber_(p,41).integer == 1);
    assert(mb_MEOReference_i_matchesNumber_(p,-1).integer == 0);
    uint64_t t = now_ns();
    assert(mb_MEOReference_i_scale_by_(p,1.625f,2.0).real == 3.25);
    assert(mb_MEOReference_i_firstByte_(p,1,255).integer == 255);
    assert(mb_MEOReference_i_firstByte_(p,0,0).integer == -1);
    assert(mb_MEOReference_i_maybe_(p,1).integer == 1);
    assert(mb_MEOReference_i_maybe_(p,0).integer == 0);
    printf("conversions_ns=%llu\n",(unsigned long long)(now_ns()-t));
#ifdef MI_CHECK
    fail_once = 1;
    assert(mb_MEOReference_i_copy(p, &q) == -9 && !q && !fail_once && ref_get(p) == 41);
#endif
    t = now_ns();
    assert(!mb_MEOReference_i_copy(p,&q) && q && p!=q);
    printf("copy_ns=%llu\n",(unsigned long long)(now_ns()-t));
    assert(!mb_MEOReference_i_setValue_(p,99).status);
    assert(!mb_release_MEOReference(p));
    assert(ref_get(q)==41 && !mb_release_MEOReference(q));
#ifdef MI_CHECK
    assert(mi_objects() && boxes == 2 && retired == boxes && drops == 2 && pools && pools == drained);
    printf("ledger=%d,%d,%d,%d,%d\n", boxes, retired, drops, pools, drained);
#endif
    return 0;
}
