/* Synchronous console I/O. No Vo4 runtime dependencies or owned storage. */
#ifndef VO4_STD_CONSOLE_H
#define VO4_STD_CONSOLE_H
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#endif

/* The caller validates UTF-8 and lends the span until this call returns. */
static int64_t vo4ConsoleWrite(const void *data, int64_t count, int64_t to_error) {
    if (count < 0 || (uint64_t)count > SIZE_MAX || (!data && count)) return EINVAL;
    const char *bytes = data;
    size_t length = (size_t)count;
    FILE *stream = to_error ? stderr : stdout;
    errno = 0;
    if (fflush(stream) != 0) {
        return errno ? errno : EIO;
    }
#ifdef _WIN32
    HANDLE console = GetStdHandle(to_error ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode;
    if (console != INVALID_HANDLE_VALUE && GetConsoleMode(console, &mode)) {
        size_t offset = 0;
        while (offset < length) {
            size_t end = offset;
            while (end < length) {
                unsigned char byte = (unsigned char)bytes[end];
                size_t width = byte < 0x80 ? 1 : byte < 0xe0 ? 2 : byte < 0xf0 ? 3 : 4;
                if (width > length - end) return EILSEQ;
                if (end - offset + width > 512) break;
                end += width;
            }
            wchar_t wide[512];
            int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes + offset,
                                            (int)(end - offset), wide, 512);
            if (!count) {
                DWORD code = GetLastError();
                return code ? code : ERROR_WRITE_FAULT;
            }
            for (DWORD written, at = 0; at < (DWORD)count; at += written) {
                BOOL ok = WriteConsoleW(console, wide + at, (DWORD)count - at, &written, NULL);
                if (!ok || !written || written > (DWORD)count - at) {
                    DWORD code = ok ? ERROR_WRITE_FAULT : GetLastError();
                    return code ? code : ERROR_WRITE_FAULT;
                }
            }
            offset = end;
        }
        return 0;
    }
#endif
    /* A short stdio write is an error. Even a full count may have
       set the error indicator. Neither case establishes delivery. */
    if (length) {
        clearerr(stream);
        errno = 0;
        if (fwrite(bytes, 1, length, stream) != length || ferror(stream))
            return errno ? errno : EIO;
    }
    errno = 0;
    return fflush(stream) == 0 ? 0 : (errno ? errno : EIO);
}

enum { VO4_LINE_COMPLETE, VO4_LINE_END, VO4_LINE_INVALID, VO4_LINE_MORE };

static int64_t vo4ConsoleRead(void *data, int64_t start, int64_t size, void *control) {
    if (!control || start < 0 || size < start || (uint64_t)size > SIZE_MAX || (!data && size))
        return -EINVAL;
    unsigned char *bytes = data, *state = control;
    int64_t used = start;
    state[0] = VO4_LINE_MORE;
#ifdef _WIN32
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    if (input != INVALID_HANDLE_VALUE && GetConsoleMode(input, &mode)) {
        int high_surrogate = 0;
        if (state[2]) { state[0] = VO4_LINE_END; return used; }
        for (;;) {
            if (size - used < 4) return used;
            WCHAR unit = 0;
            DWORD received = 0;
            if (!ReadConsoleW(input, &unit, 1, &received, NULL)) {
                DWORD code = GetLastError();
                return -(int64_t)(code ? code : ERROR_READ_FAULT);
            }
            /* A CR finishes this line immediately. Only the next read
               may consume its optional LF, including after invalid UTF-16. */
            if (state[1]) {
                state[1] = 0;
                if (received && unit == L'\n') continue;
            }
            int at_end = !received || unit == 0x1a;
            if (unit == 0x1a) state[2] = 1;
            if (at_end || unit == L'\r' || unit == L'\n') {
                state[1] = unit == L'\r';
                state[0] = high_surrogate ? VO4_LINE_INVALID : at_end ? VO4_LINE_END : VO4_LINE_COMPLETE;
                return used;
            }
            if (!high_surrogate && unit >= 0xd800 && unit <= 0xdbff) {
                high_surrogate = unit;
                continue;
            }
            WCHAR pair[2] = {high_surrogate ? (WCHAR)high_surrogate : unit, unit};
            int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, pair, high_surrogate ? 2 : 1,
                                            (char *)bytes + used, 4, NULL, NULL);
            if (!count || (high_surrogate && (unit < 0xdc00 || unit > 0xdfff))) {
                state[0] = VO4_LINE_INVALID;
                return used;
            }
            used += count;
            high_surrogate = 0;
        }
    }
    errno = 0;
    if (_setmode(_fileno(stdin), _O_BINARY) == -1) return -(errno ? errno : EIO);
#endif
    errno = 0;
    while (used < size) {
        int byte = fgetc(stdin);
        if (byte == EOF) {
            if (ferror(stdin)) return -(errno ? errno : EIO);
            state[0] = VO4_LINE_END;
            break;
        }
        if (byte == '\n') {
            if (used && bytes[used - 1] == '\r') --used;
            state[0] = VO4_LINE_COMPLETE;
            break;
        }
        bytes[used++] = (unsigned char)byte;
    }
    return used;
}
#endif
