#define _XOPEN_SOURCE 700
#include "compiler.h"
#include "../host/linux/driver_linux_backend.h"
#include "../host/linux/driver_linux_sources.h"
#include "../host/linux/native_linux_validation.h"
#include "../host/linux/package_linux.h"
#include "../host/linux/project_commands_posix.h"
#include "../host/linux/debug_session.h"
#include "../common/cli_commands.h"
#include "../target/target.h"
#include <stdio.h>
#include "../common/cli_options.h"
#include "../check/check_command.h"
#include "../lsp/lsp_command.h"
#include "../test/test_command.h"
#include <stdlib.h>
#include <string.h>

static int build_package_for_run(void) {
    return meo_build_linux_package(0, 0, NULL, 0, driver_linux_build_executable,
                                   driver_linux_build_native_executable,
                                   meo_validate_linux_native_build, 0,
                                   MEO_BUILD_PROFILE_NORMAL, NULL);
}

static int build_package_for_debug(void) {
    return meo_build_linux_package(0, 0, NULL, 0, driver_linux_build_executable,
                                   driver_linux_build_native_executable,
                                   meo_validate_linux_native_build, 0,
                                   MEO_BUILD_PROFILE_DEBUG, NULL);
}


int main(int argc, char **argv) {
    int emit_only = 0, count = 0, status = 1;
    unsigned disabled = 0;
    MeoCliCommand command = argc > 1 ? meo_cli_command_utf8(argv[1]) : MEO_CLI_COMMAND_COMPILE;
    int info = meo_cli_info(argc, argc > 1 ? argv[1] : "", argc > 2 ? argv[2] : "", meo_posix_probe);
    if (info >= 0) return info;
    if (command == MEO_CLI_COMMAND_PACKAGE)
        return meo_posix_package_command(argc, argv);
    if (command == MEO_CLI_COMMAND_CREATE)
        return meo_posix_create_command(argc, argv);
    if (command == MEO_CLI_COMMAND_RUN)
        return meo_posix_run_command(argc, argv, build_package_for_run);
    if (command == MEO_CLI_COMMAND_DEBUG)
        return meo_linux_debug_command(argc, argv, build_package_for_debug);
    if (command == MEO_CLI_COMMAND_CHECK || command == MEO_CLI_COMMAND_FMT) {
        return meo_check_command(argc, argv);
    }
    if (command == MEO_CLI_COMMAND_LSP)
        return meo_lsp_command(argc, argv);
    if (command == MEO_CLI_COMMAND_TEST)
        return meo_test_command(argc, argv);
    if (command == MEO_CLI_COMMAND_BUILD || command == MEO_CLI_COMMAND_UPDATE) {
        int update = !strcmp(argv[1], "update"), locked = 0, offline = 0, debug = 0;
        const char *target = NULL, *platform = NULL;
        for (int i = 2; i < argc; ++i) {
            if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_LOCKED && !locked)
                locked = 1;
            else if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_DEBUG && !debug)
                debug = 1;
            else if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_OFFLINE && !offline)
                offline = 1;
            else if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_NO_WEAK_SETS && !(disabled & MEO_DISABLE_WEAK_SETS))
                disabled |= MEO_DISABLE_WEAK_SETS;
            else if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_NO_WEAK_MAP_KEYS && !(disabled & MEO_DISABLE_WEAK_MAP_KEYS))
                disabled |= MEO_DISABLE_WEAK_MAP_KEYS;
            else if (!update && meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_TARGET && !platform && i + 1 < argc && argv[i + 1][0] != '-')
                platform = argv[++i];
            else if (update && !target && argv[i][0] != '-')
                target = argv[i];
            else {
                fputs("usage: meo build [--debug] [--target linux-x86_64|linux-arm64|android-x86_64|android-arm64] [--locked] [--offline] [--no-weak-sets] [--no-weak-map-keys]\n"
                      "       meo update [dependency.path]\n", stderr);
                return 2;
            }
        }
        if (platform && !meo_select_linux_target(platform)) {
            fprintf(stderr, "unsupported target '%s'\n", platform);
            return 2;
        }
        return meo_build_linux_package(locked, update, target, disabled, driver_linux_build_executable,
                                       driver_linux_build_native_executable,
                                       meo_validate_linux_native_build, 1,
                                       debug ? MEO_BUILD_PROFILE_DEBUG : MEO_BUILD_PROFILE_NORMAL,
                                       NULL);
    }
    const char **inputs = calloc((size_t)argc, sizeof(*inputs));
    const char **headers = calloc((size_t)argc, sizeof(*headers));
    const char **libraries = calloc((size_t)argc, sizeof(*libraries));
    size_t header_count = 0, library_count = 0;
    const char *destination = NULL, *platform = NULL;
    if (!inputs || !headers || !libraries) {
        fputs("could not allocate compiler arguments\n", stderr);
        goto cleanup;
    }
    for (int i = 1; i < argc; ++i) {
        if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_EMIT_C && !emit_only)
            emit_only = 1;
        else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_NO_WEAK_SETS && !(disabled & MEO_DISABLE_WEAK_SETS))
            disabled |= MEO_DISABLE_WEAK_SETS;
        else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_NO_WEAK_MAP_KEYS && !(disabled & MEO_DISABLE_WEAK_MAP_KEYS))
            disabled |= MEO_DISABLE_WEAK_MAP_KEYS;
        else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_TARGET && !platform && i + 1 < argc && argv[i + 1][0] != '-')
            platform = argv[++i];
        else if (meo_cli_command_utf8(argv[i]) != MEO_CLI_COMMAND_COMPILE || !strcmp(argv[i], "help")) {
            fputs("package commands must be the first argument\n", stderr);
            goto cleanup;
        } else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_C_HEADER) {
            if (++i == argc)
                goto usage;
            headers[header_count++] = argv[i];
        } else if (meo_cli_option_utf8(argv[i]) == MEO_CLI_OPTION_NATIVE_LIB) {
            if (++i == argc)
                goto usage;
            libraries[library_count++] = argv[i];
        } else if (argv[i][0] == '-')
            goto usage;
        else
            inputs[count++] = argv[i];
    }
    if (emit_only && count > 1 && driver_linux_has_extension(inputs[count - 1], ".c"))
        destination = inputs[--count];
    if (!count)
        goto usage;
    for (int i = 0; i < count; ++i)
        if (!driver_linux_has_extension(inputs[i], ".meo"))
            goto usage;
    if (platform && !meo_select_linux_target(platform)) {
        fprintf(stderr, "unsupported target '%s'\n", platform);
        status = 2;
        goto cleanup;
    }
    status = driver_linux_compile_sources(inputs, (size_t)count, headers, header_count,
                                          libraries, library_count, destination, emit_only, disabled);
    goto cleanup;
usage:
    fputs("usage: meo [--target linux-x86_64|linux-arm64|android-x86_64|android-arm64] [--emit-c] [--c-header path] [--native-lib path] [--no-weak-sets] [--no-weak-map-keys] source.meo [more.meo ...] [output.c]\n", stderr);
    status = 2;
cleanup:
    free(libraries);
    free(headers);
    free(inputs);
    return status;
}
