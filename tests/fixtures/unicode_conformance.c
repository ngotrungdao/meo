#define main vo_unused_main
#include "program.c"
#undef main
#include <assert.h>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif

/* Length-prefixed records preserve NUL. All fixtures are generated locally. */
static VoTextSpan read_span(char *buffer) {
    uint32_t n;
    assert(fread(&n, sizeof n, 1, stdin) == 1 && n <= 8192);
    assert(fread(buffer, 1, n, stdin) == n);
    return (VoTextSpan){buffer, n};
}

int main(void) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    void (*forms[])(const struct vo4_string_sink *, VoTextSpan) = {vo_text_nfc, vo_text_nfd, vo_text_nfkc, vo_text_nfkd};
    char source[8192], expected[8192];
    int mode;
    unsigned count = 0;
    while ((mode = getchar()) != EOF) {
        VoTextSpan t = read_span(source), want = read_span(expected);
        ++count;
        if (mode == 4) {
            VoWordState state = {0};
            size_t k = 0;
            for (size_t i = 0; i < t.length;) {
                uint32_t cp;
                i += vo_text_decode(t.bytes + i, &cp);
                if (k >= want.length || vo_word_break(&state, t, i, cp) != expected[k++]) goto fail;
            }
            if (k != want.length) goto fail;
        } else {
            VoString result = {0}, scratch = {0};
            VoSinkState state = {&result, &scratch, 0};
            struct vo4_string_sink sink = vo_sink_open(&state);
            forms[mode](&sink, t);
            vo_sink_finish(&state);
            int ok = result.length == want.length && (!want.length || !memcmp(result.bytes, expected, want.length));
            vo_string_release(&scratch);
            vo_string_release(&result);
            if (!ok) goto fail;
        }
    }
    printf("PASS %u Unicode checks\n", count);
    return 0;
fail:
    fprintf(stderr, "Unicode record %u failed in mode %d\n", count, mode);
    return 1;
}
