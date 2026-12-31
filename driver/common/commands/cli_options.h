#ifndef MEO_CLI_OPTIONS_H
#define MEO_CLI_OPTIONS_H

#include <stddef.h>
#include <string.h>
#ifdef _WIN32
#include <wchar.h>
#endif

/* One spelling table for every option the driver exposes. Hosts still
   decide which posted options they accept and how their values apply. */
#define MEO_CLI_OPTIONS(X) \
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
    X(ADAPTER_PATH, "adapter-path") \
    X(DAP, "dap") \
    X(TEST, "test") \
    X(MODULE, "module") \
    X(LIST, "list") \
    X(JSON, "json") \
    X(OVERLAYS, "overlays") \
    X(CANCEL_STDIN, "cancel-stdin")

typedef enum {
    MEO_CLI_OPTION_NONE = 0,
#define MEO_CLI_ENUM_OPTION(name, text) MEO_CLI_OPTION_##name,
    MEO_CLI_OPTIONS(MEO_CLI_ENUM_OPTION)
#undef MEO_CLI_ENUM_OPTION
} MeoCliOption;

static inline MeoCliOption meo_cli_option_utf8(const char *argument) {
    if (!argument || argument[0] != '-' || argument[1] != '-')
        return MEO_CLI_OPTION_NONE;
    argument += 2;
#define MEO_CLI_MATCH_OPTION(name, text) \
    if (!strcmp(argument, text)) return MEO_CLI_OPTION_##name;
    MEO_CLI_OPTIONS(MEO_CLI_MATCH_OPTION)
#undef MEO_CLI_MATCH_OPTION
    return MEO_CLI_OPTION_NONE;
}

#ifdef _WIN32
static inline MeoCliOption meo_cli_option_wide(const wchar_t *argument) {
    if (!argument || argument[0] != L'-' || argument[1] != L'-')
        return MEO_CLI_OPTION_NONE;
    argument += 2;
    size_t length = wcslen(argument);
#define MEO_CLI_MATCH_WIDE_OPTION(name, text) do { \
        if (length == sizeof(text) - 1 && \
            memcmp(argument, L##text, length * sizeof(wchar_t)) == 0) \
            return MEO_CLI_OPTION_##name; \
    } while (0);
    MEO_CLI_OPTIONS(MEO_CLI_MATCH_WIDE_OPTION)
#undef MEO_CLI_MATCH_WIDE_OPTION
    return MEO_CLI_OPTION_NONE;
}
#endif

typedef enum {
    MEO_CLI_COMMAND_COMPILE = 0,
    MEO_CLI_COMMAND_BUILD,
    MEO_CLI_COMMAND_UPDATE,
    MEO_CLI_COMMAND_CREATE,
    MEO_CLI_COMMAND_PACKAGE,
    MEO_CLI_COMMAND_RUN,
    MEO_CLI_COMMAND_DEBUG,
    MEO_CLI_COMMAND_CHECK,
    MEO_CLI_COMMAND_FMT,
    MEO_CLI_COMMAND_LSP,
    MEO_CLI_COMMAND_TEST
} MeoCliCommand;

static inline MeoCliCommand meo_cli_command_utf8(const char *argument) {
    if (argument && !strcmp(argument, "build"))
        return MEO_CLI_COMMAND_BUILD;
    if (argument && !strcmp(argument, "update"))
        return MEO_CLI_COMMAND_UPDATE;
    if (argument && !strcmp(argument, "package"))
        return MEO_CLI_COMMAND_PACKAGE;
    if (argument && !strcmp(argument, "create"))
        return MEO_CLI_COMMAND_CREATE;
    if (argument && !strcmp(argument, "run"))
        return MEO_CLI_COMMAND_RUN;
    if (argument && !strcmp(argument, "debug"))
        return MEO_CLI_COMMAND_DEBUG;
    if (argument && !strcmp(argument, "fmt"))
        return MEO_CLI_COMMAND_FMT;
    if (argument && !strcmp(argument, "check"))
        return MEO_CLI_COMMAND_CHECK;
    if (argument && !strcmp(argument, "lsp"))
        return MEO_CLI_COMMAND_LSP;
    if (argument && !strcmp(argument, "test"))
        return MEO_CLI_COMMAND_TEST;
    return MEO_CLI_COMMAND_COMPILE;
}

#ifdef _WIN32
static inline MeoCliCommand meo_cli_command_wide(const wchar_t *argument) {
    if (argument && !wcscmp(argument, L"build"))
        return MEO_CLI_COMMAND_BUILD;
    if (argument && !wcscmp(argument, L"update"))
        return MEO_CLI_COMMAND_UPDATE;
    if (argument && !wcscmp(argument, L"package"))
        return MEO_CLI_COMMAND_PACKAGE;
    if (argument && !wcscmp(argument, L"create"))
        return MEO_CLI_COMMAND_CREATE;
    if (argument && !wcscmp(argument, L"run"))
        return MEO_CLI_COMMAND_RUN;
    if (argument && !wcscmp(argument, L"debug"))
        return MEO_CLI_COMMAND_DEBUG;
    if (argument && !wcscmp(argument, L"fmt"))
        return MEO_CLI_COMMAND_FMT;
    if (argument && !wcscmp(argument, L"check"))
        return MEO_CLI_COMMAND_CHECK;
    if (argument && !wcscmp(argument, L"lsp"))
        return MEO_CLI_COMMAND_LSP;
    if (argument && !wcscmp(argument, L"test"))
        return MEO_CLI_COMMAND_TEST;
    return MEO_CLI_COMMAND_COMPILE;
}
#endif

#endif
