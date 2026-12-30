/* allocation_probe.c includes this as program.c. Launch with the generated
   UIKit entry point, then call the synchronous bridge on the host stack. */
#undef main
#define MEO_IOS_APP 1
#include "launch.c"
#undef main

#ifdef MEO_PROCESS_ARGV
static int sample_main(int argc, char **argv) {
    if (meo_program_main(argc, argv)) return 1;
#else
static int sample_main(void) {
    if (meo_program_main()) return 1;
#endif
    for (int i = 0; i < 2; ++i) {
        meo_ios_application_did_become_active();
        if (meo_current || meo_ios_host_callback || live_count || live_bytes ||
            total_allocations != total_frees || !meo_co_clear_runtime()) return 2;
    }
    return 0;
}
