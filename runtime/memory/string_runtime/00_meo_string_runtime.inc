#include <string.h>

struct MeoString {
    const char *bytes;
    size_t length;
    size_t capacity; /* Zero means non-owning, either static or a scoped view. */
};

static void meo_string_release(MeoString *text) {
    if (text->capacity)
        free((void *)text->bytes);
    *text = (MeoString){0};
}

static void meo_track_text(MeoOwner *entry, MeoString *slot) {
    *entry = (MeoOwner){.previous = meo_owners, .text_slot = slot};
    meo_owners = entry;
}

/* Scope-bound view. Copy before storing it outside the source lifetime. */
static MeoString meo_string_view(const char *bytes, size_t length) {
    return (MeoString){bytes, length, 0};
}

static MeoString meo_string_literal(const char *bytes) {
    return meo_string_view(bytes, strlen(bytes));
}

static int meo_string_utf8_prefix(MeoString text, size_t *bad_offset, size_t *pending, int report_lead) {
    size_t i = 0;
    while (i < text.length) {
        unsigned char first = (unsigned char)text.bytes[i];
        uint32_t value;
        size_t width;
        if (first < 0x80) { value = first; width = 1; }
        else if (first >= 0xc2 && first <= 0xdf) { value = first & 0x1f; width = 2; }
        else if (first >= 0xe0 && first <= 0xef) { value = first & 0x0f; width = 3; }
        else if (first >= 0xf0 && first <= 0xf4) { value = first & 0x07; width = 4; }
        else { *bad_offset = i; return 0; }
        if (width > text.length - i) {
            if (pending) {
                /* Retain only a suffix that can still become a valid scalar. */
                for (size_t j = 1; j < text.length - i; ++j) {
                    unsigned char next = (unsigned char)text.bytes[i + j];
                    if ((next & 0xc0) != 0x80) { *bad_offset = report_lead ? i : i + j; return 0; }
                }
                if (text.length - i > 1) {
                    unsigned char second = (unsigned char)text.bytes[i + 1];
                    if ((first == 0xe0 && second < 0xa0) || (first == 0xed && second >= 0xa0) ||
                        (first == 0xf0 && second < 0x90) || (first == 0xf4 && second >= 0x90)) {
                        *bad_offset = i; return 0;
                    }
                }
                *pending = text.length - i;
                return 1;
            }
            *bad_offset = i; return 0;
        }
        for (size_t j = 1; j < width; ++j) {
            unsigned char next = (unsigned char)text.bytes[i + j];
            if ((next & 0xc0) != 0x80) { *bad_offset = report_lead ? i : i + j; return 0; }
            value = (value << 6) | (next & 0x3f);
        }
        if ((width == 2 && value < 0x80) || (width == 3 && value < 0x800) ||
            (width == 4 && value < 0x10000) || (value >= 0xd800 && value <= 0xdfff) ||
            value > 0x10ffff) { *bad_offset = i; return 0; }
        i += width;
    }
    return 1;
}

static int meo_string_valid_utf8(MeoString text, size_t *bad_offset) {
    return meo_string_utf8_prefix(text, bad_offset, NULL, 0);
}

static void meo_string_failure(void) {
    meo_out_of_memory("MEO string allocation failed\n");
}

/* Empty destination only. Failure leaves it unchanged. */
static int meo_string_try_init(MeoString *slot, size_t length) {
    if (length == SIZE_MAX) return 0;
    char *bytes = malloc(length + 1);
    if (!bytes) return 0;
    bytes[0] = 0;
    *slot = (MeoString){bytes, 0, length + 1};
    return 1;
}

/* A borrowed span must be copied even when its capacity is zero. */
static int meo_string_try_materialize(MeoString *slot, MeoString span) {
    if (!meo_string_try_init(slot, span.length)) return 0;
    if (span.length) memcpy((char *)slot->bytes, span.bytes, span.length);
    ((char *)slot->bytes)[span.length] = 0;
    slot->length = span.length;
    return 1;
}

static MeoString meo_string_materialize(MeoString span) {
    MeoString result = {0};
    if (!meo_string_try_materialize(&result, span)) meo_string_failure();
    return result;
}

static MeoString meo_native_cstring(MeoString text) {
    if (text.length == SIZE_MAX) meo_string_failure();
    if (text.length && memchr(text.bytes, 0, text.length)) {
        fputs("MEO C string contains NUL\n", stderr);
        meo_cleanup_and_exit();
    }
    return meo_string_materialize(text);
}

