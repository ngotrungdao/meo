#include "debug_plan.h"
#include "cli_options.h"
#include <string.h>

int meo_debug_parse_utf8(int argc, char **argv, size_t *first_program_argument) {
    if (argc == 3 && meo_cli_option_utf8(argv[2]) == MEO_CLI_OPTION_ADAPTER_PATH)
        return MEO_DEBUG_ADAPTER_PATH;
    if (!first_program_argument || argc < 3 ||
        meo_cli_option_utf8(argv[2]) != MEO_CLI_OPTION_DAP)
        return MEO_DEBUG_INVALID;
    *first_program_argument = (size_t)argc;
    if (argc == 5 && meo_cli_option_utf8(argv[3]) == MEO_CLI_OPTION_TEST && argv[4][0])
        return MEO_DEBUG_TEST;
    for (int i = 3; i < argc; ++i) {
        if (!strcmp(argv[i], "--")) {
            *first_program_argument = (size_t)(i + 1);
            return MEO_DEBUG_DAP;
        }
        return MEO_DEBUG_INVALID;
    }
    return MEO_DEBUG_DAP;
}

#ifdef _WIN32
int meo_debug_parse_wide(int argc, wchar_t **argv, size_t *first_program_argument) {
    if (argc == 3 && meo_cli_option_wide(argv[2]) == MEO_CLI_OPTION_ADAPTER_PATH)
        return MEO_DEBUG_ADAPTER_PATH;
    if (!first_program_argument || argc < 3 ||
        meo_cli_option_wide(argv[2]) != MEO_CLI_OPTION_DAP)
        return MEO_DEBUG_INVALID;
    *first_program_argument = (size_t)argc;
    if (argc == 5 && meo_cli_option_wide(argv[3]) == MEO_CLI_OPTION_TEST && argv[4][0])
        return MEO_DEBUG_TEST;
    for (int i = 3; i < argc; ++i) {
        if (!wcscmp(argv[i], L"--")) {
            *first_program_argument = (size_t)(i + 1);
            return MEO_DEBUG_DAP;
        }
        return MEO_DEBUG_INVALID;
    }
    return MEO_DEBUG_DAP;
}
#endif
