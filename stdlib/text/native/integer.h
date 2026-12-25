#ifndef MEO_TEXT_INTEGER_H
#define MEO_TEXT_INTEGER_H

// meo:auto
/* Uses the counted span and synchronous append contract in operations.h.
   Accept one optional sign, then at least one ASCII decimal digit. */
static uint64_t meo_text_magnitude(MeoTextSpan text, int signed_target,
                                  int *negative, uint8_t *present) {
    *present = 0;
    *negative = text.length && text.bytes[0] == '-';
    size_t i = *negative || (text.length && text.bytes[0] == '+');
    if (i == text.length) return 0;
    uint64_t limit = signed_target ? (uint64_t)INT64_MAX + *negative : UINT64_MAX;
    uint64_t value = 0;
    for (; i < text.length; ++i) {
        unsigned digit = (unsigned char)text.bytes[i] - '0';
        if (digit > 9 || value > (limit - digit) / 10) return 0;
        value = value * 10 + digit;
    }
    if (!signed_target && *negative && value) return 0;
    *present = 1;
    return value;
}

static uint64_t meo_text_try_parse_uint64(MeoTextSpan text, uint8_t *present) {
    int negative;
    return meo_text_magnitude(text, 0, &negative, present);
}

static int64_t meo_text_try_parse_int64(MeoTextSpan text, uint8_t *present) {
    int negative;
    uint64_t value = meo_text_magnitude(text, 1, &negative, present);
    if (value > INT64_MAX) return INT64_MIN;
    return negative ? -(int64_t)value : (int64_t)value;
}

// meo:end
// meo:auto
static void meo_text_decimal(const struct meo_string_sink *result, uint64_t magnitude, int negative) {
    /* UINT64_MAX and the signed minimum each occupy 20 bytes. */
    char digits[20];
    size_t start = sizeof digits;
    do {
        digits[--start] = (char)('0' + magnitude % 10);
        magnitude /= 10;
    } while (magnitude);
    if (negative) digits[--start] = '-';
    result->append(result->context, digits + start, sizeof digits - start);
}

// meo:end

// meo:auto
static void meo_text_append_uint(const struct meo_string_sink *result, uint64_t value) {
    meo_text_decimal(result, value, 0);
}

// meo:end

// meo:auto
static void meo_text_append_int(const struct meo_string_sink *result, int64_t value) {
    /* Unsigned subtraction also represents the magnitude of INT64_MIN. */
    uint64_t bits = (uint64_t)value;
    meo_text_decimal(result, value < 0 ? 0 - bits : bits, value < 0);
}

// meo:end

// meo:auto
static void meo_text_append_int8(const struct meo_string_sink *result, int8_t value) {
    meo_text_append_int(result, value);
}

// meo:end

// meo:auto
static void meo_text_append_int16(const struct meo_string_sink *result, int16_t value) {
    meo_text_append_int(result, value);
}

// meo:end

// meo:auto
static void meo_text_append_int32(const struct meo_string_sink *result, int32_t value) {
    meo_text_append_int(result, value);
}

// meo:end

// meo:auto
static void meo_text_append_uint8(const struct meo_string_sink *result, uint8_t value) {
    meo_text_append_uint(result, value);
}

// meo:end

// meo:auto
static void meo_text_append_uint16(const struct meo_string_sink *result, uint16_t value) {
    meo_text_append_uint(result, value);
}

// meo:end

// meo:auto
static void meo_text_append_uint32(const struct meo_string_sink *result, uint32_t value) {
    meo_text_append_uint(result, value);
}

// meo:end
#endif
