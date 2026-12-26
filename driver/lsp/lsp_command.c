#include "lsp_command.h"
#include "lsp_server.h"
#ifdef _WIN32
#include "../host/windows/lsp_session.h"
#else
#ifdef __APPLE__
#include "../host/macos/lsp_session.h"
#else
#include "../host/linux/lsp_session.h"
#endif
#endif
#include <stdio.h>
#include <string.h>

static void lsp_usage(FILE *stream) {
    fputs("usage: meo lsp --stdio\n", stream);
}

static int run_lsp_stdio(void) {
    if (!meo_lsp_prepare_stdio()) {
        fputs("meo lsp: cannot prepare binary stdio\n", stderr);
        return 1;
    }
    return meo_lsp_server_run(meo_lsp_read_input, stdout);
}

#ifdef _WIN32
int meo_lsp_command_wide(int argc, wchar_t **argv) {
    if (argc == 3 && (!wcscmp(argv[2], L"--help") || !wcscmp(argv[2], L"-h"))) {
        lsp_usage(stdout);
        return 0;
    }
    if (argc != 3 || wcscmp(argv[2], L"--stdio")) {
        lsp_usage(stderr);
        return 2;
    }
    return run_lsp_stdio();
}
#else
int meo_lsp_command(int argc, char **argv) {
    if (argc == 3 && (!strcmp(argv[2], "--help") || !strcmp(argv[2], "-h"))) {
        lsp_usage(stdout);
        return 0;
    }
    if (argc != 3 || strcmp(argv[2], "--stdio")) {
        lsp_usage(stderr);
        return 2;
    }
    return run_lsp_stdio();
}
#endif
