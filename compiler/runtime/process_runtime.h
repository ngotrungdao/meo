#ifndef VO4_PROCESS_RUNTIME_H
#define VO4_PROCESS_RUNTIME_H

static const char vo4_host_startup[] =
    "static void vo4HostAllocationFailure(void) { vo_string_failure(); }\n"
    "static void vo4HostReleaseError(const char *label, int64_t code) { vo_release_code(label, code); }\n"
    "static void vo_process_set_exit_code(uint32_t code) { vo_process_exit_code = code; }\n"
    "static int vo_process_return_status(void) {\n"
    "    if (vo_process_exit_code <= INT_MAX) return (int)vo_process_exit_code;\n"
    "    return -1 - (int)(UINT32_MAX - vo_process_exit_code);\n"
    "}\n\n"
    "#ifdef VO4_HOST_STARTUP\n"
    "#if defined(__linux__) || (defined(__APPLE__) && defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__) && !defined(VO4_IOS_APP))\n"
    "#define VO4_PROCESS_ARGV 1\n"
    "static void vo_process_init(int argc, char **argv) { vo_process_argc = argc; vo_process_argv = argv; }\n"
    "static int vo4HostArgc(void) { return vo_process_argc; }\n"
    "static char *const *vo4HostArgv(void) { return vo_process_argv; }\n"
    "#endif\n"
    "#endif\n";

#endif
