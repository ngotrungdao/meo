#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "../host/windows/driver_internal.h"
#include "../common/package_build.h"
#include "../common/cli_options.h"
#include "../host/windows/project_commands.h"
#include "../host/windows/debug_session.h"
#include "../common/cli_commands.h"
#include "../check/check_command.h"
#include "../lsp/lsp_command.h"
#include "../test/test_command.h"

static int build_package_for_debug(void) {
    return meo_build_package(driver_build_native_package, 0, 0, 0, NULL, 0, 0,
                             MEO_BUILD_PROFILE_DEBUG, NULL);
}

static int compile_file(int argc, wchar_t **argv) {
    int emit_only = 0;
    unsigned disabled_features = 0;
    int status = 1;
    int source_count = 0, header_count = 0, library_count = 0;
    const wchar_t *destination = NULL;
    const wchar_t **inputs = NULL, **headers = NULL, **libraries = NULL;
    inputs = calloc((size_t)argc, sizeof(*inputs));
    headers = calloc((size_t)argc, sizeof(*headers));
    libraries = calloc((size_t)argc, sizeof(*libraries));
    if (!inputs || !headers || !libraries) {
        fputs("could not allocate compiler arguments\n", stderr);
        goto cleanup;
    }
    for (int i = 1; i < argc; i++) {
        if (meo_cli_option_wide(argv[i]) == MEO_CLI_OPTION_EMIT_C && !emit_only) {
            emit_only = 1;
        } else if (meo_cli_option_wide(argv[i]) == MEO_CLI_OPTION_NO_WEAK_SETS && !(disabled_features & MEO_DISABLE_WEAK_SETS)) {
            disabled_features |= MEO_DISABLE_WEAK_SETS;
        } else if (meo_cli_option_wide(argv[i]) == MEO_CLI_OPTION_NO_WEAK_MAP_KEYS && !(disabled_features & MEO_DISABLE_WEAK_MAP_KEYS)) {
            disabled_features |= MEO_DISABLE_WEAK_MAP_KEYS;
        } else if (meo_cli_option_wide(argv[i]) == MEO_CLI_OPTION_C_HEADER && i + 1 < argc && argv[i + 1][0] != L'-') {
            headers[header_count++] = argv[++i];
        } else if (meo_cli_option_wide(argv[i]) == MEO_CLI_OPTION_NATIVE_LIB && i + 1 < argc && argv[i + 1][0] != L'-') {
            libraries[library_count++] = argv[++i];
        } else if (argv[i][0] == L'-') {
            goto usage;
        } else {
            inputs[source_count++] = argv[i];
        }
    }
    if (emit_only && source_count > 1 && driver_has_extension(inputs[source_count - 1], L".c"))
        destination = inputs[--source_count];
    if (!source_count)
        goto usage;
    for (int i = 0; i < source_count; ++i)
        if (!driver_has_extension(inputs[i], L".meo"))
            goto usage;
    status = driver_compile_sources(inputs, (size_t)source_count, headers, (size_t)header_count,
                                    libraries, (size_t)library_count, destination, emit_only, disabled_features);
cleanup:
    free(inputs);
    free(headers);
    free(libraries);
    return status;
usage:
    fputs("usage: meo [--no-weak-sets] [--no-weak-map-keys] [--c-header header.h ...] [--native-lib library ...] source.meo [more.meo ...]\n"
          "       meo --emit-c [--no-weak-sets] [--no-weak-map-keys] [--c-header header.h ...] [--native-lib library ...] source.meo [more.meo ...] [output.c]\n", stderr);
    status = 2;
    goto cleanup;
}

int main(void) {
    int argc, status;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return 1;
    MeoCliCommand command = argc > 1 ? meo_cli_command_wide(argv[1]) : MEO_CLI_COMMAND_COMPILE;
    status = meo_windows_info(argc, argv);
    if (status >= 0) {
        LocalFree(argv);
        return status;
    }
    if (command == MEO_CLI_COMMAND_PACKAGE) {
        status = driver_windows_package_command(argc, argv);
    } else if (command == MEO_CLI_COMMAND_CREATE) {
        status = driver_windows_create_command(argc, argv);
    } else if (command == MEO_CLI_COMMAND_RUN) {
        status = driver_windows_run_command(argc, argv);
    } else if (command == MEO_CLI_COMMAND_DEBUG) {
        status = meo_windows_debug_command(argc, argv, build_package_for_debug);
    } else if (command == MEO_CLI_COMMAND_CHECK || command == MEO_CLI_COMMAND_FMT) {
        status = meo_check_command_wide(argc, argv);
    } else if (command == MEO_CLI_COMMAND_LSP) {
        status = meo_lsp_command_wide(argc, argv);
    } else if (command == MEO_CLI_COMMAND_TEST) {
        status = meo_test_command_wide(argc, argv);
    } else if (command == MEO_CLI_COMMAND_BUILD || command == MEO_CLI_COMMAND_UPDATE) {
        int update = !wcscmp(argv[1], L"update");
        int locked = 0, offline = 0, debug = 0, valid = 1;
        unsigned disabled_features = 0;
        const wchar_t *target = NULL;
        for (int i = 2; i < argc; i++) {
            if (!update && meo_cli_option_wide(argv[i]) == MEO_CLI_OPTION_LOCKED && !locked)
                locked = 1;
            else if (!update && meo_cli_option_wide(argv[i]) == MEO_CLI_OPTION_DEBUG && !debug)
                debug = 1;
            else if (!update && meo_cli_option_wide(argv[i]) == MEO_CLI_OPTION_OFFLINE && !offline)
                offline = 1;
            else if (!update && meo_cli_option_wide(argv[i]) == MEO_CLI_OPTION_NO_WEAK_SETS && !(disabled_features & MEO_DISABLE_WEAK_SETS))
                disabled_features |= MEO_DISABLE_WEAK_SETS;
            else if (!update && meo_cli_option_wide(argv[i]) == MEO_CLI_OPTION_NO_WEAK_MAP_KEYS && !(disabled_features & MEO_DISABLE_WEAK_MAP_KEYS))
                disabled_features |= MEO_DISABLE_WEAK_MAP_KEYS;
            else if (update && !target && argv[i][0] != L'-')
                target = argv[i];
            else
                valid = 0;
        }
        if (!valid) {
            fputs("usage: meo build [--debug] [--locked] [--offline] [--no-weak-sets] [--no-weak-map-keys]\n"
                  "       meo update [dependency.path]\n", stderr);
            status = 2;
        } else {
            status = meo_build_package(driver_build_native_package, locked, offline, update, target,
                                       disabled_features, 1,
                                       debug ? MEO_BUILD_PROFILE_DEBUG : MEO_BUILD_PROFILE_NORMAL,
                                       NULL);
        }
    } else {
        status = compile_file(argc, argv);
    }
    LocalFree(argv);
    return status;
}
