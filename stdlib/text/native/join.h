#ifndef MEO_TEXT_JOIN_H
#define MEO_TEXT_JOIN_H

// meo:auto
static void meo_text_join(const struct meo_string_sink *out, uint64_t view, MeoTextSpan separator) {
    size_t count = meo_string_list_count(view);
    for (size_t i = 0; i < count; ++i) {
        if (i && !out->append(out->context, separator.bytes, separator.length)) return;
        MeoTextSpan item = meo_string_list_at(view, i);
        if (!out->append(out->context, item.bytes, item.length)) return;
    }
}
// meo:end

#endif
