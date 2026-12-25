/* Cross-check the binary search against a linear table walk. Exercise
   encoded output for mapped scalars and identity for the remaining ones.
   Context-sensitive final sigma is covered by unicode_case.meo. */
#define main unused_entry
#include "program.c"
#undef main
#include <assert.h>

/* A fold-only program deliberately omits managed sink construction. */
typedef struct { uint8_t bytes[12]; size_t length; } ScalarOutput;
static int append_scalar_bytes(void *context, const char *bytes, size_t n) {
    ScalarOutput *out = context;
    assert(n <= sizeof out->bytes - out->length);
    memcpy(out->bytes + out->length, bytes, n);
    out->length += n;
    return 1;
}

static void check_table(const MeoCaseMapping *entries, size_t length, void (*convert)(const struct meo_string_sink *, MeoTextSpan)) {
    size_t row = 0;
    for (uint32_t cp = 0; cp <= 0x10ffff; cp++) {
        if (!meo_char4_valid(cp)) continue;
        while (row < length && entries[row].last < cp) ++row;
        uint32_t mapped[3];
        unsigned n = meo_case_map(entries, length, cp, mapped);
        if (row == length || entries[row].first > cp) {
            assert(n == 1 && mapped[0] == cp);
            continue;
        }
        const MeoCaseMapping *e = entries + row;
        assert(n == e->length);
        uint8_t input[4], expected[12];
        size_t bytes, end = 0;
        meo_char4_encode(cp, input, &bytes);
        for (unsigned j = 0; j < n; ++j) {
            uint32_t target = e->mapped[j] + (j ? 0 : cp - e->first);
            assert(target == mapped[j]);
            size_t width;
            meo_char4_encode(target, expected + end, &width);
            end += width;
        }
        MeoTextSpan span = {(char *)input, bytes};
        if (convert) {
            ScalarOutput result = {0};
            struct meo_string_sink sink = {.context = &result, .append = append_scalar_bytes};
            convert(&sink, span);
            assert(result.length == end && !memcmp(result.bytes, expected, end));
        } else assert(meo_text_equal_fold(span, (MeoTextSpan){(char *)expected, end}));
    }
}

#define CHECK(table, fn) check_table(table, sizeof table / sizeof *table, fn)

static void check_scalars(void) {
    for (uint32_t cp = 0; cp <= 0x10ffff; ++cp) {
        if (cp >= 0xd800 && cp <= 0xdfff) {
            assert(!meo_char4_valid(cp));
            continue;
        }
        assert(meo_char4_valid(cp));
        uint8_t bytes[4];
        size_t length, bad = 0;
        uint32_t decoded;
        meo_char4_encode(cp, bytes, &length);
        assert(length == 1u + (cp >= 0x80) + (cp >= 0x800) + (cp >= 0x10000));
        MeoString text = meo_string_view((const char *)bytes, length);
        assert(meo_string_valid_utf8(text, &bad));
        assert(meo_string_decode(text.bytes, &decoded) == length && decoded == cp);
        for (size_t n = 1; n < length; ++n) {
            text.length = n;
            assert(!meo_string_valid_utf8(text, &bad) && bad == 0);
        }
    }
    assert(!meo_char4_valid(0x110000) && !meo_char4_valid(UINT32_MAX));
}

int main(void) {
    check_scalars();
    CHECK(meo_case_lower, meo_text_to_lower);
    CHECK(meo_case_upper, meo_text_to_upper);
    CHECK(meo_case_title, meo_text_to_title);
    CHECK(meo_case_fold, NULL);
    puts("PASS all scalar lookups and mapped output");
}
