#ifndef VO4_TEXT_JOIN_H
#define VO4_TEXT_JOIN_H

// vo4:auto
static void vo_text_join(const struct vo4_string_sink *out, uint64_t view, VoTextSpan separator) {
    size_t count = vo_string_list_count(view);
    for (size_t i = 0; i < count; ++i) {
        if (i && !out->append(out->context, separator.bytes, separator.length)) return;
        VoTextSpan item = vo_string_list_at(view, i);
        if (!out->append(out->context, item.bytes, item.length)) return;
    }
}
// vo4:end

#endif
