/* The sink owns both allocations. Stop at the first failed append so
   the caller can discard partial output and report the failure. */
static int vo_text_append_scalar(const struct vo4_string_sink *out, uint32_t cp) {
    uint8_t bytes[4];
    size_t length = 0;
    vo_char4_encode(cp, bytes, &length);
    return out->append(out->context, (const char *)bytes, length);
}
