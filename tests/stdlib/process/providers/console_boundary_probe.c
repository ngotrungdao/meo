/* Script Windows console events that a real terminal may normalize. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

static int stop_at = -1;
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
    if (stop_at >= 0 && used == (size_t)stop_at) { *count = 0; SetLastError(ERROR_WRITE_FAULT); return FALSE; }
    if (zero_write) {
        SetLastError(ERROR_ACCESS_DENIED); /* No meaningful last error on success. */
        *count = 0;
        return TRUE;
    }
    *count = size > 17 ? 17 : size;
    if (stop_at >= 0 && used + *count > (size_t)stop_at) *count = (DWORD)(stop_at - used);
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

static char redirected[520];
static BOOL WINAPI test_file(HANDLE handle, const void *buffer, DWORD size, DWORD *count, OVERLAPPED *over) {
    if (stop_at < 0) return WriteFile(handle, buffer, size, count, over);
    if (used == (size_t)stop_at) { *count = 0; SetLastError(ERROR_WRITE_FAULT); return FALSE; }
    *count = 1;
    memcpy(redirected + used++, buffer, 1);
    return TRUE;
}
#define WriteFile test_file
#define GetConsoleMode test_mode
#define ReadConsoleW test_read
#define WriteConsoleW test_write
#define fflush test_flush
#define MEO_ALLOCATION_PROBE_ENTRY allocation_main
#include "../../../memory/allocations/providers/allocation_probe.c"
#undef fflush

#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (0)

int main(int argc, char **argv) {
    configure_allocation_probe(argc, argv);
    CHECK(!atexit(check_cleanup));
    MeoOwner *boundary = meo_owners;
    unsigned char state[3] = {0}, data[16];
    CHECK(meoConsoleRead(data, 0, sizeof data, state) == 2 && state[0] == MEO_LINE_INVALID);
    CHECK(cursor == 3 && state[1]); /* No read beyond the invalid line's CR. */
    CHECK(meoConsoleRead(data, 0, sizeof data, state) == 1 && !state[0] && data[0] == 'X');
    CHECK(cursor == 6 && state[1]); /* A lone CR must not wait for the next line. */
    CHECK(meoConsoleRead(data, 0, sizeof data, state) == 4 && !memcmp(data, "\xf0\x9f\x98\x80", 4));
    fail_read = 1;
    for (int i = 0; i < 2; ++i)
        CHECK(!meoConsoleRead(data, 0, sizeof data, state) && state[0] == MEO_LINE_END);
    state[2] = 0;
    CHECK(meoConsoleRead(data, 0, sizeof data, state) == -(int64_t)ERROR_READ_FAULT);
    CHECK(meo_owners == boundary);

    char bytes[515];
    memset(bytes, 'a', 511);
    memcpy(bytes + 511, "\xf0\x9f\x98\x80", 4);
    int64_t progress;
    int64_t result = meo_console_write(bytes, sizeof bytes, 0, NULL, &progress);
    CHECK(!result && progress == 515 && used == 513 && output[510] == 'a' && output[511] == 0xd83d && output[512] == 0xde00);
    zero_write = 1;
    CHECK(meo_console_write("x", 1, 1, NULL, &progress) == ERROR_WRITE_FAULT && !progress);
    zero_write = 0;
    const int offsets[] = {0, 1, -1, 5, 7};
    for (stop_at = 0; stop_at < 5; ++stop_at) {
        used = 0;
        CHECK(meo_console_write("A\xf0\x9f\x98\x80\xc3\xa9!", 8, 0, NULL, &progress) == ERROR_WRITE_FAULT);
        CHECK(progress == offsets[stop_at]);
    }
    terminal = 0;
    const int translated[] = {0, 1, -1, 2, 3, -1, 4};
    for (stop_at = 0; stop_at < 7; ++stop_at) {
        used = 0;
        CHECK(meo_console_write("a\nb\nc", 5, 0, NULL, &progress) == ERROR_WRITE_FAULT);
        CHECK(progress == translated[stop_at] && !memcmp(redirected, "a\r\nb\r\nc", used));
    }
    stop_at = -1;
    flushes = 0;
    fail_flush = 1;
    CHECK(meo_console_write("hidden", 6, 0, NULL, &progress) == EIO && !progress);
    flushes = 0;
    fail_flush = 2;
    CHECK(!meo_console_write("visible", 7, 1, NULL, &progress) && progress == 7 && flushes == 1);
    return 0;
}
