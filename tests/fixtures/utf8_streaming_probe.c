/* The generated unit selects POSIX declarations before system headers. */
#define main utf8_fixture_main
#include "program.c"
#undef main
#include <stdio.h>
#include <string.h>

static void check(const unsigned char *bytes, size_t length) {
    size_t bad = 0;
    int expected = vo_string_valid_utf8((VoString){(const char *)bytes, length, 0}, &bad);
    for (size_t split = 0; split <= length; ++split) {
        VoUtf8Decoder decoder = {0};
        VoNativeBuffer buffer = {0};
        buffer.bytes = (unsigned char *)bytes;
        buffer.length = length;
        VoUtf8Result first = vo_utf8_decode(&decoder, &buffer, 0, (int64_t)split);
        VoUtf8Result second = {0};
        if (!first.reason)
            second = vo_utf8_decode(&decoder, &buffer, (int64_t)split, (int64_t)(length - split));
        int actual = !first.reason && !second.reason && !vo_utf8_finish(&decoder).reason;
        if (actual != expected ||
            (actual && (first.text.length + second.text.length != length ||
                (first.text.length && memcmp(first.text.bytes, bytes, first.text.length)) ||
                (second.text.length && memcmp(second.text.bytes, bytes + first.text.length, second.text.length))))) {
            fprintf(stderr, "UTF-8 stream mismatch: length %zu split %zu bytes", length, split);
            for (size_t i = 0; i < length; ++i) fprintf(stderr, " %02x", bytes[i]);
            fputc('\n', stderr);
            exit(1);
        }
        vo_string_release(&first.text);
        vo_string_release(&second.text);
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
