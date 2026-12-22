/* Script Windows console events that a real terminal may normalize. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

static int terminal = 1, flushes, fail_flush, fail_read, zero_write;
static const WCHAR input[] = {0xe9, 0xd800, '\r', '\n', 'X', '\r', 0xd83d, 0xde00, 0x1a};
static size_t cursor, used;
static WCHAR output[520];

static BOOL WINAPI test_mode(HANDLE handle, DWORD *mode) {
    (void)handle;
    *mode = 0;
    return terminal;
}

static BOOL WINAPI test_read(HANDLE handle, void *buffer, DWORD size, DWORD *count, void *control) {
    (void)handle;
    (void)control;
    if (fail_read || !size) {
        SetLastError(0);
        return FALSE;
    }
    *count = cursor < sizeof input / sizeof *input;
    if (*count) *(WCHAR *)buffer = input[cursor++];
    return TRUE;
}

static BOOL WINAPI test_write(HANDLE handle, const void *buffer, DWORD size, DWORD *count, void *reserved) {
    (void)handle;
    (void)reserved;
    if (zero_write) {
        SetLastError(ERROR_ACCESS_DENIED); /* No meaningful last error on success. */
        *count = 0;
        return TRUE;
    }
    *count = size > 17 ? 17 : size;
    if (used + *count > sizeof output / sizeof *output) return FALSE;
    memcpy(output + used, buffer, *count * sizeof *output);
    used += *count;
    return TRUE;
}

static int test_flush(FILE *stream) {
    if (++flushes != fail_flush) return fflush(stream);
    errno = EIO;
    return EOF;
}

#define GetConsoleMode test_mode
#define ReadConsoleW test_read
#define WriteConsoleW test_write
#define fflush test_flush
#define VO4_ALLOCATION_PROBE_ENTRY allocation_main
#include "allocation_probe.c"
#undef fflush

#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

int main(int argc, char **argv) {
    configure_allocation_probe(argc, argv);
    CHECK(!atexit(check_cleanup));
    VoOwner *boundary = vo_owners;
    unsigned char state[3] = {0}, data[16];
    CHECK(vo4ConsoleRead(data, 0, sizeof data, state) == 2 && state[0] == VO4_LINE_INVALID);
    CHECK(cursor == 3 && state[1]); /* No read beyond the invalid line's CR. */
    CHECK(vo4ConsoleRead(data, 0, sizeof data, state) == 1 && !state[0] && data[0] == 'X');
    CHECK(cursor == 6 && state[1]); /* A lone CR must not wait for the next line. */
    CHECK(vo4ConsoleRead(data, 0, sizeof data, state) == 4 && !memcmp(data, "\xf0\x9f\x98\x80", 4));
    fail_read = 1;
    for (int i = 0; i < 2; ++i)
        CHECK(!vo4ConsoleRead(data, 0, sizeof data, state) && state[0] == VO4_LINE_END);
    state[2] = 0;
    CHECK(vo4ConsoleRead(data, 0, sizeof data, state) == -(int64_t)ERROR_READ_FAULT);
    CHECK(vo_owners == boundary);

    char bytes[515];
    memset(bytes, 'a', 511);
    memcpy(bytes + 511, "\xf0\x9f\x98\x80", 4);
    int64_t result = vo4ConsoleWrite(bytes, sizeof bytes, 0);
    CHECK(!result && used == 513 && output[510] == 'a' && output[511] == 0xd83d && output[512] == 0xde00);
    zero_write = 1;
    result = vo4ConsoleWrite("x", 1, 1);
    CHECK(result == ERROR_WRITE_FAULT);

    terminal = 0;
    flushes = 0;
    fail_flush = 1;
    result = vo4ConsoleWrite("hidden", 6, 0);
    CHECK(result == EIO);
    flushes = 0;
    fail_flush = 2;
    result = vo4ConsoleWrite("visible", 7, 1);
    CHECK(result == EIO);
    return 0;
}
