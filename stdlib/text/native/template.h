#ifndef MEO_TEXT_TEMPLATE_H
#define MEO_TEXT_TEMPLATE_H

/* Substitutions have already completed. Start empty without reserving.
   Each append consumes its input synchronously. Finish needs no copy. */

// meo:auto
static void meo_text_template_start(const struct meo_string_sink *out) {
    (void)out;
}
// meo:end

// meo:auto
static void meo_text_template_literal(const struct meo_string_sink *out, MeoTextSpan part) {
    out->append(out->context, part.bytes, part.length);
}
// meo:end

// meo:auto
static void meo_text_template_text(const struct meo_string_sink *out, MeoTextSpan part) {
    out->append(out->context, part.bytes, part.length);
}
// meo:end

// meo:auto
static void meo_text_template_null(const struct meo_string_sink *out) {
    out->append(out->context, "null", 4);
}
// meo:end

// meo:auto
static void meo_text_template_finish(const struct meo_string_sink *out) {
    (void)out;
}
// meo:end

#endif
