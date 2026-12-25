/* Compile without the Meo runtime. Input is a NUL-containing redirected line. */
#include "console.h"
#include <string.h>

int main(void) {
    unsigned char state[3] = {0}, data[8];
    if (meoConsoleRead(data, -1, sizeof data, state) != -EINVAL ||
        meoConsoleRead(data, 9, sizeof data, state) != -EINVAL ||
        meoConsoleWrite(data, -1, sizeof data, 0) != EINVAL || meoConsoleWrite(NULL, 1, sizeof data, 1) != EINVAL)
        return 3;
    if (meoConsoleRead(data, 0, sizeof data, state) != 3 ||
        state[0] != MEO_LINE_COMPLETE || memcmp(data, "a\0b", 3)) return 1;
    if (meoConsoleRead(data, 0, sizeof data, state) || state[0] != MEO_LINE_END) return 2;
    unsigned char err[8] = "err";
    return meoConsoleWrite(data, 3, sizeof data, 0) || meoConsoleWrite(err, 3, sizeof err, 1);
}
