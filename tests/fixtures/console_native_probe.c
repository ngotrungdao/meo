/* Compile without the Vo4 runtime. Input is a NUL-containing redirected line. */
#include "console.h"
#include <string.h>

int main(void) {
    unsigned char state[3] = {0}, data[8];
    if (vo4ConsoleRead(data, -1, sizeof data, state) != -EINVAL ||
        vo4ConsoleRead(data, 9, sizeof data, state) != -EINVAL ||
        vo4ConsoleWrite(data, -1, sizeof data, 0) != EINVAL || vo4ConsoleWrite(NULL, 1, sizeof data, 1) != EINVAL)
        return 3;
    if (vo4ConsoleRead(data, 0, sizeof data, state) != 3 ||
        state[0] != VO4_LINE_COMPLETE || memcmp(data, "a\0b", 3)) return 1;
    if (vo4ConsoleRead(data, 0, sizeof data, state) || state[0] != VO4_LINE_END) return 2;
    unsigned char err[8] = "err";
    return vo4ConsoleWrite(data, 3, sizeof data, 0) || vo4ConsoleWrite(err, 3, sizeof err, 1);
}
