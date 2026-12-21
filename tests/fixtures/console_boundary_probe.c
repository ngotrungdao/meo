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
    VoConsoleResult result = vo_console_read_line();
    CHECK(result.operation && !strcmp(result.operation, "encoding") && !result.code && result.offset == 2);
    CHECK(vo_owners == boundary && !result.text.capacity);
    result = vo_console_read_line();
    CHECK(!result.operation && !result.eof && result.text.length == 1 && result.text.bytes[0] == 'X');
    vo_string_release(&result.text);
    result = vo_console_read_line();
    CHECK(!result.operation && result.text.length == 4 && !memcmp(result.text.bytes, "\xf0\x9f\x98\x80", 4));
    vo_string_release(&result.text);
    fail_read = 1;
    CHECK(vo_console_read_line().eof && vo_console_read_line().eof);
    vo_console_end_seen = 0;
    result = vo_console_read_line();
    CHECK(result.operation && !strcmp(result.operation, "read") && result.code == ERROR_READ_FAULT && result.offset == -1);
    CHECK(vo_owners == boundary);

    char bytes[515];
    memset(bytes, 'a', 511);
    memcpy(bytes + 511, "\xf0\x9f\x98\x80", 4);
    result = vo_console_write((VoString){bytes, sizeof bytes, 0}, 0);
    CHECK(!result.operation && used == 513 && output[510] == 'a' && output[511] == 0xd83d && output[512] == 0xde00);
    zero_write = 1;
    result = vo_console_write(vo_string_literal("x"), 1);
    CHECK(result.operation && !strcmp(result.operation, "writeError") && result.code == ERROR_WRITE_FAULT && result.offset == -1);

    terminal = 0;
    flushes = 0;
    fail_flush = 1;
    result = vo_console_write(vo_string_literal("hidden"), 0);
    CHECK(result.operation && !strcmp(result.operation, "write") && result.code == EIO && result.offset == -1);
    flushes = 0;
    fail_flush = 2;
    result = vo_console_write(vo_string_literal("visible"), 1);
    CHECK(result.operation && !strcmp(result.operation, "writeError") && result.code == EIO && result.offset == -1);
    return 0;
}
