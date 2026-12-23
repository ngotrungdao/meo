#ifndef VO4_TEXT_OPERATIONS_H
#define VO4_TEXT_OPERATIONS_H

// vo4:auto
static size_t vo_text_find(VoTextSpan text, VoTextSpan pattern, size_t start) {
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
// vo4:end

// vo4:auto
static inline _Bool vo_text_contains(VoTextSpan text, VoTextSpan pattern) {
    return vo_text_find(text, pattern, 0) != SIZE_MAX;
}
// vo4:end

// vo4:auto
static inline _Bool vo_text_starts_with(VoTextSpan text, VoTextSpan prefix) {
    return prefix.length <= text.length &&
           (!prefix.length || memcmp(text.bytes, prefix.bytes, prefix.length) == 0);
}
// vo4:end

// vo4:auto
static inline _Bool vo_text_ends_with(VoTextSpan text, VoTextSpan suffix) {
    return suffix.length <= text.length &&
           (!suffix.length || memcmp(text.bytes + text.length - suffix.length, suffix.bytes, suffix.length) == 0);
}
// vo4:end

// vo4:auto
static inline int64_t vo_text_code_point_count(VoTextSpan text) {
    size_t offset = 0, count = 0;
    while (offset < text.length) {
        uint32_t code_point;
        offset += vo_text_decode(text.bytes + offset, &code_point);
        ++count;
    }
    if (count > INT64_MAX)
        vo_text_fail(NULL);
    return (int64_t)count;
}
// vo4:end

// vo4:auto
static int vo_text_is_space(uint32_t code_point) {
    return (code_point >= 0x0009 && code_point <= 0x000d) ||
           code_point == 0x0020 || code_point == 0x0085 || code_point == 0x00a0 ||
           code_point == 0x1680 || (code_point >= 0x2000 && code_point <= 0x200a) ||
           code_point == 0x2028 || code_point == 0x2029 || code_point == 0x202f ||
           code_point == 0x205f || code_point == 0x3000;
}
// vo4:end

// vo4:auto
static inline _Bool vo_text_contains_rune(VoTextSpan text, int64_t rune) {
    if (rune < 0 || rune > 0x10ffff || (rune >= 0xd800 && rune <= 0xdfff))
        return 0;
    for (size_t offset = 0; offset < text.length;) {
        uint32_t code_point;
        offset += vo_text_decode(text.bytes + offset, &code_point);
        if (code_point == (uint32_t)rune)
            return 1;
    }
    return 0;
}
// vo4:end

// vo4:auto
static inline _Bool vo_text_contains_any(VoTextSpan text, VoTextSpan chars) {
    for (size_t offset = 0; offset < chars.length;) {
        uint32_t code_point;
        offset += vo_text_decode(chars.bytes + offset, &code_point);
        if (vo_text_contains_rune(text, code_point))
            return 1;
    }
    return 0;
}
// vo4:end

// vo4:auto
static inline int64_t vo_text_index_of(VoTextSpan text, VoTextSpan part) {
    size_t match = vo_text_find(text, part, 0);
    return match == SIZE_MAX ? -1 :
           vo_text_code_point_count((VoTextSpan){text.bytes, match});
}
// vo4:end

// vo4:auto
static inline int64_t vo_text_last_index_of(VoTextSpan text, VoTextSpan part) {
    if (!part.length)
        return vo_text_code_point_count(text);
    if (part.length > text.length)
        return -1;
    for (size_t end = text.length - part.length + 1; end > 0; --end) {
        size_t offset = end - 1;
        if (memcmp(text.bytes + offset, part.bytes, part.length) == 0)
            return vo_text_code_point_count((VoTextSpan){text.bytes, offset});
    }
    return -1;
}
// vo4:end

// vo4:auto
static inline int64_t vo_text_count(VoTextSpan text, VoTextSpan part) {
    if (!part.length) {
        int64_t count = vo_text_code_point_count(text);
        if (count == INT64_MAX)
            vo_text_fail(NULL);
        return count + 1;
    }
    size_t offset = 0;
    int64_t count = 0;
    for (;;) {
        size_t match = vo_text_find(text, part, offset);
        if (match == SIZE_MAX)
            return count;
        if (count == INT64_MAX)
            vo_text_fail(NULL);
        ++count;
        offset = match + part.length;
    }
}
// vo4:end

// vo4:auto
static inline int64_t vo_text_compare(VoTextSpan text, VoTextSpan other) {
    size_t common = text.length < other.length ? text.length : other.length;
    int order = common ? memcmp(text.bytes, other.bytes, common) : 0;
    if (order)
        return order < 0 ? -1 : 1;
    return (text.length > other.length) - (text.length < other.length);
}
// vo4:end

// vo4:auto
static int vo_text_append_range(const struct vo4_string_sink *result, VoTextSpan text, size_t start, size_t end) {
    return start >= end || result->append(result->context, text.bytes + start, end - start);
}
// vo4:end

// vo4:auto
static size_t vo_text_advance_scalars(VoTextSpan text, size_t offset, int64_t count) {
    for (; count > 0; --count) {
        uint32_t code_point;
        if (offset == text.length)
            vo_text_fail("VO4 string slice bounds out of range\n");
        offset += vo_text_decode(text.bytes + offset, &code_point);
    }
    return offset;
}
// vo4:end

// vo4:auto
static void vo_text_slice(const struct vo4_string_sink *result, VoTextSpan text, int64_t start, int64_t end) {
    if (start < 0 || end < start)
        vo_text_fail("VO4 string slice bounds out of range\n");
    size_t first = vo_text_advance_scalars(text, 0, start);
    size_t last = vo_text_advance_scalars(text, first, end - start);
    vo_text_append_range(result, text, first, last);
}
// vo4:end

// vo4:auto
static void vo_text_trim_prefix(const struct vo4_string_sink *result, VoTextSpan text, VoTextSpan prefix) {
    size_t start = vo_text_starts_with(text, prefix) ? prefix.length : 0;
    vo_text_append_range(result, text, start, text.length);
}
// vo4:end

// vo4:auto
static void vo_text_trim_suffix(const struct vo4_string_sink *result, VoTextSpan text, VoTextSpan suffix) {
    size_t end = text.length - (vo_text_ends_with(text, suffix) ? suffix.length : 0);
    vo_text_append_range(result, text, 0, end);
}
// vo4:end

// vo4:auto
static void vo_text_trim_edges(const struct vo4_string_sink *result, VoTextSpan text, const VoTextSpan *chars,
                                 int trim_left, int trim_right) {
    size_t first = 0, last = 0;
    for (size_t offset = 0; offset < text.length;) {
        uint32_t code_point;
        size_t width = vo_text_decode(text.bytes + offset, &code_point);
        int trim = chars ? vo_text_contains_rune(*chars, code_point) : vo_text_is_space(code_point);
        if (!trim) {
            if (!last)
                first = offset;
            last = offset + width;
        }
        offset += width;
    }
    if (!last && trim_left)
        first = text.length;
    vo_text_append_range(result, text, trim_left ? first : 0, trim_right ? last : text.length);
}
// vo4:end

// vo4:auto
static void vo_text_trim_into(const struct vo4_string_sink *result, VoTextSpan text) {
    vo_text_trim_edges(result, text, NULL, 1, 1);
}
// vo4:end

// vo4:auto
static void vo_text_trim_space(const struct vo4_string_sink *result, VoTextSpan text) {
    vo_text_trim_into(result, text);
}
// vo4:end

// vo4:auto
static void vo_text_trim_chars(const struct vo4_string_sink *result, VoTextSpan text, VoTextSpan chars) {
    vo_text_trim_edges(result, text, &chars, 1, 1);
}
// vo4:end

// vo4:auto
static void vo_text_trim_left(const struct vo4_string_sink *result, VoTextSpan text, VoTextSpan chars) {
    vo_text_trim_edges(result, text, &chars, 1, 0);
}
// vo4:end

// vo4:auto
static void vo_text_trim_right(const struct vo4_string_sink *result, VoTextSpan text, VoTextSpan chars) {
    vo_text_trim_edges(result, text, &chars, 0, 1);
}
// vo4:end

// vo4:auto
static void vo_text_replace_matches(const struct vo4_string_sink *result, VoTextSpan text, VoTextSpan old,
                              VoTextSpan replacement, int64_t limit) {
    size_t offset = 0;
    while (limit != 0) {
        size_t match = vo_text_find(text, old, offset);
        if (match == SIZE_MAX)
            break;
        if (!vo_text_append_range(result, text, offset, match) ||
            !result->append(result->context, replacement.bytes, replacement.length))
            return;
        if (limit > 0)
            --limit;
        offset = match + old.length;
        if (!old.length) {
            if (offset == text.length)
                break;
            uint32_t code_point;
            size_t width = vo_text_decode(text.bytes + offset, &code_point);
            if (!vo_text_append_range(result, text, offset, offset + width)) return;
            offset += width;
        }
    }
    vo_text_append_range(result, text, offset, text.length);
}
// vo4:end

// vo4:auto
static void vo_text_replace_all(const struct vo4_string_sink *result, VoTextSpan text, VoTextSpan old, VoTextSpan replacement) {
    vo_text_replace_matches(result, text, old, replacement, -1);
}
// vo4:end

// vo4:auto
static void vo_text_repeat(const struct vo4_string_sink *result, VoTextSpan text, int64_t count) {
    if (count < 0) {
        vo_text_fail("VO4 string repeat count must be nonnegative\n");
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
// vo4:end

#endif
