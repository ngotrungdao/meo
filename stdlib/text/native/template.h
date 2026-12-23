#ifndef VO4_TEXT_TEMPLATE_H
#define VO4_TEXT_TEMPLATE_H

/* Substitutions have already completed. Start empty without reserving.
   Each append consumes its input synchronously. Finish needs no copy. */

// vo4:auto
static void vo_text_template_start(const struct vo4_string_sink *out) {
    (void)out;
}
// vo4:end

// vo4:auto
static void vo_text_template_literal(const struct vo4_string_sink *out, VoTextSpan part) {
    out->append(out->context, part.bytes, part.length);
}
// vo4:end

// vo4:auto
static void vo_text_template_text(const struct vo4_string_sink *out, VoTextSpan part) {
    out->append(out->context, part.bytes, part.length);
}
// vo4:end

// vo4:auto
static void vo_text_template_null(const struct vo4_string_sink *out) {
    out->append(out->context, "null", 4);
}
// vo4:end

// vo4:auto
static void vo_text_template_finish(const struct vo4_string_sink *out) {
    (void)out;
}
// vo4:end

#endif
