#ifndef VO4_TEXT_SHARED_H
#define VO4_TEXT_SHARED_H

#include <stdint.h>
#include <string.h>

/* Counted UTF-8 spans are borrowed only for the current synchronous call. */
typedef struct vo4_utf8_view VoTextSpan;
static int vo_text_valid(VoTextSpan text) {
    size_t bad;
    return vo_string_valid_utf8(vo_string_view(text.bytes, text.length), &bad);
}

static size_t vo_text_decode(const char *bytes, uint32_t *scalar) {
    return vo_string_decode(bytes, scalar);
}

static void vo_text_fail(const char *message) {
    if (!message) vo_string_failure();
    fputs(message, stderr);
    vo_cleanup_and_exit();
}

#endif
