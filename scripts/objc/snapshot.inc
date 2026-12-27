/* The resource handle is the exact writable base of the copy. A private
   prefix keeps its extent. No lifetime link to the borrowed source remains. */
struct MbStorage {
    int64_t length;
    unsigned char bytes[];
};

static struct MbStorage *mb_storage(unsigned char *bytes) {
    return (struct MbStorage *)(bytes - offsetof(struct MbStorage, bytes));
}

MB_API void mb_free_bytes(unsigned char *bytes) {
    MB_EVENT(buffer_close);
    MB_FREE(mb_storage(bytes));
}

MB_API int64_t mb_byte_count(unsigned char *bytes) {
    return mb_storage(bytes)->length;
}

static int mb_copy_bytes(uint64_t n, const unsigned char *source, unsigned char **out) {
    if (n > INT64_MAX || n > SIZE_MAX - sizeof(struct MbStorage) || (n && !source))
        return MD_RANGE;
    if (MB_FAIL(buffer)) return MD_MEMORY;
    struct MbStorage *copy = MB_ALLOC(sizeof *copy + (n ? (size_t)n : 1));
    if (!copy) return MD_MEMORY;
    MB_EVENT(buffer_open);
    copy->length = (int64_t)n;
    if (n) memcpy(copy->bytes, source, (size_t)n);
    if (MB_FAIL(publish)) {
        mb_free_bytes(copy->bytes);
        return MD_MEMORY;
    }
    *out = copy->bytes;
    return MD_OK;
}
