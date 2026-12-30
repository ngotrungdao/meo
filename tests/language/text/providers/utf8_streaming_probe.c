/* The generated unit selects POSIX declarations before system headers. */
#define main utf8_fixture_main
#include "program.c"
#undef main
#include <stdio.h>
#include <string.h>

static void check(const unsigned char *bytes, size_t length) {
    size_t bad = 0;
    int expected = meo_string_valid_utf8((MeoString){(const char *)bytes, length, 0}, &bad);
    MeoNativeBuffer buffer = {0};
    buffer.bytes = (unsigned char *)bytes;
    buffer.length = length;
    MeoUtf8Result whole = meo_utf8_read(&buffer, 0, (int64_t)length);
    if (expected != !whole.reason || (expected && (whole.text.length != length ||
        memcmp(whole.text.bytes, bytes, length)))) {
        fprintf(stderr, "Counted conversion mismatch at length %zu\n", length);
        exit(1);
    }
    meo_string_release(&whole.text);
    for (size_t split = 0; split <= length; ++split) {
        int64_t prefix = meoStreamPrefix(bytes, length, 0, split);
        if (prefix < 0 || (size_t)prefix > split || split - prefix > 3) abort();
        MeoUtf8Result first = meo_utf8_read(&buffer, 0, prefix);
        int64_t rest = (int64_t)length - prefix;
        int64_t next = meoStreamPrefix(bytes, length, prefix, rest);
        MeoUtf8Result second = meo_utf8_read(&buffer, prefix, next);
        int actual = !first.reason && !second.reason && next == rest;
        if (actual != expected ||
            (actual && (first.text.length + second.text.length != length ||
                (first.text.length && memcmp(first.text.bytes, bytes, first.text.length)) ||
                (second.text.length && memcmp(second.text.bytes, bytes + first.text.length, second.text.length))))) {
            fprintf(stderr, "UTF-8 stream mismatch: length %zu split %zu bytes", length, split);
            for (size_t i = 0; i < length; ++i) fprintf(stderr, " %02x", bytes[i]);
            fputc('\n', stderr);
            exit(1);
        }
        meo_string_release(&first.text);
        meo_string_release(&second.text);
    }
}

int main(void) {
    unsigned char bytes[4];
    for (unsigned a = 0; a < 256; ++a) {
        bytes[0] = (unsigned char)a;
        check(bytes, 1);
        for (unsigned b = 0; b < 256; ++b) {
            bytes[1] = (unsigned char)b;
            check(bytes, 2);
        }
    }
    uint32_t random = 0x17a924b3u;
    for (unsigned i = 0; i < 200000; ++i) {
        for (size_t j = 0; j < sizeof(bytes); ++j) {
            random = random * 1664525u + 1013904223u;
            bytes[j] = (unsigned char)(random >> 24);
        }
        check(bytes, 3);
        check(bytes, 4);
    }
    puts("PASS streaming UTF-8 validation against whole-string validator");
    return 0;
}
