#ifndef MEO_TEXT_OPERATIONS_H
#define MEO_TEXT_OPERATIONS_H

// meo:auto
static size_t meo_text_find(MeoTextSpan text, MeoTextSpan pattern, size_t start) {
    if (pattern.length > text.length - start)
        return SIZE_MAX;
    if (!pattern.length)
        return start;
    size_t last = text.length - pattern.length;
    for (size_t i = start; i <= last; ++i)
        if (text.bytes[i] == pattern.bytes[0] &&
            memcmp(text.bytes + i, pattern.bytes, pattern.length) == 0)
            return i;
    return SIZE_MAX;
}
// meo:end

// meo:auto
static inline _Bool meo_text_contains(MeoTextSpan text, MeoTextSpan pattern) {
    return meo_text_find(text, pattern, 0) != SIZE_MAX;
}
// meo:end

// meo:auto
static inline _Bool meo_text_starts_with(MeoTextSpan text, MeoTextSpan prefix) {
    return prefix.length <= text.length &&
           (!prefix.length || memcmp(text.bytes, prefix.bytes, prefix.length) == 0);
}
// meo:end

// meo:auto
static inline _Bool meo_text_ends_with(MeoTextSpan text, MeoTextSpan suffix) {
    return suffix.length <= text.length &&
           (!suffix.length || memcmp(text.bytes + text.length - suffix.length, suffix.bytes, suffix.length) == 0);
}
// meo:end

// meo:auto
static inline int64_t meo_text_code_point_count(MeoTextSpan text) {
    size_t offset = 0, count = 0;
    while (offset < text.length) {
        uint32_t code_point;
        offset += meo_text_decode(text.bytes + offset, &code_point);
        ++count;
    }
    if (count > INT64_MAX)
        meo_text_fail(NULL);
    return (int64_t)count;
}
// meo:end

// meo:auto
static int meo_text_is_space(uint32_t code_point) {
    return (code_point >= 0x0009 && code_point <= 0x000d) ||
           code_point == 0x0020 || code_point == 0x0085 || code_point == 0x00a0 ||
           code_point == 0x1680 || (code_point >= 0x2000 && code_point <= 0x200a) ||
           code_point == 0x2028 || code_point == 0x2029 || code_point == 0x202f ||
           code_point == 0x205f || code_point == 0x3000;
}
// meo:end

// meo:auto
static inline _Bool meo_text_contains_rune(MeoTextSpan text, int64_t rune) {
    if (rune < 0 || rune > 0x10ffff || (rune >= 0xd800 && rune <= 0xdfff))
        return 0;
    for (size_t offset = 0; offset < text.length;) {
        uint32_t code_point;
        offset += meo_text_decode(text.bytes + offset, &code_point);
        if (code_point == (uint32_t)rune)
            return 1;
    }
    return 0;
}
// meo:end

// meo:auto
static inline _Bool meo_text_contains_any(MeoTextSpan text, MeoTextSpan chars) {
    for (size_t offset = 0; offset < chars.length;) {
        uint32_t code_point;
        offset += meo_text_decode(chars.bytes + offset, &code_point);
        if (meo_text_contains_rune(text, code_point))
            return 1;
    }
    return 0;
}
// meo:end

// meo:auto
static inline int64_t meo_text_index_of(MeoTextSpan text, MeoTextSpan part) {
    size_t match = meo_text_find(text, part, 0);
    return match == SIZE_MAX ? -1 :
           meo_text_code_point_count((MeoTextSpan){text.bytes, match});
}
// meo:end

// meo:auto
static inline int64_t meo_text_last_index_of(MeoTextSpan text, MeoTextSpan part) {
    if (!part.length)
        return meo_text_code_point_count(text);
    if (part.length > text.length)
        return -1;
    for (size_t end = text.length - part.length + 1; end > 0; --end) {
        size_t offset = end - 1;
        if (memcmp(text.bytes + offset, part.bytes, part.length) == 0)
            return meo_text_code_point_count((MeoTextSpan){text.bytes, offset});
    }
    return -1;
}
// meo:end

// meo:auto
static inline int64_t meo_text_count(MeoTextSpan text, MeoTextSpan part) {
    if (!part.length) {
        int64_t count = meo_text_code_point_count(text);
        if (count == INT64_MAX)
            meo_text_fail(NULL);
        return count + 1;
    }
    size_t offset = 0;
    int64_t count = 0;
    for (;;) {
        size_t match = meo_text_find(text, part, offset);
        if (match == SIZE_MAX)
            return count;
        if (count == INT64_MAX)
            meo_text_fail(NULL);
        ++count;
        offset = match + part.length;
    }
}
// meo:end

// meo:auto
static inline int64_t meo_text_compare(MeoTextSpan text, MeoTextSpan other) {
    size_t common = text.length < other.length ? text.length : other.length;
    int order = common ? memcmp(text.bytes, other.bytes, common) : 0;
    if (order)
        return order < 0 ? -1 : 1;
    return (text.length > other.length) - (text.length < other.length);
}
// meo:end

// meo:auto
static int meo_text_append_range(const struct meo_string_sink *result, MeoTextSpan text, size_t start, size_t end) {
    return start >= end || result->append(result->context, text.bytes + start, end - start);
}
// meo:end

