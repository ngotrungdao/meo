/* Only for the single-context, synchronous mobile UI examples. Check inside
   the library so the real Objective-C, Swift and JNI cleanup paths run. */
#define MEO_LIBRARY_RUNTIME
#define MEO_RUNTIME_VALIDATE
#define MEO_TRACK_REALLOC
#define MEO_ALLOCATION_PROBE_ENTRY shared_unused_entry
static int sample_main(void) { return 1; }
#define meo_p6_shared_context_destroy shared_checked_destroy_impl
#include "../../../memory/allocations/providers/allocation_probe.c"
#undef meo_p6_shared_context_destroy

MEO_LIBRARY_EXPORT int32_t meo_p6_shared_context_destroy(MeoLibraryContext *context) {
    int32_t status = shared_checked_destroy_impl(context);
    if (status != MEO_LIBRARY_OK || !attempts || live_count || live_bytes ||
        total_allocations != total_frees) abort();
    attempts = 0;
    return status;
}
