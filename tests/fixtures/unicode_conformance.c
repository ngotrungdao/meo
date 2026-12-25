#define main meo_unused_main
#include "program.c"
#undef main
#include <assert.h>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif

/* Length-prefixed records preserve NUL. All fixtures are generated locally. */
static MeoTextSpan read_span(char *buffer) {
    uint32_t n;
    assert(fread(&n, sizeof n, 1, stdin) == 1 && n <= 8192);
    assert(fread(buffer, 1, n, stdin) == n);
    return (MeoTextSpan){buffer, n};
}

int main(void) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    void (*forms[])(const struct meo_string_sink *, MeoTextSpan) = {meo_text_nfc, meo_text_nfd, meo_text_nfkc, meo_text_nfkd};
    char source[8192], expected[8192];
    int mode;
    unsigned count = 0;
    while ((mode = getchar()) != EOF) {
        MeoTextSpan t = read_span(source), want = read_span(expected);
        ++count;
        if (mode == 4) {
            MeoWordState state = {0};
            size_t k = 0;
            for (size_t i = 0; i < t.length;) {
                uint32_t cp;
                i += meo_text_decode(t.bytes + i, &cp);
                if (k >= want.length || meo_word_break(&state, t, i, cp) != expected[k++]) goto fail;
            }
            if (k != want.length) goto fail;
        } else {
            MeoString result = {0}, scratch = {0};
            MeoSinkState state = {&result, &scratch, 0};
            struct meo_string_sink sink = meo_sink_open(&state);
            forms[mode](&sink, t);
            meo_sink_finish(&state);
            int ok = result.length == want.length && (!want.length || !memcmp(result.bytes, expected, want.length));
            meo_string_release(&scratch);
            meo_string_release(&result);
            if (!ok) goto fail;
        }
    }
    printf("PASS %u Unicode checks\n", count);
    return 0;
fail:
    fprintf(stderr, "Unicode record %u failed in mode %d\n", count, mode);
    return 1;
}
