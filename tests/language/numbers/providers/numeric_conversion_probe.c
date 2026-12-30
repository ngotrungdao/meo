/* Generated C sets platform feature macros before system headers. */
#define main sample_main
#include "program.c"
#undef main

#include <fenv.h>
#include <locale.h>

static double float_from_bits(uint64_t bits) {
    double value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static uint64_t float_bits(double value) {
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static uint32_t single_bits(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static int format_roundtrip64(uint64_t expected, const char *expected_text) {
    char text[64];
    double input = float_from_bits(expected);
    uint8_t present = 0;
    text[meo_text_format_float(text, input, 17)] = 0;
    double output = meo_text_try_parse_float64(meo_string_span(meo_string_literal(text)), &present);
    if (!present || float_bits(output) != expected || (expected_text && strcmp(text, expected_text))) {
        fprintf(stderr, "float64 formatting mismatch: %016llx -> %s\n",
                (unsigned long long)expected, text);
        return 0;
    }
    MeoString built = {0};
    MeoString scratch = {0};
    MeoSinkState state = {&built, &scratch, 0};
    struct meo_string_sink sink = meo_sink_open(&state);
    meo_text_append_float(&sink, input, 0);
    meo_sink_finish(&state);
    meo_string_release(&scratch);
    int matches = meo_string_equal(built, meo_string_literal(text));
    meo_string_release(&built);
    if (!matches) fputs("float64 string builder formatting mismatch\n", stderr);
    return matches;
}

static int format_roundtrip32(uint32_t expected, const char *expected_text) {
    char text[64];
    float input;
    uint8_t present = 0;
    memcpy(&input, &expected, sizeof(input));
    text[meo_text_format_float(text, (double)input, 9)] = 0;
    float output = meo_text_try_parse_float32(meo_string_span(meo_string_literal(text)), &present);
    if (!present || single_bits(output) != expected || (expected_text && strcmp(text, expected_text))) {
        fprintf(stderr, "float32 formatting mismatch: %08x -> %s\n", expected, text);
        return 0;
    }
    MeoString built = {0};
    MeoString scratch = {0};
    MeoSinkState state = {&built, &scratch, 0};
    struct meo_string_sink sink = meo_sink_open(&state);
    meo_text_append_float(&sink, input, 1);
    meo_sink_finish(&state);
    meo_string_release(&scratch);
    int matches = meo_string_equal(built, meo_string_literal(text));
    meo_string_release(&built);
    if (!matches) fputs("float32 string builder formatting mismatch\n", stderr);
    return matches;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "locale")) {
        if ((!setlocale(LC_NUMERIC, "de_DE.UTF-8") && !setlocale(LC_NUMERIC, "German_Germany.1252")) ||
            !strcmp(localeconv()->decimal_point, ".")) {
            puts("SKIP comma-decimal locale unavailable");
            return 0;
        }
    }
    char original_locale[128];
    const char *locale = setlocale(LC_NUMERIC, NULL);
    if (!locale || strlen(locale) >= sizeof(original_locale)) {
        fputs("could not inspect numeric locale\n", stderr);
        return 1;
    }
    strcpy(original_locale, locale);
    static const struct {
        int64_t value;
        uint64_t expected;
    } integers[] = {
        {INT64_C(9007199254740993), UINT64_C(0x4340000000000000)},
        {INT64_C(9007199254740995), UINT64_C(0x4340000000000002)},
        {-INT64_C(9007199254740993), UINT64_C(0xc340000000000000)},
        {-INT64_C(9007199254740995), UINT64_C(0xc340000000000002)},
        {INT64_MAX, UINT64_C(0x43e0000000000000)},
        {INT64_MIN, UINT64_C(0xc3e0000000000000)},
        {-INT64_C(1158280267347771974), UINT64_C(0xc3b01309c42d9bc2)},
        {INT64_C(7732000770352355725), UINT64_C(0x43dad3656f05f986)},
        {INT64_C(5119565812462026116), UINT64_C(0x43d1c3167ed6021f)},
        {INT64_C(4220552535010427149), UINT64_C(0x43cd493515a695e1)},
        {-INT64_C(2389713919734992755), UINT64_C(0xc3c094fc130a4e28)},
        {-INT64_C(6955752390750615913), UINT64_C(0xc3d821f2fc8f10ee)}
    };
    static const struct {
        uint64_t bits;
        int present;
        int64_t expected;
    } floats[] = {
        {UINT64_C(0x0000000000000000), 1, 0},
        {UINT64_C(0x8000000000000000), 1, 0},
        {UINT64_C(0x0000000000000001), 1, 0},
        {UINT64_C(0x8000000000000001), 1, 0},
        {UINT64_C(0x4029800000000000), 1, 12},
        {UINT64_C(0xc029800000000000), 1, -12},
        {UINT64_C(0x43dfffffffffffff), 1, INT64_C(9223372036854774784)},
        {UINT64_C(0xc3e0000000000000), 1, INT64_MIN},
        {UINT64_C(0x43e0000000000000), 0, 0},
        {UINT64_C(0xc3e0000000000001), 0, 0},
        {UINT64_C(0x7ff0000000000000), 0, 0},
        {UINT64_C(0xfff0000000000000), 0, 0},
        {UINT64_C(0x7ff8000000000001), 0, 0}
    };
    static const struct { int64_t value; uint32_t bits; } singles[] = {
        {INT64_C(16777217), UINT32_C(0x4b800000)},
        {INT64_C(16777219), UINT32_C(0x4b800002)},
        {-INT64_C(16777217), UINT32_C(0xcb800000)},
        {INT64_MAX, UINT32_C(0x5f000000)},
        {INT64_MIN, UINT32_C(0xdf000000)}
    };
    static const struct { uint64_t value, bits64; uint32_t bits32; } unsigned_values[] = {
        {UINT64_C(16777217), UINT64_C(0x4170000010000000), UINT32_C(0x4b800000)},
        {UINT64_C(9007199254740993), UINT64_C(0x4340000000000000), UINT32_C(0x5a000000)},
        {UINT64_C(9223372036854775808), UINT64_C(0x43e0000000000000), UINT32_C(0x5f000000)},
        {UINT64_MAX, UINT64_C(0x43f0000000000000), UINT32_C(0x5f800000)}
    };
    static const struct { uint64_t bits, value; int present; } unsigned_floats[] = {
        {UINT64_C(0xbfe0000000000000), 0, 1},
        {UINT64_C(0xbff0000000000000), 0, 0},
        {UINT64_C(0x43efffffffffffff), UINT64_C(18446744073709549568), 1},
        {UINT64_C(0x43f0000000000000), 0, 0},
        {UINT64_C(0x7ff0000000000000), 0, 0},
        {UINT64_C(0x7ff8000000000001), 0, 0}
    };
    static const struct { uint64_t input; int present; uint32_t output; } narrowing[] = {
        {UINT64_C(0x8000000000000000), 1, UINT32_C(0x80000000)},
        {UINT64_C(0x3ff0000010000000), 1, UINT32_C(0x3f800000)},
        {UINT64_C(0x3ff0000010000001), 1, UINT32_C(0x3f800001)},
        {UINT64_C(0x3ff0000030000000), 1, UINT32_C(0x3f800002)},
        {UINT64_C(0x3690000000000000), 1, 0},
        {UINT64_C(0x3690000000000001), 1, 1},
        {UINT64_C(0x36a0000000000000), 1, 1},
        {UINT64_C(0x3810000000000000), 1, UINT32_C(0x00800000)},
        {UINT64_C(0x47efffffe0000000), 1, UINT32_C(0x7f7fffff)},
        {UINT64_C(0x47effffff0000000), 0, 0},
        {UINT64_C(0x7ff0000000000000), 1, UINT32_C(0x7f800000)},
        {UINT64_C(0xfff0000000000000), 1, UINT32_C(0xff800000)},
        {UINT64_C(0x7ff8000000000001), 1, UINT32_C(0x7fc00000)}
    };
    static const struct { const char *text; int present; uint32_t bits; } decimal32[] = {
        {"1e-45", 1, 1},
        {"1e-500", 1, 0},
        {"-0", 1, UINT32_C(0x80000000)},
        {"3.4028235e38", 1, UINT32_C(0x7f7fffff)},
        {"3.4028236e38", 0, 0},
        {"1.000000059604644775390625", 1, UINT32_C(0x3f800000)},
        {"1.00000005960464477539062500000000001", 1, UINT32_C(0x3f800001)}
    };
    static const struct { const char *text; int present; uint64_t bits; } decimal64[] = {
        {"5e-324", 1, 1},
        {"2e-324", 1, 0},
        {"-0", 1, UINT64_C(0x8000000000000000)},
        {"1.7976931348623157e308", 1, UINT64_C(0x7fefffffffffffff)},
        {"1.7976931348623159e308", 0, 0},
        {"1.00000000000000011102230246251565404236316680908203125", 1, UINT64_C(0x3ff0000000000000)},
        {"1.000000000000000111022302462515654042363166809082031251", 1, UINT64_C(0x3ff0000000000001)}
    };
    static const char *invalid_decimals[] = {
        "", "+", ".", ".e1", "1e", "1e+", "1.2.3", " 1", "1 ",
        "0x1", "1_0", "NaN", "Infinity", "1e2x"
    };
    static const struct { uint64_t bits; const char *text; } formatted64[] = {
        {UINT64_C(0), "0"},
        {UINT64_C(0x8000000000000000), "-0"},
        {UINT64_C(1), "4.9406564584124654e-324"},
        {UINT64_C(0x0010000000000000), "2.2250738585072014e-308"},
        {UINT64_C(0x3fb999999999999a), "0.10000000000000001"},
        {UINT64_C(0x3ff0000800000000), "1.0000076293945312"},
        {UINT64_C(0x3ff0001800000000), "1.0000228881835938"},
        {UINT64_C(0x7fefffffffffffff), "1.7976931348623157e+308"}
    };
    static const struct { uint32_t bits; const char *text; } formatted32[] = {
        {UINT32_C(0), "0"},
        {UINT32_C(0x80000000), "-0"},
        {UINT32_C(1), "1.40129846e-45"},
        {UINT32_C(0x00800000), "1.17549435e-38"},
        {UINT32_C(0x3dcccccd), "0.100000001"},
        {UINT32_C(0x3f804000), "1.00195312"},
        {UINT32_C(0x3f80c000), "1.00585938"},
        {UINT32_C(0x7f7fffff), "3.40282347e+38"}
    };
    const int modes[] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
    int previous = fegetround();
    if (previous < 0) return 1;
    for (size_t mode = 0; mode < sizeof(modes) / sizeof(modes[0]); ++mode) {
        if (fesetround(modes[mode]) || fegetround() != modes[mode]) {
            fputs("could not set floating-point rounding mode\n", stderr);
            return 1;
        }
        for (size_t i = 0; i < sizeof(integers) / sizeof(integers[0]); ++i) {
            if (float_bits(meo_int64_to_float64(integers[i].value)) != integers[i].expected) {
                fprintf(stderr, "int64 to float64 mismatch at mode %zu, case %zu\n", mode, i);
                return 1;
            }
        }
        for (size_t i = 0; i < sizeof(floats) / sizeof(floats[0]); ++i) {
            uint8_t present = 99;
            int64_t actual = meo_float64_try_int64(float_from_bits(floats[i].bits), &present);
            if (present != floats[i].present || (present && actual != floats[i].expected)) {
                fprintf(stderr, "float64 to int64 mismatch at mode %zu, case %zu\n", mode, i);
                return 1;
            }
        }
        for (size_t i = 0; i < sizeof(singles) / sizeof(singles[0]); ++i)
            if (single_bits(meo_int64_to_float32(singles[i].value)) != singles[i].bits) {
                fprintf(stderr, "int64 to float32 mismatch at mode %zu, case %zu\n", mode, i);
                return 1;
            }
        for (size_t i = 0; i < sizeof(unsigned_values) / sizeof(unsigned_values[0]); ++i)
            if (float_bits(meo_uint64_to_float64(unsigned_values[i].value)) != unsigned_values[i].bits64 ||
                single_bits(meo_uint64_to_float32(unsigned_values[i].value)) != unsigned_values[i].bits32) {
                fprintf(stderr, "uint64 to float mismatch at mode %zu, case %zu\n", mode, i);
                return 1;
            }
        for (size_t i = 0; i < sizeof(unsigned_floats) / sizeof(unsigned_floats[0]); ++i) {
            uint8_t present = 99;
            uint64_t actual = meo_float64_try_uint64(float_from_bits(unsigned_floats[i].bits), &present);
            if (present != unsigned_floats[i].present || (present && actual != unsigned_floats[i].value)) {
                fprintf(stderr, "float64 to uint64 mismatch at mode %zu, case %zu\n", mode, i);
                return 1;
            }
        }
        for (size_t i = 0; i < sizeof(narrowing) / sizeof(narrowing[0]); ++i) {
            uint8_t present = 99;
            float value = meo_float64_try_float32(float_from_bits(narrowing[i].input), &present);
            if (present != narrowing[i].present || (present && single_bits(value) != narrowing[i].output)) {
                fprintf(stderr, "float64 to float32 mismatch at mode %zu, case %zu\n", mode, i);
                return 1;
            }
        }
        for (size_t i = 0; i < sizeof(decimal32) / sizeof(decimal32[0]); ++i) {
            uint8_t present = 99;
            float value = meo_text_try_parse_float32(meo_string_span(meo_string_literal(decimal32[i].text)), &present);
            if (present != decimal32[i].present || (present && single_bits(value) != decimal32[i].bits)) {
                fprintf(stderr, "decimal to float32 mismatch at mode %zu, case %zu\n", mode, i);
                return 1;
            }
        }
        for (size_t i = 0; i < sizeof(decimal64) / sizeof(decimal64[0]); ++i) {
            uint8_t present = 99;
            double value = meo_text_try_parse_float64(meo_string_span(meo_string_literal(decimal64[i].text)), &present);
            if (present != decimal64[i].present || (present && float_bits(value) != decimal64[i].bits)) {
                fprintf(stderr, "decimal to float64 mismatch at mode %zu, case %zu\n", mode, i);
                return 1;
            }
        }
        for (size_t i = 0; i < sizeof(invalid_decimals) / sizeof(invalid_decimals[0]); ++i) {
            uint8_t present = 99;
            (void)meo_text_try_parse_float32(meo_string_span(meo_string_literal(invalid_decimals[i])), &present);
            if (present) {
                fprintf(stderr, "accepted invalid float32 at mode %zu, case %zu\n", mode, i);
                return 1;
            }
            (void)meo_text_try_parse_float64(meo_string_span(meo_string_literal(invalid_decimals[i])), &present);
            if (present) {
                fprintf(stderr, "accepted invalid float64 at mode %zu, case %zu\n", mode, i);
                return 1;
            }
        }
        const char with_nul[] = {'1', '\0', '2'};
        uint8_t nul_present = 99;
        (void)meo_text_try_parse_float64((MeoTextSpan){with_nul, sizeof with_nul}, &nul_present);
        if (nul_present) {
            fputs("accepted embedded NUL in decimal input\n", stderr);
            return 1;
        }
        char long_midpoint[1400] = "1.00000000000000011102230246251565404236316680908203125";
        size_t length = strlen(long_midpoint);
        memset(long_midpoint + length, '0', 1300 - length);
        long_midpoint[1300] = '1';
        long_midpoint[1301] = '\0';
        uint8_t long_present = 0;
        double long_value = meo_text_try_parse_float64(meo_string_span(meo_string_literal(long_midpoint)), &long_present);
        if (!long_present || float_bits(long_value) != UINT64_C(0x3ff0000000000001)) {
            fputs("long decimal midpoint rounded incorrectly\n", stderr);
            return 1;
        }
        for (size_t i = 0; i < sizeof(formatted64) / sizeof(formatted64[0]); ++i)
            if (!format_roundtrip64(formatted64[i].bits, formatted64[i].text))
                return 1;
        for (size_t i = 0; i < sizeof(formatted32) / sizeof(formatted32[0]); ++i)
            if (!format_roundtrip32(formatted32[i].bits, formatted32[i].text))
                return 1;
        uint64_t state = UINT64_C(0xd23a504197db183f);
        for (int i = 0; i < 128; ++i) {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            if (((state >> 52) & 0x7ff) != 0x7ff && !format_roundtrip64(state, NULL))
                return 1;
            uint32_t single = (uint32_t)(state >> 16);
            if (((single >> 23) & 0xff) != 0xff && !format_roundtrip32(single, NULL))
                return 1;
        }
        static const uint64_t special[] = {
            UINT64_C(0x7ff0000000000000), UINT64_C(0xfff0000000000000),
            UINT64_C(0x7ff8000000000001)
        };
        for (size_t i = 0; i < sizeof(special) / sizeof(special[0]); ++i) {
            char expected[64], actual[64];
            double value = float_from_bits(special[i]);
            const int precisions[] = {9, 17};
            for (size_t j = 0; j < sizeof(precisions) / sizeof(precisions[0]); ++j) {
                snprintf(expected, sizeof(expected), "%.*g", precisions[j], value);
                actual[meo_text_format_float(actual, value, precisions[j])] = 0;
                if (strcmp(actual, expected)) {
                    fputs("non-finite formatting changed\n", stderr);
                    return 1;
                }
            }
        }
        const char *current_locale = setlocale(LC_NUMERIC, NULL);
        if (fegetround() != modes[mode] || !current_locale ||
            strcmp(current_locale, original_locale)) {
            fputs("formatting changed rounding mode or locale\n", stderr);
            return 1;
        }
    }
    if (fesetround(previous)) return 1;
    puts("PASS numeric conversion boundaries and rounding modes");
    return 0;
}
