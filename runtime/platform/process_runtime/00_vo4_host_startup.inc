static void vo4HostAllocationFailure(void) { vo_string_failure(); }
static void vo4HostReleaseError(const char *label, int64_t code) { vo_release_code(label, code); }
static void vo_process_set_exit_code(uint32_t code) { vo_process_exit_code = code; }
static int vo_process_return_status(void) {
    if (vo_process_exit_code <= INT_MAX) return (int)vo_process_exit_code;
    return -1 - (int)(UINT32_MAX - vo_process_exit_code);
}

#ifdef VO4_HOST_STARTUP
#if defined(__linux__) || (defined(__APPLE__) && defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__) && !defined(VO4_IOS_APP))
#define VO4_PROCESS_ARGV 1
static void vo_process_init(int argc, char **argv) { vo_process_argc = argc; vo_process_argv = argv; }
static int vo4HostArgc(void) { return vo_process_argc; }
static char *const *vo4HostArgv(void) { return vo_process_argv; }
#endif
#endif
