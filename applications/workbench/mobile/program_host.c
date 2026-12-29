/* Keep the emitted entry private to the host. Never edit program.c. */
#ifdef WB_CHECKS
#define MEO_TRACK_REALLOC
#define MEO_RUNTIME_VALIDATE
#define PROCESS_ARGUMENT_PROBE
#define MEO_ALLOCATION_PROBE_ENTRY wb_unused_test_entry
#include "allocation_probe.c"
#else
#define main sample_main
#include "program.c"
#undef main
#endif

int wb_run(int argc, char **argv) {
#ifdef MEO_PROCESS_ARGV
    int result = sample_main(argc,argv);
#else
    (void)argc;
    (void)argv;
    int result = sample_main();
#endif
#ifdef WB_CHECKS
    if (!attempts || live_count || live_bytes || total_allocations != total_frees) abort();
#endif
    return result;
}
