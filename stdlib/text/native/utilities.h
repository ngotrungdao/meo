/* All views are borrowed for this synchronous call. Only the caller
   owns the output and the list storage. */
// vo4:auto
static void vo_text_append_bool(const struct vo4_string_sink *result, _Bool value) {
    const char *text = value ? "true" : "false";
    result->append(result->context, text, value ? 4 : 5);
}
// vo4:end

// vo4:auto
static void vo_text_append_char4(const struct vo4_string_sink *result, uint32_t value) {
    uint8_t bytes[4];
    size_t length = 0;
    vo_char4_encode(value, bytes, &length);
    result->append(result->context, (const char *)bytes, length);
}
// vo4:end

// vo4:auto
static uint8_t vo_text_try_parse_bool(VoTextSpan text, uint8_t *present) {
    int yes = text.length == 4 && !memcmp(text.bytes, "true", 4);
    *present = yes || (text.length == 5 && !memcmp(text.bytes, "false", 5));
    return yes;
}
// vo4:end

// vo4:auto
static uint32_t vo_text_try_parse_char4(VoTextSpan text, uint8_t *present) {
    uint32_t value = 0;
    *present = text.length && text.length <= 4 && vo_text_valid(text) &&
               vo_text_decode(text.bytes, &value) == text.length;
    return *present ? value : 0;
}
// vo4:end
