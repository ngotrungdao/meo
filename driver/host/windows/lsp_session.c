#include "lsp_session.h"
#include <fcntl.h>
#include <io.h>
#include <stdio.h>

int meo_lsp_prepare_stdio(void) {
    return _setmode(_fileno(stdin), _O_BINARY) >= 0 &&
           _setmode(_fileno(stdout), _O_BINARY) >= 0;
}
