#include <windows.h>
#include "lsp_session.h"
#include <fcntl.h>
#include <io.h>
#include <stdio.h>

int meo_lsp_prepare_stdio(void) {
    return _setmode(_fileno(stdin), _O_BINARY) >= 0 &&
           _setmode(_fileno(stdout), _O_BINARY) >= 0;
}

int meo_lsp_read_input(char *buffer, int size, int wait) {
    if (!wait) {
        DWORD bytes = 0;
        if (!PeekNamedPipe(GetStdHandle(STD_INPUT_HANDLE), NULL, 0, NULL, &bytes, NULL)
            || !bytes)
            return -2;
    }
    return _read(_fileno(stdin), buffer, size);
}