/* A suffix can borrow any part of the builder. Commit only after both reads. */
static int meo_string_try_append(MeoString *builder, MeoString suffix) {
    if (!suffix.length) return 1;
    if (suffix.length >= SIZE_MAX - builder->length) return 0;
    size_t length = builder->length + suffix.length;
    if (length < builder->capacity) {
        char *bytes = (char *)builder->bytes;
        memmove(bytes + builder->length, suffix.bytes, suffix.length);
        bytes[length] = 0;
        builder->length = length;
        return 1;
    }
    size_t capacity = builder->capacity ? builder->capacity : 32;
    while (capacity <= length)
        capacity = capacity > SIZE_MAX / 2 ? length + 1 : capacity * 2;
    char *bytes = malloc(capacity);
    if (!bytes) return 0;
    if (builder->length) memcpy(bytes, builder->bytes, builder->length);
    memcpy(bytes + builder->length, suffix.bytes, suffix.length);
    bytes[length] = 0;
    meo_string_release(builder);
    *builder = (MeoString){bytes, length, capacity};
    return 1;
}

static void meo_string_append(MeoString *builder, MeoString suffix) {
    if (!meo_string_try_append(builder, suffix)) meo_string_failure();
}

#ifdef MEO_CHANNELS
static MEO_RUNTIME_THREAD_LOCAL int meo_snapshotting;
#else
#define meo_snapshotting 0
#endif
/* Clone stable values only. Use materialize for transient views. */
static int meo_string_try_clone(MeoString *slot, MeoString text) {
    if (!text.capacity && (!meo_snapshotting || !text.length)) {
        *slot = text;
        return 1;
    }
    return meo_string_try_materialize(slot, text);
}

static MeoString meo_string_copy(MeoString text) {
    MeoString copy = {0};
    if (text.capacity && !text.length) return copy;
    if (!meo_string_try_clone(&copy, text)) meo_string_failure();
    return copy;
}

static MeoString meo_string_take(MeoString *slot) {
    MeoString value = *slot;
    *slot = (MeoString){0};
    return value;
}

static void meo_string_replace(MeoString *slot, MeoString owned) {
    meo_string_release(slot);
    *slot = owned;
}

static int meo_string_equal(MeoString left, MeoString right) {
    return left.length == right.length &&
           (!left.length || memcmp(left.bytes, right.bytes, left.length) == 0);
}

static int64_t meo_string_byte_length(MeoString text) {
    if (text.length > INT64_MAX)
        meo_string_failure();
    return (int64_t)text.length;
}

/* Source literals are validated UTF-8, and string operations preserve their encoding. */
static size_t meo_string_decode(const char *bytes, uint32_t *code_point) {
    uint32_t lead = (unsigned char)bytes[0];
    size_t width = lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
    uint32_t value = width == 1 ? lead : lead & (0x7fu >> width);
    for (size_t i = 1; i < width; ++i)
        value = (value << 6) | ((unsigned char)bytes[i] & 0x3fu);
    *code_point = value;
    return width;
}

static int meo_char4_valid(uint32_t value) {
    return value <= 0x10ffffu && !(value >= 0xd800u && value <= 0xdfffu);
}

static uint32_t meo_native_char4_result(uint32_t value) {
    if (!meo_char4_valid(value)) {
        fputs("MEO invalid Unicode scalar from native function\n", stderr);
        meo_cleanup_and_exit();
    }
    return value;
}

static void meo_char4_encode(uint32_t value, uint8_t bytes[4], size_t *length) {
    if (!meo_char4_valid(value)) {
        fputs("MEO invalid Unicode scalar\n", stderr); meo_cleanup_and_exit();
    }
    if (value < 0x80u) { bytes[0] = (uint8_t)value; *length = 1; }
    else if (value < 0x800u) {
        bytes[0] = (uint8_t)(0xc0u | (value >> 6)); bytes[1] = (uint8_t)(0x80u | (value & 0x3fu)); *length = 2;
    } else if (value < 0x10000u) {
        bytes[0] = (uint8_t)(0xe0u | (value >> 12)); bytes[1] = (uint8_t)(0x80u | ((value >> 6) & 0x3fu));
        bytes[2] = (uint8_t)(0x80u | (value & 0x3fu)); *length = 3;
    } else {
        bytes[0] = (uint8_t)(0xf0u | (value >> 18)); bytes[1] = (uint8_t)(0x80u | ((value >> 12) & 0x3fu));
        bytes[2] = (uint8_t)(0x80u | ((value >> 6) & 0x3fu)); bytes[3] = (uint8_t)(0x80u | (value & 0x3fu)); *length = 4;
    }
}

static void meo_string_append_char4(MeoString *builder, uint32_t value) {
    uint8_t bytes[4]; size_t length;
    meo_char4_encode(value, bytes, &length);
    meo_string_append(builder, meo_string_view((const char *)bytes, length));
}

