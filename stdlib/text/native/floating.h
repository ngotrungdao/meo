#ifndef MEO_TEXT_FLOATING_H
#define MEO_TEXT_FLOATING_H

/* Counted input, append and failure callbacks come from operations.h. */
#include <stdio.h>
#include <float.h>
typedef struct { uint32_t word[256]; unsigned length; } MeoDecimalBig;

static void meo_decimal_multiply(MeoDecimalBig *n, unsigned factor, unsigned add) {
    uint64_t carry = add;
    for (unsigned i = 0; i < n->length; ++i) {
        uint64_t product = (uint64_t)n->word[i] * factor + carry;
        n->word[i] = (uint32_t)product;
        carry = product >> 32;
    }
    if (carry) {
        if (n->length == 256) { meo_text_fail("MEO decimal conversion overflow\n"); }
        n->word[n->length++] = (uint32_t)carry;
    }
}

// meo:auto
static int meo_decimal_bits(const MeoDecimalBig *n) {
    if (!n->length) return 0;
    uint32_t top = n->word[n->length - 1];
    int bits = (int)(n->length - 1) * 32;
    while (top) { ++bits; top >>= 1; }
    return bits;
}

// meo:end
static MeoDecimalBig meo_decimal_shift(const MeoDecimalBig *n, unsigned shift) {
    MeoDecimalBig result = {{0}, 0};
    unsigned words = shift / 32, bits = shift % 32;
    if (!n->length) return result;
    if (words + n->length + (bits != 0) > 256) {
        meo_text_fail("MEO decimal conversion overflow\n");
    }
    uint64_t carry = 0;
    for (unsigned i = 0; i < n->length; ++i) {
        uint64_t value = ((uint64_t)n->word[i] << bits) | carry;
        result.word[words + i] = (uint32_t)value;
        carry = value >> 32;
    }
    result.length = words + n->length;
    if (carry) result.word[result.length++] = (uint32_t)carry;
    return result;
}

// meo:auto
static int meo_decimal_compare(const MeoDecimalBig *a, const MeoDecimalBig *b) {
    if (a->length != b->length) return a->length > b->length ? 1 : -1;
    for (unsigned i = a->length; i; --i)
        if (a->word[i - 1] != b->word[i - 1]) return a->word[i - 1] > b->word[i - 1] ? 1 : -1;
    return 0;
}

static void meo_decimal_subtract(MeoDecimalBig *a, const MeoDecimalBig *b) {
    uint64_t borrow = 0;
    for (unsigned i = 0; i < a->length; ++i) {
        uint64_t sub = (i < b->length ? b->word[i] : 0) + borrow;
        uint64_t old = a->word[i];
        a->word[i] = (uint32_t)(old - sub);
        borrow = old < sub;
    }
    while (a->length && !a->word[a->length - 1]) --a->length;
}

