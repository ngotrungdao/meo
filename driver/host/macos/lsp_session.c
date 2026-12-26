#include <errno.h>
#include <poll.h>
#include <unistd.h>
#include "lsp_session.h"

int meo_lsp_prepare_stdio(void) {
    return 1;
}

int meo_lsp_read_input(char *buffer, int size, int wait) {
    struct pollfd input = {STDIN_FILENO, POLLIN, 0};
    if (!wait && poll(&input, 1, 0) <= 0)
        return -2;
    ssize_t count;
    do {
        count = read(STDIN_FILENO, buffer, (size_t)size);
    } while (count < 0 && errno == EINTR);
    return (int)count;
}
