static void meoHostAllocationFailure(void) { meo_string_failure(); }
static void meoHostReleaseError(const char *label, int64_t code) { meo_release_code(label, code); }
static void meo_process_set_exit_code(uint32_t code) { meo_process_exit_code = code; }
static int meo_process_return_status(void) {
    if (meo_process_exit_code <= INT_MAX) return (int)meo_process_exit_code;
    return -1 - (int)(UINT32_MAX - meo_process_exit_code);
}

#ifdef MEO_HOST_STARTUP
#if defined(__linux__) || (defined(__APPLE__) && defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__) && !defined(MEO_IOS_APP))
#define MEO_PROCESS_ARGV 1
static void meo_process_init(int argc, char **argv) { meo_process_argc = argc; meo_process_argv = argv; }
static int meoHostArgc(void) { return meo_process_argc; }
static char *const *meoHostArgv(void) { return meo_process_argv; }
#endif
#endif
