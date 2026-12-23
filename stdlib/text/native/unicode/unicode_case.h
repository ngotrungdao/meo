#ifndef VO4_TEXT_CASE_H
#define VO4_TEXT_CASE_H

/* Input spans are borrowed for this call. Only conversion writes to the
   caller's tracked result. Fold comparison uses two bounded cursors. */
#define VO_CASE_COUNT(values) (sizeof(values) / sizeof(*(values)))

static unsigned vo_case_map(const VoCaseMapping *table, size_t count, uint32_t cp, uint32_t *mapped) {
    size_t first = 0;
    while (first < count) {
        size_t middle = first + (count - first) / 2;
        const VoCaseMapping *entry = &table[middle];
        if (cp < entry->first)
            count = middle;
        else if (cp > entry->last)
            first = middle + 1;
        else {
            for (unsigned i = 0; i < entry->length; ++i)
                mapped[i] = entry->mapped[i];
            mapped[0] += cp - entry->first;
            return entry->length;
        }
    }
    mapped[0] = cp;
    return 1;
}

static int vo_case_has_property(const VoCaseRange *ranges, size_t count, uint32_t cp) {
    size_t first = 0;
    while (first < count) {
        size_t middle = first + (count - first) / 2;
        if (cp < ranges[middle].first)
            count = middle;
        else if (cp > ranges[middle].last)
            first = middle + 1;
        else
            return 1;
    }
    return 0;
}

static int vo_case_is_cased(uint32_t cp) {
    return vo_case_has_property(vo_case_cased, VO_CASE_COUNT(vo_case_cased), cp);
}

static int vo_case_is_ignorable(uint32_t cp) {
    return vo_case_has_property(vo_case_case_ignorable, VO_CASE_COUNT(vo_case_case_ignorable), cp);
}

static int vo_case_followed_by_cased(VoTextSpan text, size_t offset) {
    while (offset < text.length) {
        uint32_t cp;
        offset += vo_text_decode(text.bytes + offset, &cp);
        if (!vo_case_is_ignorable(cp))
            return vo_case_is_cased(cp);
    }
    return 0;
}

static int vo_case_emit(const struct vo4_string_sink *result, VoTextSpan text, size_t offset, uint32_t cp,
                         const VoCaseMapping *table, size_t count, int preceding_cased) {
    uint32_t mapped[3];
    unsigned length = vo_case_map(table, count, cp, mapped);
    if (table == vo_case_lower && cp == 0x03a3 && preceding_cased && !vo_case_followed_by_cased(text, offset))
        mapped[0] = 0x03c2;
    for (unsigned i = 0; i < length; ++i)
        if (!vo_text_append_scalar(result, mapped[i])) return 0;
    return 1;
}

static void vo_text_convert_case(const struct vo4_string_sink *result, VoTextSpan text, const VoCaseMapping *table, size_t count) {
    int preceding_cased = 0;
    for (size_t offset = 0; offset < text.length;) {
        uint32_t cp;
        offset += vo_text_decode(text.bytes + offset, &cp);
        if (!vo_case_emit(result, text, offset, cp, table, count, preceding_cased)) return;
        if (table == vo_case_lower && !vo_case_is_ignorable(cp))
            preceding_cased = vo_case_is_cased(cp);
    }
}

static void vo_text_to_lower(const struct vo4_string_sink *result, VoTextSpan text) {
    vo_text_convert_case(result, text, vo_case_lower, VO_CASE_COUNT(vo_case_lower));
}

static void vo_text_to_upper(const struct vo4_string_sink *result, VoTextSpan text) {
    vo_text_convert_case(result, text, vo_case_upper, VO_CASE_COUNT(vo_case_upper));
}

static void vo_text_to_title(const struct vo4_string_sink *result, VoTextSpan text) {
    vo_text_convert_case(result, text, vo_case_title, VO_CASE_COUNT(vo_case_title));
}

typedef struct {
    VoTextSpan text;
    size_t offset;
    uint32_t mapped[3];
    unsigned index, length;
} VoFoldCursor;

static uint32_t vo_case_next_folded_scalar(VoFoldCursor *cursor) {
    if (cursor->index == cursor->length) {
        if (cursor->offset == cursor->text.length)
            return 0x110000;
        uint32_t cp;
        cursor->offset += vo_text_decode(cursor->text.bytes + cursor->offset, &cp);
        cursor->index = 0;
        cursor->length = vo_case_map(vo_case_fold, VO_CASE_COUNT(vo_case_fold), cp, cursor->mapped);
    }
    return cursor->mapped[cursor->index++];
}

static _Bool vo_text_equal_fold(VoTextSpan left, VoTextSpan right) {
    VoFoldCursor a = {.text = left}, b = {.text = right};
    for (;;) {
        uint32_t cp = vo_case_next_folded_scalar(&a);
        if (cp != vo_case_next_folded_scalar(&b))
            return 0;
        if (cp == 0x110000)
            return 1;
    }
}

#undef VO_CASE_COUNT

#endif