// meo:auto
static size_t meo_text_advance_scalars(MeoTextSpan text, size_t offset, int64_t count) {
    for (; count > 0; --count) {
        uint32_t code_point;
        if (offset == text.length)
            meo_text_fail("MEO string slice bounds out of range\n");
        offset += meo_text_decode(text.bytes + offset, &code_point);
    }
    return offset;
}
// meo:end

// meo:auto
static void meo_text_slice(const struct meo_string_sink *result, MeoTextSpan text, int64_t start, int64_t end) {
    if (start < 0 || end < start)
        meo_text_fail("MEO string slice bounds out of range\n");
    size_t first = meo_text_advance_scalars(text, 0, start);
    size_t last = meo_text_advance_scalars(text, first, end - start);
    meo_text_append_range(result, text, first, last);
}
// meo:end

// meo:auto
static void meo_text_trim_prefix(const struct meo_string_sink *result, MeoTextSpan text, MeoTextSpan prefix) {
    size_t start = meo_text_starts_with(text, prefix) ? prefix.length : 0;
    meo_text_append_range(result, text, start, text.length);
}
// meo:end

// meo:auto
static void meo_text_trim_suffix(const struct meo_string_sink *result, MeoTextSpan text, MeoTextSpan suffix) {
    size_t end = text.length - (meo_text_ends_with(text, suffix) ? suffix.length : 0);
    meo_text_append_range(result, text, 0, end);
}
// meo:end

// meo:auto
static void meo_text_trim_edges(const struct meo_string_sink *result, MeoTextSpan text, const MeoTextSpan *chars,
                                 int trim_left, int trim_right) {
    size_t first = 0, last = 0;
    for (size_t offset = 0; offset < text.length;) {
        uint32_t code_point;
        size_t width = meo_text_decode(text.bytes + offset, &code_point);
        int trim = chars ? meo_text_contains_rune(*chars, code_point) : meo_text_is_space(code_point);
        if (!trim) {
            if (!last)
                first = offset;
            last = offset + width;
        }
        offset += width;
    }
    if (!last && trim_left)
        first = text.length;
    meo_text_append_range(result, text, trim_left ? first : 0, trim_right ? last : text.length);
}
// meo:end

// meo:auto
static void meo_text_trim_into(const struct meo_string_sink *result, MeoTextSpan text) {
    meo_text_trim_edges(result, text, NULL, 1, 1);
}
// meo:end

// meo:auto
static void meo_text_trim_space(const struct meo_string_sink *result, MeoTextSpan text) {
    meo_text_trim_into(result, text);
}
// meo:end

// meo:auto
static void meo_text_trim_chars(const struct meo_string_sink *result, MeoTextSpan text, MeoTextSpan chars) {
    meo_text_trim_edges(result, text, &chars, 1, 1);
}
// meo:end

// meo:auto
static void meo_text_trim_left(const struct meo_string_sink *result, MeoTextSpan text, MeoTextSpan chars) {
    meo_text_trim_edges(result, text, &chars, 1, 0);
}
// meo:end

// meo:auto
static void meo_text_trim_right(const struct meo_string_sink *result, MeoTextSpan text, MeoTextSpan chars) {
    meo_text_trim_edges(result, text, &chars, 0, 1);
}
// meo:end

// meo:auto
static void meo_text_replace_matches(const struct meo_string_sink *result, MeoTextSpan text, MeoTextSpan old,
                              MeoTextSpan replacement, int64_t limit) {
    size_t offset = 0;
    while (limit != 0) {
        size_t match = meo_text_find(text, old, offset);
        if (match == SIZE_MAX)
            break;
        if (!meo_text_append_range(result, text, offset, match) ||
            !result->append(result->context, replacement.bytes, replacement.length))
            return;
        if (limit > 0)
            --limit;
        offset = match + old.length;
        if (!old.length) {
            if (offset == text.length)
                break;
            uint32_t code_point;
            size_t width = meo_text_decode(text.bytes + offset, &code_point);
            if (!meo_text_append_range(result, text, offset, offset + width)) return;
            offset += width;
        }
    }
    meo_text_append_range(result, text, offset, text.length);
}
// meo:end

// meo:auto
static void meo_text_replace_all(const struct meo_string_sink *result, MeoTextSpan text, MeoTextSpan old, MeoTextSpan replacement) {
    meo_text_replace_matches(result, text, old, replacement, -1);
}
// meo:end

// meo:auto
static void meo_text_repeat(const struct meo_string_sink *result, MeoTextSpan text, int64_t count) {
    if (count < 0) {
        meo_text_fail("MEO string repeat count must be nonnegative\n");
    }
    if (!count || !text.length)
        return;
    size_t length = (uint64_t)count > (SIZE_MAX - 1) / text.length
                    ? SIZE_MAX : text.length * (size_t)count;
    if (!result->reserve(result->context, length)) return;

    /* Batch short inputs without borrowing or exposing the growing output. */
    char block[512];
    if (count > 1 && text.length <= sizeof block / 2) {
        memcpy(block, text.bytes, text.length);
        while (text.length <= sizeof block / 2 && text.length <= length / 2) {
            memcpy(block + text.length, block, text.length);
            text.length *= 2;
        }
        text.bytes = block;
    }
    while (length) {
        size_t n = length < text.length ? length : text.length;
        if (!result->append(result->context, text.bytes, n)) return;
        length -= n;
    }
}
// meo:end

#endif
