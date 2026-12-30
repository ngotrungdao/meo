/* Arm only the next copy. Both managed fields must unwind before the catch. */
static size_t copy_live;
static unsigned copy_checks;

void denyCopyAllocation(int64_t offset) {
    copy_live = live_count;
    fail_at = attempts + (unsigned)offset;
}

void checkCopyCleanup(void) {
    if (live_count != copy_live || attempts < fail_at)
        probe_exit(81);
    fail_at = 0;
    ++copy_checks;
}

static int probe_managed_struct_copy(void) {
    int result = sample_main();
    if (result) return result;
    return copy_checks == 3 && !live_count ? 0 : 82;
}
