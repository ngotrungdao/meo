#ifndef MEO_TEXT_SHARED_H
#define MEO_TEXT_SHARED_H

#include <stdint.h>
#include <string.h>

/* Counted UTF-8 spans are borrowed only for the current synchronous call. */
typedef struct meo_utf8_view MeoTextSpan;
static int meo_text_valid(MeoTextSpan text) {
    size_t bad;
    return meo_string_valid_utf8(meo_string_view(text.bytes, text.length), &bad);
}

static size_t meo_text_decode(const char *bytes, uint32_t *scalar) {
    return meo_string_decode(bytes, scalar);
}

static void meo_text_fail(const char *message) {
    if (!message) meo_string_failure();
    fputs(message, stderr);
    meo_cleanup_and_exit();
}

#endif