/* 1200 significant digits exceed the exact decimal length of every binary64 midpoint. */
static uint64_t meo_text_parse_decimal(MeoTextSpan text, int single, uint8_t *present) {
    size_t i = 0;
    int negative = 0, point = 0, digits = 0, significant = 0, sticky = 0;
    int kept = 0;
    int64_t fractional = 0, dropped = 0, decimal_exponent = 0;
    MeoDecimalBig numerator = {{0}, 0}, denominator = {{1}, 1};
#if FLT_RADIX != 2 || FLT_MANT_DIG != 24 || FLT_MAX_EXP != 128 || DBL_MANT_DIG != 53 || DBL_MAX_EXP != 1024
    meo_text_fail("MEO decimal conversion requires binary32 and binary64\n");
#endif
    if (sizeof(float) != 4 || sizeof(double) != 8) {
        meo_text_fail("MEO decimal conversion requires binary32 and binary64\n");
    }
    *present = 0;
    if (text.length > INT64_MAX / 4) meo_text_fail(NULL);
    if (i < text.length && (text.bytes[i] == '+' || text.bytes[i] == '-')) negative = text.bytes[i++] == '-';
    while (i < text.length) {
        unsigned char c = (unsigned char)text.bytes[i];
        if (c == '.' && !point) { point = 1; ++i; continue; }
        if (c < '0' || c > '9') break;
        digits = 1;
        if (point) ++fractional;
        if (c != '0') significant = 1;
        if (significant) {
            if (kept < 1200) { meo_decimal_multiply(&numerator, 10, c - '0'); ++kept; }
            else { ++dropped; if (c != '0') sticky = 1; }
        }
        ++i;
    }
    if (!digits) return 0;
    if (i < text.length && (text.bytes[i] == 'e' || text.bytes[i] == 'E')) {
        int exp_negative = 0, exp_digits = 0;
        ++i;
        if (i < text.length && (text.bytes[i] == '+' || text.bytes[i] == '-')) exp_negative = text.bytes[i++] == '-';
        while (i < text.length && text.bytes[i] >= '0' && text.bytes[i] <= '9') {
            if (decimal_exponent < INT64_MAX / 100) decimal_exponent = decimal_exponent * 10 + (text.bytes[i] - '0');
            exp_digits = 1; ++i;
        }
        if (!exp_digits) return 0;
        if (exp_negative) decimal_exponent = -decimal_exponent;
    }
    if (i != text.length) return 0;
    uint64_t sign = negative ? (single ? UINT64_C(0x80000000) : UINT64_C(0x8000000000000000)) : 0;
    if (!significant) { *present = 1; return sign; }
    int64_t exp10 = decimal_exponent - fractional + dropped;
    int64_t order = exp10 + kept - 1;
    if (order > 309) return 0;
    if (order < -325) { *present = 1; return sign; }
    if (exp10 >= 0) for (int64_t j = 0; j < exp10; ++j) meo_decimal_multiply(&numerator, 5, 0);
    else for (int64_t j = 0; j > exp10; --j) meo_decimal_multiply(&denominator, 5, 0);
    int delta = meo_decimal_bits(&numerator) - meo_decimal_bits(&denominator);
    MeoDecimalBig shifted = delta >= 0 ? meo_decimal_shift(&denominator, (unsigned)delta) : meo_decimal_shift(&numerator, (unsigned)-delta);
    int comparison = delta >= 0 ? meo_decimal_compare(&numerator, &shifted) : meo_decimal_compare(&shifted, &denominator);
    int exponent = delta - (comparison < 0) + (int)exp10;
    int precision = single ? 24 : 53, minimum = single ? -126 : -1022, maximum = single ? 127 : 1023;
    if (exponent > maximum) return 0;
    int target = exponent < minimum ? minimum : exponent;
    int scale = (int)exp10 + precision - 1 - target;
    if (scale >= 0) numerator = meo_decimal_shift(&numerator, (unsigned)scale);
    else denominator = meo_decimal_shift(&denominator, (unsigned)-scale);
    int quotient_bits = meo_decimal_bits(&numerator) - meo_decimal_bits(&denominator);
    uint64_t quotient = 0;
    for (int bit = quotient_bits; bit >= 0; --bit) {
        shifted = meo_decimal_shift(&denominator, (unsigned)bit);
        if (meo_decimal_compare(&numerator, &shifted) >= 0) {
            meo_decimal_subtract(&numerator, &shifted);
            quotient |= UINT64_C(1) << bit;
        }
    }
    shifted = meo_decimal_shift(&numerator, 1);
    comparison = meo_decimal_compare(&shifted, &denominator);
    if (comparison > 0 || (comparison == 0 && (sticky || (quotient & 1)))) ++quotient;
    if (quotient == (UINT64_C(1) << precision)) { quotient >>= 1; ++target; }
    if (target > maximum) return 0;
    uint64_t hidden = UINT64_C(1) << (precision - 1);
    if (quotient >= hidden) {
        uint64_t biased = (uint64_t)(target + (single ? 127 : 1023));
        sign |= (biased << (precision - 1)) | (quotient - hidden);
    } else sign |= quotient;
    *present = 1;
    return sign;
}

static float meo_text_try_parse_float32(MeoTextSpan text, uint8_t *present) {
    uint32_t bits = (uint32_t)meo_text_parse_decimal(text, 1, present);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}
