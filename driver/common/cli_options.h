#ifndef VO4_CLI_OPTIONS_H
#define VO4_CLI_OPTIONS_H

#include <stddef.h>
#include <string.h>
#ifdef _WIN32
#include <wchar.h>
#endif

/* One spelling table for every option the driver exposes. Hosts still
   decide which posted options they accept and how their values apply. */
#define VO4_CLI_OPTIONS(X) \
    X(EMIT_C, "emit-c") \
    X(DEBUG, "debug") \
    X(LOCKED, "locked") \
    X(OFFLINE, "offline") \
    X(NO_WEAK_SETS, "no-weak-sets") \
    X(NO_WEAK_MAP_KEYS, "no-weak-map-keys") \
    X(C_HEADER, "c-header") \
    X(NATIVE_LIB, "native-lib") \
    X(NATIVE_SOURCE, "native-source") \
    X(TARGET, "target") \
    X(ALLOW_UNSAFE_MACOS_NATIVE_SNAPSHOTS, "allow-unsafe-macos-native-snapshots") \
    X(REQUIRE_PINNED_NATIVE_LIBRARIES, "require-pinned-native-libraries") \
    X(DAP, "dap")

typedef enum {
    VO4_CLI_OPTION_NONE = 0,
#define VO4_CLI_ENUM_OPTION(name, text) VO4_CLI_OPTION_##name,
    VO4_CLI_OPTIONS(VO4_CLI_ENUM_OPTION)
#undef VO4_CLI_ENUM_OPTION
} Vo4CliOption;

static inline Vo4CliOption vo4_cli_option_utf8(const char *argument) {
    if (!argument || argument[0] != '-' || argument[1] != '-')
        return VO4_CLI_OPTION_NONE;
    argument += 2;
#define VO4_CLI_MATCH_OPTION(name, text) \
    if (!strcmp(argument, text)) return VO4_CLI_OPTION_##name;
    VO4_CLI_OPTIONS(VO4_CLI_MATCH_OPTION)
#undef VO4_CLI_MATCH_OPTION
    return VO4_CLI_OPTION_NONE;
}

#ifdef _WIN32
static inline Vo4CliOption vo4_cli_option_wide(const wchar_t *argument) {
    if (!argument || argument[0] != L'-' || argument[1] != L'-')
        return VO4_CLI_OPTION_NONE;
    argument += 2;
    size_t length = wcslen(argument);
#define VO4_CLI_MATCH_WIDE_OPTION(name, text) do { \
        if (length == sizeof(text) - 1 && \
            memcmp(argument, L##text, length * sizeof(wchar_t)) == 0) \
            return VO4_CLI_OPTION_##name; \
    } while (0);
    VO4_CLI_OPTIONS(VO4_CLI_MATCH_WIDE_OPTION)
#undef VO4_CLI_MATCH_WIDE_OPTION
    return VO4_CLI_OPTION_NONE;
}
#endif

typedef enum {
    VO4_CLI_COMMAND_COMPILE = 0,
    VO4_CLI_COMMAND_BUILD,
    VO4_CLI_COMMAND_UPDATE,
    VO4_CLI_COMMAND_CREATE,
    VO4_CLI_COMMAND_RUN,
    VO4_CLI_COMMAND_DEBUG,
    VO4_CLI_COMMAND_CHECK
} Vo4CliCommand;

static inline Vo4CliCommand vo4_cli_command_utf8(const char *argument) {
    if (argument && !strcmp(argument, "build"))
        return VO4_CLI_COMMAND_BUILD;
    if (argument && !strcmp(argument, "update"))
        return VO4_CLI_COMMAND_UPDATE;
    if (argument && !strcmp(argument, "create"))
        return VO4_CLI_COMMAND_CREATE;
    if (argument && !strcmp(argument, "run"))
        return VO4_CLI_COMMAND_RUN;
    if (argument && !strcmp(argument, "debug"))
        return VO4_CLI_COMMAND_DEBUG;
    if (argument && !strcmp(argument, "check"))
        return VO4_CLI_COMMAND_CHECK;
    return VO4_CLI_COMMAND_COMPILE;
}

#ifdef _WIN32
static inline Vo4CliCommand vo4_cli_command_wide(const wchar_t *argument) {
    if (argument && !wcscmp(argument, L"build"))
        return VO4_CLI_COMMAND_BUILD;
    if (argument && !wcscmp(argument, L"update"))
        return VO4_CLI_COMMAND_UPDATE;
    if (argument && !wcscmp(argument, L"create"))
        return VO4_CLI_COMMAND_CREATE;
    if (argument && !wcscmp(argument, L"run"))
        return VO4_CLI_COMMAND_RUN;
    if (argument && !wcscmp(argument, L"debug"))
        return VO4_CLI_COMMAND_DEBUG;
    if (argument && !wcscmp(argument, L"check"))
        return VO4_CLI_COMMAND_CHECK;
    return VO4_CLI_COMMAND_COMPILE;
}
#endif

#endif
