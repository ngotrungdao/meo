/* All views are borrowed for this synchronous call. Only the caller
   owns the output and the list storage. */
// meo:auto
static void meo_text_append_bool(const struct meo_string_sink *result, _Bool value) {
    const char *text = value ? "true" : "false";
    result->append(result->context, text, value ? 4 : 5);
}
// meo:end

// meo:auto
static void meo_text_append_char4(const struct meo_string_sink *result, uint32_t value) {
    uint8_t bytes[4];
    size_t length = 0;
    meo_char4_encode(value, bytes, &length);
    result->append(result->context, (const char *)bytes, length);
}
// meo:end

// meo:auto
static uint8_t meo_text_try_parse_bool(MeoTextSpan text, uint8_t *present) {
    int yes = text.length == 4 && !memcmp(text.bytes, "true", 4);
    *present = yes || (text.length == 5 && !memcmp(text.bytes, "false", 5));
    return yes;
}
// meo:end

// meo:auto
static uint32_t meo_text_try_parse_char4(MeoTextSpan text, uint8_t *present) {
    uint32_t value = 0;
    *present = text.length && text.length <= 4 && meo_text_valid(text) &&
               meo_text_decode(text.bytes, &value) == text.length;
    return *present ? value : 0;
}
// meo:end