static double meo_text_try_parse_float64(MeoTextSpan text, uint8_t *present) {
    uint64_t bits = meo_text_parse_decimal(text, 0, present);
    double value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

// meo:end
// meo:auto
static uint32_t meo_decimal_divide(MeoDecimalBig *n, uint32_t divisor) {
    uint64_t remainder = 0;
    for (unsigned i = n->length; i; --i) {
        uint64_t current = (remainder << 32) | n->word[i - 1];
        n->word[i - 1] = (uint32_t)(current / divisor);
        remainder = current % divisor;
    }
    while (n->length && !n->word[n->length - 1]) --n->length;
    return (uint32_t)remainder;
}

static size_t meo_text_format_float(char text[64], double value, int precision) {
#if FLT_RADIX != 2 || DBL_MANT_DIG != 53 || DBL_MAX_EXP != 1024
    meo_text_fail("MEO float formatting requires binary64\n");
#endif
    if (sizeof(double) != 8) {
        meo_text_fail("MEO float formatting requires binary64\n");
    }
    uint64_t bits;
    memcpy(&bits, &value, sizeof bits);
    unsigned exponent = (unsigned)((bits >> 52) & 0x7ff);
    uint64_t significand = bits & UINT64_C(0xfffffffffffff);
    if (exponent == 0x7ff) {
        int written = snprintf(text, 64, "%.*g", precision, value);
        if (written < 0 || written >= 64) {
            meo_text_fail("MEO float formatting failed\n");
        }
        return (size_t)written;
    }
    char *out = text;
    if (bits >> 63) *out++ = '-';
    if (!exponent && !significand) { *out++ = '0'; return (size_t)(out - text); }
    int power = exponent ? (int)exponent - 1023 - 52 : -1074;
    if (exponent) significand |= UINT64_C(1) << 52;
    while (power < 0 && !(significand & 1)) { significand >>= 1; ++power; }
    MeoDecimalBig integer = {{0}, 0};
    integer.word[0] = (uint32_t)significand;
    integer.word[1] = (uint32_t)(significand >> 32);
    integer.length = integer.word[1] ? 2 : 1;
    int decimal_power = 0;
    if (power < 0) {
        decimal_power = power;
        for (int i = 0; i > power; --i) meo_decimal_multiply(&integer, 5, 0);
    } else integer = meo_decimal_shift(&integer, (unsigned)power);
    uint32_t groups[90];
    unsigned group_count = 0;
    while (integer.length) {
        if (group_count == sizeof groups / sizeof groups[0]) {
            meo_text_fail("MEO float formatting overflow\n");
        }
        groups[group_count++] = meo_decimal_divide(&integer, 1000000000);
    }
    char decimal[810];
    int length = 0;
    uint32_t group = groups[--group_count], divisor = 100000000;
    while (divisor > 1 && group < divisor) divisor /= 10;
    for (; divisor; divisor /= 10) { decimal[length++] = (char)('0' + group / divisor); group %= divisor; }
    while (group_count) {
        group = groups[--group_count];
        for (divisor = 100000000; divisor; divisor /= 10) {
            decimal[length++] = (char)('0' + group / divisor); group %= divisor;
        }
    }
    int decimal_exponent = length - 1 + decimal_power;
    int count = length < precision ? length : precision;
    if (length > precision) {
        int round = decimal[precision] > '5';
        if (decimal[precision] == '5') {
            round = (decimal[precision - 1] - '0') & 1;
            for (int i = precision + 1; i < length && !round; ++i) round = decimal[i] != '0';
        }
        if (round) {
            int i = count - 1;
            while (i >= 0 && decimal[i] == '9') decimal[i--] = '0';
            if (i >= 0) ++decimal[i];
            else { decimal[0] = '1'; ++decimal_exponent; }
        }
    }
    while (count > 1 && decimal[count - 1] == '0') --count;
    if (decimal_exponent < -4 || decimal_exponent >= precision) {
        *out++ = decimal[0];
        if (count > 1) { *out++ = '.'; for (int i = 1; i < count; ++i) *out++ = decimal[i]; }
        *out++ = 'e';
        int e = decimal_exponent;
        if (e < 0) { *out++ = '-'; e = -e; } else *out++ = '+';
        if (e >= 100) *out++ = (char)('0' + e / 100);
        *out++ = (char)('0' + e / 10 % 10);
        *out++ = (char)('0' + e % 10);
    } else if (decimal_exponent < 0) {
        *out++ = '0'; *out++ = '.';
        for (int i = -1; i > decimal_exponent; --i) *out++ = '0';
        for (int i = 0; i < count; ++i) *out++ = decimal[i];
    } else {
        int integer_digits = decimal_exponent + 1;
        for (int i = 0; i < integer_digits; ++i) *out++ = i < count ? decimal[i] : '0';
        if (count > integer_digits) {
            *out++ = '.';
            for (int i = integer_digits; i < count; ++i) *out++ = decimal[i];
        }
    }
    return (size_t)(out - text);
}

/* The span is consumed synchronously before the local buffer expires. */
static void meo_text_append_float(const struct meo_string_sink *result, double value, int single) {
    char text[64];
    size_t length = meo_text_format_float(text, value, single ? 9 : 17);
    result->append(result->context, text, length);
}

// meo:end

// meo:auto
static void meo_text_append_float32(const struct meo_string_sink *result, float value) {
    meo_text_append_float(result, value, 1);
}

// meo:end

// meo:auto
static void meo_text_append_float64(const struct meo_string_sink *result, double value) {
    meo_text_append_float(result, value, 0);
}

// meo:end
#endif
