typedef struct MeoNativeStringResult {
    MeoString text;
    const char *reason;
    int64_t offset;
} MeoNativeStringResult;

static MeoNativeStringResult meo_native_pointer_copy_utf8z(const void *pointer, int64_t bound) {
    MeoNativeStringResult result = {0};
    if (!pointer) {
        result.reason = MEO_UTF8_NULL_POINTER; result.offset = -1; return result;
    }
    if (bound <= 0 || (uint64_t)bound > SIZE_MAX) {
        result.reason = MEO_UTF8_INVALID_BOUND; result.offset = -1; return result;
    }
    const unsigned char *bytes = pointer;
    size_t length = 0, limit = (size_t)bound;
    while (length < limit && bytes[length]) ++length;
    if (length == limit) {
        result.reason = MEO_UTF8_MISSING_TERMINATOR; result.offset = bound; return result;
    }
    /* Bounded C strings report the lead byte of a malformed scalar. */
    size_t bad = 0;
    MeoString span = {(const char *)bytes, length, 0};
    if (!meo_string_utf8_prefix(span, &bad, NULL, 1)) {
        result.reason = MEO_UTF8_MALFORMED; result.offset = (int64_t)bad; return result;
    }
    if (length) result.text = meo_string_materialize(span);
    return result;
}

static MeoNativeStringResult meo_native_copy_utf8z(MeoNativeResource *resource, int64_t bound) {
    if (!resource || !resource->handle) {
        MeoNativeStringResult result = {0};
        result.reason = MEO_UTF8_CLOSED_RESOURCE; result.offset = -1; return result;
    }
    return meo_native_pointer_copy_utf8z(meo_native_resource_borrow(resource), bound);
}

typedef struct MeoUtf8Result {
    MeoString text;
    const char *reason;
    int64_t offset, count;
} MeoUtf8Result;
static int meo_utf8_range(const MeoNativeBuffer *buffer, int64_t offset, int64_t length) {
    return offset >= 0 && length >= 0 && (uint64_t)offset <= buffer->length &&
           (uint64_t)length <= buffer->length - (size_t)offset;
}
static MeoUtf8Result meo_utf8_read(const MeoNativeBuffer *buffer, int64_t offset, int64_t length) {
    MeoUtf8Result result = {0};
    if (!meo_utf8_range(buffer, offset, length)) {
        result.reason = MEO_UTF8_RANGE; result.offset = -1; return result;
    }
    if (!length) return result;
    MeoString span = {(const char *)buffer->bytes + (size_t)offset, (size_t)length, 0};
    size_t bad = 0, pending = 0;
    if (!meo_string_utf8_prefix(span, &bad, &pending, 0) || pending) {
        result.reason = MEO_UTF8_MALFORMED;
        result.offset = pending ? length - (int64_t)pending : (int64_t)bad;
        return result;
    }
    /* A capacity-zero span borrows mutable bytes. Always materialize a copy. */
    result.text = meo_string_materialize(span);
    return result;
}
static MeoUtf8Result meo_utf8_encode(MeoNativeBuffer *buffer, MeoString text, int64_t source, int64_t destination) {
    MeoUtf8Result result = {0};
    if (source < 0 || destination < 0 || (uint64_t)source > text.length ||
        (uint64_t)destination > buffer->length) {
        result.reason = MEO_UTF8_RANGE; result.offset = -1; return result;
    }
    size_t count = text.length - (size_t)source;
    size_t available = buffer->length - (size_t)destination;
    if (count > available) count = available;
    if (count) memcpy(buffer->bytes + (size_t)destination, text.bytes + (size_t)source, count);
    result.count = (int64_t)count; return result;
}
