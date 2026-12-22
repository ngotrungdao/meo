/* Model stdio acceptance separately from delivery. Never replay a prefix. */
#include <stdio.h>
#include <errno.h>
#include <string.h>

static int writes, flushes, bad, scenario;
static size_t accept_bytes(const void *data, size_t size, size_t count, FILE *stream) {
    ++writes;
    if (stream != stdout || size != 1 || count != 4 || memcmp(data, "test", 4)) bad = 1;
    if (scenario == 1) { errno = EIO; return 2; }
    if (scenario == 2) return 0;
    return count;
}
static int flush_bytes(FILE *stream) {
    ++flushes;
    if (stream != stdout) bad = 1;
    return (scenario == 4 && flushes == 2) || (scenario == 5 && flushes == 1) ? EOF : 0;
}
#undef fwrite
#undef fflush
#undef ferror
#define fwrite accept_bytes
#define fflush flush_bytes
#define ferror(stream) (scenario == 3)
#ifdef _WIN32
#include <windows.h>
#define GetConsoleMode(handle, scenario) 0
#endif
#include "console.h"

int main(void) {
    for (scenario = 0; scenario <= 5; ++scenario) {
        writes = flushes = 0;
        int64_t code = vo4ConsoleWrite("test", 4, 0);
        if (bad || code != (scenario ? EIO : 0) || writes != (scenario != 5) ||
            flushes != (scenario == 0 || scenario == 4 ? 2 : 1)) return scenario + 1;
    }
    return 0;
}
