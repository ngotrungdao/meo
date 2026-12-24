#include <string.h>

struct VoString {
    const char *bytes;
    size_t length;
    size_t capacity; /* Zero means non-owning, either static or a scoped view. */
};

static void vo_string_release(VoString *text) {
    if (text->capacity)
        free((void *)text->bytes);
    *text = (VoString){0};
}

static void vo_track_text(VoOwner *entry, VoString *slot) {
    *entry = (VoOwner){.previous = vo_owners, .text_slot = slot};
    vo_owners = entry;
}

/* Scope-bound view. Copy before storing it outside the source lifetime. */
static VoString vo_string_view(const char *bytes, size_t length) {
    return (VoString){bytes, length, 0};
}

static VoString vo_string_literal(const char *bytes) {
    return vo_string_view(bytes, strlen(bytes));
}

static int vo_string_utf8_prefix(VoString text, size_t *bad_offset, size_t *pending, int report_lead) {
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

static int vo_string_valid_utf8(VoString text, size_t *bad_offset) {
    return vo_string_utf8_prefix(text, bad_offset, NULL, 0);
}

static void vo_string_failure(void) {
    vo_out_of_memory("VO4 string allocation failed\n");
}

/* Empty destination only. Failure leaves it unchanged. */
static int vo_string_try_init(VoString *slot, size_t length) {
    if (length == SIZE_MAX) return 0;
    char *bytes = malloc(length + 1);
    if (!bytes) return 0;
    bytes[0] = 0;
    *slot = (VoString){bytes, 0, length + 1};
    return 1;
}

/* A borrowed span must be copied even when its capacity is zero. */
static int vo_string_try_materialize(VoString *slot, VoString span) {
    if (!vo_string_try_init(slot, span.length)) return 0;
    if (span.length) memcpy((char *)slot->bytes, span.bytes, span.length);
    ((char *)slot->bytes)[span.length] = 0;
    slot->length = span.length;
    return 1;
}

static VoString vo_string_materialize(VoString span) {
    VoString result = {0};
    if (!vo_string_try_materialize(&result, span)) vo_string_failure();
    return result;
}

static VoString vo_native_cstring(VoString text) {
    if (text.length == SIZE_MAX) vo_string_failure();
    if (text.length && memchr(text.bytes, 0, text.length)) {
        fputs("VO4 C string contains NUL\n", stderr);
        vo_cleanup_and_exit();
    }
    return vo_string_materialize(text);
}

/* A suffix can borrow any part of the builder. Commit only after both reads. */
static int vo_string_try_append(VoString *builder, VoString suffix) {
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
    vo_string_release(builder);
    *builder = (VoString){bytes, length, capacity};
    return 1;
}

static void vo_string_append(VoString *builder, VoString suffix) {
    if (!vo_string_try_append(builder, suffix)) vo_string_failure();
}

#ifdef VO4_CHANNELS
static VO4_RUNTIME_THREAD_LOCAL int vo_snapshotting;
#else
#define vo_snapshotting 0
#endif
/* Clone stable values only. Use materialize for transient views. */
static int vo_string_try_clone(VoString *slot, VoString text) {
    if (!text.capacity && (!vo_snapshotting || !text.length)) {
        *slot = text;
        return 1;
    }
    return vo_string_try_materialize(slot, text);
}

static VoString vo_string_copy(VoString text) {
    VoString copy = {0};
    if (text.capacity && !text.length) return copy;
    if (!vo_string_try_clone(&copy, text)) vo_string_failure();
    return copy;
}

static VoString vo_string_take(VoString *slot) {
    VoString value = *slot;
    *slot = (VoString){0};
    return value;
}

static void vo_string_replace(VoString *slot, VoString owned) {
    vo_string_release(slot);
    *slot = owned;
}

static int vo_string_equal(VoString left, VoString right) {
    return left.length == right.length &&
           (!left.length || memcmp(left.bytes, right.bytes, left.length) == 0);
}

static int64_t vo_string_byte_length(VoString text) {
    if (text.length > INT64_MAX)
        vo_string_failure();
    return (int64_t)text.length;
}

/* Source literals are validated UTF-8, and string operations preserve their encoding. */
static size_t vo_string_decode(const char *bytes, uint32_t *code_point) {
    uint32_t lead = (unsigned char)bytes[0];
    size_t width = lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
    uint32_t value = width == 1 ? lead : lead & (0x7fu >> width);
    for (size_t i = 1; i < width; ++i)
        value = (value << 6) | ((unsigned char)bytes[i] & 0x3fu);
    *code_point = value;
    return width;
}

static int vo_char4_valid(uint32_t value) {
    return value <= 0x10ffffu && !(value >= 0xd800u && value <= 0xdfffu);
}

static uint32_t vo_native_char4_result(uint32_t value) {
    if (!vo_char4_valid(value)) {
        fputs("VO4 invalid Unicode scalar from native function\n", stderr);
        vo_cleanup_and_exit();
    }
    return value;
}

static void vo_char4_encode(uint32_t value, uint8_t bytes[4], size_t *length) {
    if (!vo_char4_valid(value)) {
        fputs("VO4 invalid Unicode scalar\n", stderr); vo_cleanup_and_exit();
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

static void vo_string_append_char4(VoString *builder, uint32_t value) {
    uint8_t bytes[4]; size_t length;
    vo_char4_encode(value, bytes, &length);
    vo_string_append(builder, vo_string_view((const char *)bytes, length));
}

